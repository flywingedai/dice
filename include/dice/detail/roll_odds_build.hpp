#pragma once

#include "dice/detail/hooks.hpp"
#include "dice/detail/roll_ast.hpp"

#include <map>
#include <utility>
#include <vector>

namespace dice::detail {

template <class Odds>
struct RollOddsBuild {
    Odds dist;
    bool complete = true;
};

template <class Odds, std::size_t MaxOddsSize>
struct RollOddsBuilder {
static Odds make_odds() {
    return Odds{IntHash{}, {}, {}, {}, SumConvolve{}};
}

static Odds build_odds(const Node& node) {
    return build_odds_meta(node).dist;
}

static bool divisor_certified_positive(const Node& node) {
    return node.kind == Kind::explode && node.count < 0 &&
           node.children.front()->kind == Kind::die &&
           node.children.front()->sides >= 1;
}

static void validate_divisor(const RollOddsBuild<Odds>& build, const Node& node) {
    for (const auto& entry : build.dist.entries()) {
        if (entry.data == 0) {
            throw Error("division by zero");
        }
    }
    if (build.complete || divisor_certified_positive(node)) {
        return;
    }
    throw Error("cannot validate divisor for division");
}

static RollOddsBuild<Odds> build_odds_meta(const Node& node) {
    switch (node.kind) {
        case Kind::die: {
            Odds dist = make_odds();
            const auto one = unit_weight<std::decay_t<decltype(dist.total())>>();
            for (int face = 1; face <= node.sides; ++face) {
                check_status(dist.add(face, one), "die odds");
            }
            return {std::move(dist), true};
        }
        case Kind::weighted: {
            Odds dist = make_odds();
            using Weight = std::decay_t<decltype(dist.total())>;
            for (const auto& [face, weight] : node.faces) {
                check_status(dist.add(face, int_weight<Weight>(weight)), "weighted die odds");
            }
            return {std::move(dist), true};
        }
        case Kind::constant: {
            Odds dist = make_odds();
            check_status(dist.add(node.value, unit_weight<std::decay_t<decltype(dist.total())>>()),
                         "constant odds");
            return {std::move(dist), true};
        }
        case Kind::sum: {
            RollOddsBuild<Odds> dist = build_odds_meta(*node.children.front());
            for (std::size_t i = 1; i < node.children.size(); ++i) {
                RollOddsBuild<Odds> next = build_odds_meta(*node.children[i]);
                check_status(dist.dist.convolve(next.dist), "sum odds");
                dist.dist = checked_odds(std::move(dist.dist));
                dist.complete = dist.complete && next.complete;
            }
            return dist;
        }
        case Kind::subtract: {
            RollOddsBuild<Odds> left = build_odds_meta(*node.children.front());
            RollOddsBuild<Odds> right = build_odds_meta(*node.children.back());
            return {difference_odds(checked_odds(left.dist), checked_odds(right.dist)),
                    left.complete && right.complete};
        }
        case Kind::repeat: {
            RollOddsBuild<Odds> child = build_odds_meta(*node.children.front());
            Odds dist = child.dist.copy();
            for (int i = 1; i < node.count; ++i) {
                check_status(dist.convolve(child.dist), "repeat odds");
                dist = checked_odds(std::move(dist));
            }
            return {std::move(dist), child.complete};
        }
        case Kind::condition: {
            RollOddsBuild<Odds> inner = build_odds_meta(*node.children.front());
            check_status(inner.dist.extend([&](const auto& entry) {
                             return matches(node.cond, entry.data, node.value, node.range_hi) ? 1
                                                                                              : 0;
                         }),
                         "condition odds");
            return {std::move(inner.dist), inner.complete};
        }
        case Kind::keep: {
            RollOddsBuild<Odds> inner = build_odds_meta(*node.children.front());
            return {keep_odds(inner.dist, node.count, node.ranks, node.keep_high),
                    inner.complete};
        }
        case Kind::explode: {
            RollOddsBuild<Odds> inner = build_odds_meta(*node.children.front());
            return explode_odds_meta(inner.dist, node.cond, node.value, node.count,
                                     inner.complete);
        }
        case Kind::multiply: {
            if (node.children.size() == 2) {
                RollOddsBuild<Odds> left = build_odds_meta(*node.children.front());
                RollOddsBuild<Odds> right = build_odds_meta(*node.children.back());
                return {product_odds(checked_odds(left.dist), checked_odds(right.dist)),
                        left.complete && right.complete};
            }
            if (const std::optional<int> folded = constant_value(node)) {
                Odds dist = make_odds();
                check_status(dist.add(*folded, unit_weight<std::decay_t<decltype(dist.total())>>()),
                             "multiply odds");
                return {std::move(dist), true};
            }
            RollOddsBuild<Odds> inner = build_odds_meta(*node.children.front());
            check_status(inner.dist.extend([&](const auto& entry) {
                             return scaled_total(entry.data, node.value);
                         }),
                         "multiply odds");
            return {std::move(inner.dist), inner.complete};
        }
        case Kind::divide: {
            RollOddsBuild<Odds> divisor = build_odds_meta(*node.children.back());
            validate_divisor(divisor, *node.children.back());
            RollOddsBuild<Odds> dividend = build_odds_meta(*node.children.front());
            return {quotient_odds(checked_odds(dividend.dist), checked_odds(divisor.dist),
                                  node.divide_round),
                    dividend.complete && divisor.complete};
        }
    }
    throw Error("unknown roll kind");
}

static Odds checked_odds(Odds dist) {
    if (dist.size() > max_odds_entries) {
        throw Error("odds table exceeds " + std::to_string(max_odds_entries) + " outcomes");
    }
    return dist;
}

static Odds product_odds(const Odds& left, const Odds& right) {
    Odds dist = make_odds();
    for (const auto& a : left.entries()) {
        for (const auto& b : right.entries()) {
            check_status(dist.add(scaled_total(a.data, b.data), weight_mul(a.weight, b.weight)),
                         "multiply odds");
            if (dist.size() > max_odds_entries) {
                throw Error("odds table exceeds " + std::to_string(max_odds_entries) +
                            " outcomes");
            }
        }
    }
    return dist;
}

static Odds difference_odds(const Odds& left, const Odds& right) {
    Odds dist = make_odds();
    for (const auto& a : left.entries()) {
        for (const auto& b : right.entries()) {
            check_status(
                dist.add(subtract_total(a.data, b.data), weight_mul(a.weight, b.weight)),
                "subtract odds");
            if (dist.size() > max_odds_entries) {
                throw Error("odds table exceeds " + std::to_string(max_odds_entries) +
                            " outcomes");
            }
        }
    }
    return dist;
}

static RollOddsBuild<Odds> explode_odds_meta(const Odds& inner, Cond cond, int threshold,
                                   int max_explosions, bool inner_complete) {
    Odds finished = make_odds();
    Odds exploding = make_odds();
    for (const auto& entry : inner.entries()) {
        if (matches(cond, entry.data, threshold, 0)) {
            check_status(exploding.add(entry.data, entry.weight), "explode odds");
        } else {
            check_status(finished.add(entry.data, entry.weight), "explode odds");
        }
    }

    constexpr int safety_cap = 100000;
    const bool software_limit = max_explosions < 0;
    bool complete = inner_complete;
    if (software_limit && complete && always_explodes(inner, cond, threshold)) {
        throw Error("explode condition is always true");
    }
    if (software_limit && !complete && always_explodes(inner, cond, threshold)) {
        for (const auto& entry : exploding.entries()) {
            check_status(finished.add(entry.data, entry.weight), "explode odds");
        }
        return {std::move(finished), false};
    }
    int explosions = 0;
    while (exploding.size() > 0) {
        if (!software_limit && explosions >= max_explosions) {
            break;
        }
        if (software_limit && explosions >= safety_cap) {
            complete = false;
            break;
        }
        Odds next_finished = finished.copy();
        check_status(next_finished.scale(inner.total()), "explode odds");
        Odds next_exploding = make_odds();
        for (const auto& pending : exploding.entries()) {
            for (const auto& roll : inner.entries()) {
                const int total = explode_step_total(pending.data, roll.data);
                if (matches(cond, roll.data, threshold, 0)) {
                    add_scaled(next_exploding, total, pending.weight, roll.weight);
                } else {
                    add_scaled(next_finished, total, pending.weight, roll.weight);
                }
            }
        }
        if (software_limit && next_finished.size() + next_exploding.size() > MaxOddsSize) {
            complete = false;
            break;
        }
        if (!software_limit &&
            next_finished.size() + next_exploding.size() > max_odds_entries) {
            throw Error("odds table exceeds " + std::to_string(max_odds_entries) +
                        " outcomes");
        }
        finished = std::move(next_finished);
        exploding = std::move(next_exploding);
        ++explosions;
    }

    for (const auto& entry : exploding.entries()) {
        check_status(finished.add(entry.data, entry.weight), "explode odds");
    }
    return {std::move(finished), complete};
}

static Odds quotient_odds(const Odds& left, const Odds& right, RoundMode mode) {
    Odds dist = make_odds();
    for (const auto& a : left.entries()) {
        for (const auto& b : right.entries()) {
            check_status(dist.add(divide_total(a.data, b.data, mode),
                                  weight_mul(a.weight, b.weight)),
                         "divide odds");
            if (dist.size() > max_odds_entries) {
                throw Error("odds table exceeds " + std::to_string(max_odds_entries) +
                            " outcomes");
            }
        }
    }
    return dist;
}
static void add_scaled(Odds& dist, int total, const auto& left, const auto& right) {
    check_status(dist.add(total, weight_mul(left, right)), "explode odds");
}

static bool always_explodes(const Odds& inner, Cond cond, int threshold) {
    if (inner.size() == 0) {
        return false;
    }
    for (const auto& entry : inner.entries()) {
        if (!matches(cond, entry.data, threshold, 0)) {
            return false;
        }
    }
    return true;
}

static int kept_total(std::vector<int> values, const std::vector<int>& ranks, bool high) {
    std::sort(values.begin(), values.end());
    if (high) {
        std::reverse(values.begin(), values.end());
    }
    int total = 0;
    for (int rank : ranks) {
        total = add_total(total, values[static_cast<std::size_t>(rank - 1)]);
    }
    return total;
}

static Odds keep_odds_enumerate(const Odds& child, int times, const std::vector<int>& ranks,
                                bool high) {
    using Weight = std::decay_t<decltype(child.total())>;
    std::map<std::vector<int>, Weight> current;
    current[{}] = unit_weight<Weight>();
    for (int i = 0; i < times; ++i) {
        std::map<std::vector<int>, Weight> next;
        for (const auto& [tuple, weight] : current) {
            for (const auto& entry : child.entries()) {
                std::vector<int> grown = tuple;
                grown.push_back(entry.data);
                std::sort(grown.begin(), grown.end());
                next[grown] = weight_add(next[grown], weight_mul(weight, entry.weight));
                if (next.size() > max_keep_tuples) {
                    throw Error("keep odds exceed computation limit");
                }
            }
        }
        current = std::move(next);
    }

    Odds dist = make_odds();
    for (const auto& [tuple, weight] : current) {
        check_status(dist.add(kept_total(tuple, ranks, high), weight), "keep odds");
    }
    return dist;
}

static Odds keep_odds_contiguous(const Odds& child, int times, const std::vector<int>& ranks,
                                 bool high) {
    using Weight = std::decay_t<decltype(child.total())>;
    const int keep_count = static_cast<int>(ranks.size());
    std::map<std::vector<int>, Weight> current;
    current[{}] = unit_weight<Weight>();
    for (int i = 0; i < times; ++i) {
        std::map<std::vector<int>, Weight> next;
        for (const auto& [tuple, weight] : current) {
            for (const auto& entry : child.entries()) {
                std::vector<int> grown = tuple;
                grow_keep_relevant(grown, entry.data, keep_count, high);
                next[grown] = weight_add(next[grown], weight_mul(weight, entry.weight));
                if (next.size() > max_keep_tuples) {
                    throw Error("keep odds exceed computation limit");
                }
            }
        }
        current = std::move(next);
    }

    Odds dist = make_odds();
    for (const auto& [tuple, weight] : current) {
        check_status(dist.add(kept_total(tuple, ranks, high), weight), "keep odds");
    }
    return dist;
}

static Odds keep_odds(const Odds& child, int times, const std::vector<int>& ranks, bool high) {
    if (ranks_contiguous_from_one(ranks)) {
        return keep_odds_contiguous(child, times, ranks, high);
    }
    return keep_odds_enumerate(child, times, ranks, high);
}
static void validate_for_roll(const Node& node) {
    switch (node.kind) {
        case Kind::die:
        case Kind::weighted:
        case Kind::constant:
            return;
        case Kind::divide: {
            const RollOddsBuild<Odds> divisor = build_odds_meta(*node.children.back());
            validate_divisor(divisor, *node.children.back());
            validate_for_roll(*node.children.front());
            validate_for_roll(*node.children.back());
            return;
        }
        default:
            for (const auto& child : node.children) {
                validate_for_roll(*child);
            }
            return;
    }
}
};

}  // namespace dice::detail
