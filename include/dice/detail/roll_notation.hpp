#pragma once

#include "dice/detail/roll_ast.hpp"

#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace dice::detail {

std::string print_node(const Node& node);

inline bool subtract_right_needs_parens(const Node& node) {
    return node.kind == Kind::sum || node.kind == Kind::subtract || node.kind == Kind::condition ||
           node.kind == Kind::keep ||
           (node.kind == Kind::repeat && !is_die_kind(node.children.front()->kind));
}

inline std::string print_subtract_right(const Node& node) {
    std::string body = print_node(node);
    if (subtract_right_needs_parens(node)) {
        body = "(" + body + ")";
    }
    return body;
}

inline bool infix_operand_needs_parens(const Node& node) {
    return node.kind == Kind::sum || node.kind == Kind::subtract || node.kind == Kind::condition ||
           node.kind == Kind::multiply || node.kind == Kind::divide ||
           (node.kind == Kind::repeat && !is_die_kind(node.children.front()->kind));
}

inline std::string print_infix_operand(const Node& node) {
    std::string body = print_node(node);
    if (infix_operand_needs_parens(node)) {
        body = "(" + body + ")";
    }
    return body;
}

inline const char* divide_op_text(RoundMode mode) {
    switch (mode) {
        case RoundMode::floor:
            return "/";
        case RoundMode::ceiling:
            return "/^";
        case RoundMode::nearest:
            return "/~";
    }
    return "/";
}
inline void collect_sum_left_spine(const Node& node, std::vector<const Node*>& parts) {
    if (node.kind != Kind::sum) {
        parts.push_back(&node);
        return;
    }
    const Node& left = *node.children.front();
    if (left.kind == Kind::sum) {
        collect_sum_left_spine(left, parts);
    } else {
        parts.push_back(&left);
    }
    for (std::size_t i = 1; i < node.children.size(); ++i) {
        parts.push_back(node.children[i].get());
    }
}

inline bool prints_with_trailing_keep_suffix(const Node& node) {
    switch (node.kind) {
        case Kind::keep:
            return true;
        case Kind::sum: {
            std::vector<const Node*> parts;
            collect_sum_left_spine(node, parts);
            return !parts.empty() && prints_with_trailing_keep_suffix(*parts.back());
        }
        case Kind::subtract:
            return prints_with_trailing_keep_suffix(*node.children.back());
        case Kind::multiply:
        case Kind::divide:
            if (node.children.size() == 2) {
                return prints_with_trailing_keep_suffix(*node.children.back());
            }
            return false;
        default:
            return false;
    }
}

inline bool subtract_left_needs_parens(const Node& node) {
    return node.kind == Kind::condition || node.kind == Kind::keep || node.kind == Kind::sum ||
           prints_with_trailing_keep_suffix(node);
}

inline bool sum_summand_needs_parens(const Node& node) {
    return node.kind == Kind::condition || node.kind == Kind::sum;
}

inline std::string print_subtract_left(const Node& node) {
    std::string body = print_node(node);
    if (subtract_left_needs_parens(node)) {
        body = "(" + body + ")";
    }
    return body;
}

inline std::string print_keep_suffix(const Node& node) {
    const bool consecutive = node.ranks == consecutive_ranks(static_cast<int>(node.ranks.size())) &&
                             [&] {
                                 for (std::size_t i = 0; i < node.ranks.size(); ++i) {
                                     if (node.ranks[i] != static_cast<int>(i) + 1) {
                                         return false;
                                     }
                                 }
                                 return true;
                             }();
    std::ostringstream out;
    if (consecutive) {
        out << (node.keep_high ? "kh" : "kl") << node.ranks.size();
        return out.str();
    }
    // `klN` alone means keep the lowest N dice; use `klN-N` for a single low rank above 1.
    if (!node.keep_high && node.ranks.size() == 1 && node.ranks.front() > 1) {
        out << "kl" << node.ranks.front() << '-' << node.ranks.front();
        return out.str();
    }
    out << (node.keep_high ? "k" : "kl");
    for (std::size_t i = 0; i < node.ranks.size(); ++i) {
        if (i != 0) {
            out << ',';
        }
        out << node.ranks[i];
    }
    return out.str();
}

inline std::string print_weighted(const Node& node) {
    std::ostringstream out;
    out << "d{";
    for (std::size_t i = 0; i < node.faces.size(); ++i) {
        if (i != 0) {
            out << ',';
        }
        out << node.faces[i].first << ':' << node.faces[i].second;
    }
    out << '}';
    return out.str();
}

inline std::string print_node(const Node& node) {
    switch (node.kind) {
        case Kind::die:
            return "1d" + std::to_string(node.sides);
        case Kind::weighted:
            return "1" + print_weighted(node);
        case Kind::constant:
            return std::to_string(node.value);
        case Kind::sum: {
            std::vector<const Node*> parts;
            collect_sum_left_spine(node, parts);
            std::string out;
            for (std::size_t i = 0; i < parts.size(); ++i) {
                const Node& child = *parts[i];
                if (child.kind == Kind::constant && child.value < 0) {
                    if (i != 0) {
                        out += '+';
                    }
                    if (child.value == std::numeric_limits<int>::min()) {
                        out += "(-2147483648)";
                    } else {
                        out += std::to_string(child.value);
                    }
                } else {
                    if (i != 0) {
                        out += '+';
                    }
                    const bool wrap_keep =
                        child.kind == Kind::keep && i + 1 < parts.size() &&
                        parts[i + 1]->kind == Kind::constant && parts[i + 1]->value < 0;
                    if (child.kind == Kind::subtract) {
                        out += '(';
                        out += print_subtract_left(*child.children.front());
                        out += '-';
                        out += print_subtract_right(*child.children.back());
                        out += ')';
                    } else if (sum_summand_needs_parens(child) || wrap_keep) {
                        out += '(';
                        out += print_node(child);
                        out += ')';
                    } else {
                        out += print_node(child);
                    }
                }
            }
            return out;
        }
        case Kind::subtract:
            return print_subtract_left(*node.children.front()) + "-" +
                   print_subtract_right(*node.children.back());
        case Kind::repeat: {
            const Node& child = *node.children.front();
            if (child.kind == Kind::die) {
                return std::to_string(node.count) + "d" + std::to_string(child.sides);
            }
            if (child.kind == Kind::weighted) {
                return std::to_string(node.count) + print_weighted(child);
            }
            return std::to_string(node.count) + "(" + print_node(child) + ")";
        }
        case Kind::condition: {
            const Node& child = *node.children.front();
            std::string body = print_node(child);
            const bool wrap = child.kind == Kind::sum || child.kind == Kind::subtract ||
                              child.kind == Kind::condition || child.kind == Kind::multiply ||
                              child.kind == Kind::divide ||
                              (child.kind == Kind::repeat &&
                               !is_die_kind(child.children.front()->kind));
            if (wrap) {
                body = "(" + body + ")";
            }
            if (node.cond == Cond::range) {
                return body + "[" + std::to_string(node.value) + "," +
                       std::to_string(node.range_hi) + "]";
            }
            return body + cond_text(node.cond) + std::to_string(node.value);
        }
        case Kind::keep: {
            const Node& child = *node.children.front();
            std::string body;
            if (child.kind == Kind::die) {
                body = std::to_string(node.count) + "d" + std::to_string(child.sides);
            } else if (child.kind == Kind::weighted) {
                body = std::to_string(node.count) + print_weighted(child);
            } else {
                body = std::to_string(node.count) + "(" + print_node(child) + ")";
            }
            return body + print_keep_suffix(node);
        }
        case Kind::explode: {
            const Node& child = *node.children.front();
            std::string body = print_node(child);
            if (!is_die_kind(child.kind)) {
                body = "(" + body + ")";
            }
            body += "!";
            if (node.count >= 0) {
                body += std::to_string(node.count);
            }
            return body + cond_text(node.cond) + std::to_string(node.value);
        }
        case Kind::multiply: {
            if (node.children.size() == 2) {
                return print_infix_operand(*node.children.front()) + "*" +
                       print_infix_operand(*node.children.back());
            }
            return print_infix_operand(*node.children.front()) + "*" +
                   std::to_string(node.value);
        }
        case Kind::divide:
            return print_infix_operand(*node.children.front()) +
                   divide_op_text(node.divide_round) +
                   print_infix_operand(*node.children.back());
    }
    throw Error("unknown roll kind");
}

}  // namespace dice::detail
