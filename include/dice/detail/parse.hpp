#pragma once

#include "dice/detail/roll.hpp"
#include "dice/error.hpp"

#include <cctype>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dice::detail {

inline std::string strip_space(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (unsigned char ch : text) {
        if (!std::isspace(ch)) {
            out.push_back(static_cast<char>(ch));
        }
    }
    return out;
}

template <class Roll>
class Parser {
public:
    explicit Parser(std::string text) : text_(std::move(text)) {}

    Roll parse() {
        if (text_.empty()) {
            throw Error("empty roll string");
        }
        Roll roll = parse_expr();
        if (pos_ != text_.size()) {
            throw Error("unexpected input in roll string");
        }
        return roll;
    }

private:
    std::string text_;
    std::size_t pos_ = 0;

    bool done() const { return pos_ >= text_.size(); }

    char peek() const { return done() ? '\0' : text_[pos_]; }

    char get() {
        if (done()) {
            throw Error("unexpected end of roll string");
        }
        return text_[pos_++];
    }

    bool consume(char ch) {
        if (peek() == ch) {
            ++pos_;
            return true;
        }
        return false;
    }

    bool starts_with(std::string_view token) const {
        return text_.compare(pos_, token.size(), token) == 0;
    }

    unsigned long long parse_magnitude(unsigned long long limit) {
        if (!std::isdigit(static_cast<unsigned char>(peek()))) {
            throw Error("expected integer in roll string");
        }
        unsigned long long value = 0;
        while (std::isdigit(static_cast<unsigned char>(peek()))) {
            const unsigned digit = static_cast<unsigned>(get() - '0');
            if (value > limit / 10 || (value == limit / 10 && digit > limit % 10)) {
                throw Error("integer out of range in roll string");
            }
            value = value * 10 + digit;
        }
        return value;
    }

    int parse_int() {
        return static_cast<int>(
            parse_magnitude(static_cast<unsigned long long>(std::numeric_limits<int>::max())));
    }

    Roll parse_expr() {
        Roll left = parse_product();
        while (peek() == '+' || peek() == '-') {
            const char op = get();
            if (op == '+') {
                left = left + parse_product();
            } else {
                left = left.subtract(parse_product());
            }
        }
        return parse_condition(left);
    }

    Roll parse_product() {
        Roll left = parse_term();
        bool scaled = false;
        for (;;) {
            if (starts_with("/^")) {
                pos_ += 2;
                left = left.divide(parse_divisor(), RoundMode::ceiling);
                scaled = true;
            } else if (starts_with("/~")) {
                pos_ += 2;
                left = left.divide(parse_divisor(), RoundMode::nearest);
                scaled = true;
            } else if (consume('/')) {
                left = left.divide(parse_divisor(), RoundMode::floor);
                scaled = true;
            } else if (consume('*')) {
                if (peek() == 'd' || peek() == '(') {
                    left = left.multiply(parse_term());
                } else if (peek() == '-') {
                    left = left.multiply(parse_signed_int());
                } else if (std::isdigit(static_cast<unsigned char>(peek()))) {
                    const std::size_t save = pos_;
                    parse_int();
                    if (peek() == 'd' || peek() == '(') {
                        pos_ = save;
                        left = left.multiply(parse_term());
                    } else {
                        pos_ = save;
                        left = left.multiply(parse_signed_int());
                    }
                } else {
                    throw Error("expected multiplier in roll string");
                }
                scaled = true;
            } else {
                break;
            }
        }
        if (!scaled) {
            return left;
        }
        return parse_explode(left);
    }

    Roll parse_divisor() {
        if (peek() == 'd' || peek() == '(') {
            return parse_term();
        }
        if (peek() == '-') {
            return Roll::constant(parse_signed_int());
        }
        if (std::isdigit(static_cast<unsigned char>(peek()))) {
            const std::size_t save = pos_;
            parse_int();
            if (peek() == 'd' || peek() == '(') {
                pos_ = save;
                return parse_term();
            }
            pos_ = save;
            return Roll::constant(parse_signed_int());
        }
        throw Error("expected divisor in roll string");
    }

    Roll parse_term() {
        if (peek() == '(') {
            get();
            Roll inner = parse_expr();
            if (!consume(')')) {
                throw Error("missing ')' in roll string");
            }
            return parse_explode(parse_keep(inner, 1));
        }

        if (peek() == '-') {
            return Roll::constant(parse_signed_int());
        }

        const bool has_count = std::isdigit(static_cast<unsigned char>(peek()));
        const int count = has_count ? parse_int() : 1;

        if (peek() == '(') {
            if (!has_count) {
                throw Error("expected roll string");
            }
            get();
            Roll inner = parse_expr();
            if (!consume(')')) {
                throw Error("missing ')' in roll string");
            }
            Roll rolled = has_keep() ? parse_keep(inner, count) : count * inner;
            return parse_explode(rolled);
        }

        if (consume('d')) {
            Roll die = peek() == '{' ? parse_weighted() : Roll::die(parse_int());
            Roll rolled = has_keep() ? parse_keep(die, count) : count * die;
            return parse_explode(rolled);
        }

        if (!has_count) {
            throw Error("expected roll string");
        }
        Roll constant = Roll::constant(count);
        return parse_explode(constant);
    }

    Roll parse_weighted() {
        if (!consume('{')) {
            throw Error("expected '{' in roll string");
        }
        std::vector<std::pair<int, int>> faces;
        if (peek() != '}') {
            while (true) {
                const int face = parse_signed_int();
                if (!consume(':')) {
                    throw Error("expected ':' in weighted die");
                }
                faces.push_back({face, parse_signed_int()});
                if (!consume(',')) {
                    break;
                }
            }
        }
        if (!consume('}')) {
            throw Error("missing '}' in roll string");
        }
        return Roll::weighted(std::move(faces));
    }

    bool has_keep() const {
        return starts_with("kh") || starts_with("kl") || peek() == 'k';
    }

    Roll parse_condition(Roll roll) {
        Cond cond;
        if (starts_with(">=")) {
            pos_ += 2;
            cond = Cond::ge;
        } else if (starts_with("<=")) {
            pos_ += 2;
            cond = Cond::le;
        } else if (starts_with("==")) {
            pos_ += 2;
            cond = Cond::eq;
        } else if (starts_with("!=")) {
            pos_ += 2;
            cond = Cond::ne;
        } else if (peek() == '>') {
            get();
            cond = Cond::gt;
        } else if (peek() == '<') {
            get();
            cond = Cond::lt;
        } else if (peek() == '[') {
            get();
            const int lo = parse_signed_int();
            if (!consume(',')) {
                throw Error("expected ',' in range condition");
            }
            const int hi = parse_signed_int();
            if (!consume(']')) {
                throw Error("missing ']' in range condition");
            }
            return roll.success_range(lo, hi);
        } else {
            return roll;
        }
        const int threshold = parse_signed_int();
        if (cond == Cond::ge) {
            return roll >= threshold;
        }
        if (cond == Cond::le) {
            return roll <= threshold;
        }
        if (cond == Cond::gt) {
            return roll > threshold;
        }
        if (cond == Cond::lt) {
            return roll < threshold;
        }
        if (cond == Cond::eq) {
            return roll == threshold;
        }
        return roll != threshold;
    }

    int parse_signed_int() {
        if (!consume('-')) {
            return parse_int();
        }
        const unsigned long long limit =
            static_cast<unsigned long long>(std::numeric_limits<int>::max()) + 1;
        const unsigned long long magnitude = parse_magnitude(limit);
        if (magnitude == limit) {
            return std::numeric_limits<int>::min();
        }
        return -static_cast<int>(magnitude);
    }

    Roll parse_explode(Roll roll) {
        // `!=` is not-equal. `!==` is unlimited explode on equals.
        if (peek() != '!' || (starts_with("!=") && !starts_with("!=="))) {
            return roll;
        }
        get();
        int max_explosions = -1;
        if (std::isdigit(static_cast<unsigned char>(peek()))) {
            max_explosions = parse_int();
        }
        Cond cond;
        if (starts_with(">=")) {
            pos_ += 2;
            cond = Cond::ge;
        } else if (starts_with("<=")) {
            pos_ += 2;
            cond = Cond::le;
        } else if (starts_with("==")) {
            pos_ += 2;
            cond = Cond::eq;
        } else if (starts_with("!=")) {
            pos_ += 2;
            cond = Cond::ne;
        } else if (peek() == '>') {
            get();
            cond = Cond::gt;
        } else if (peek() == '<') {
            get();
            cond = Cond::lt;
        } else {
            throw Error("explode requires a comparison");
        }
        const int threshold = parse_signed_int();
        if (cond == Cond::ge) {
            return roll.explode_ge(threshold, max_explosions);
        }
        if (cond == Cond::le) {
            return roll.explode_le(threshold, max_explosions);
        }
        if (cond == Cond::gt) {
            return roll.explode_gt(threshold, max_explosions);
        }
        if (cond == Cond::lt) {
            return roll.explode_lt(threshold, max_explosions);
        }
        if (cond == Cond::eq) {
            return roll.explode_eq(threshold, max_explosions);
        }
        return roll.explode_ne(threshold, max_explosions);
    }

    Roll parse_keep(Roll roll, int times) {
        if (!has_keep()) {
            return times == 1 ? roll : times * roll;
        }
        bool high = true;
        std::vector<int> ranks;
        if (starts_with("kh") || starts_with("kl")) {
            high = peek() == 'k' && text_[pos_ + 1] == 'h';
            pos_ += 2;
            if (std::isdigit(static_cast<unsigned char>(peek()))) {
                const std::size_t save = pos_;
                const int count_ranks = parse_int();
                if (peek() == ',' || peek() == '-') {
                    pos_ = save;
                    ranks = parse_rank_list();
                } else {
                    ranks = consecutive_ranks(count_ranks);
                }
            } else {
                ranks = parse_rank_list();
            }
        } else if (consume('k')) {
            high = true;
            ranks = parse_rank_list();
        }
        return roll.keep(times, ranks, high);
    }

    void append_rank_item(std::vector<int>& ranks) {
        const int lo = parse_int();
        if (!consume('-')) {
            ranks.push_back(lo);
            return;
        }
        const int hi = parse_int();
        if (lo > hi) {
            throw Error("keep rank span requires lo <= hi");
        }
        const long long width = static_cast<long long>(hi) - lo + 1;
        if (width > max_keep_times) {
            throw Error("keep rank is out of range");
        }
        for (int rank = lo; rank <= hi; ++rank) {
            ranks.push_back(rank);
        }
    }

    std::vector<int> parse_rank_list() {
        std::vector<int> ranks;
        append_rank_item(ranks);
        while (consume(',')) {
            append_rank_item(ranks);
        }
        return ranks;
    }
};

template <class Roll>
Roll parse_roll(std::string_view text) {
    return Parser<Roll>(strip_space(text)).parse();
}

}  // namespace dice::detail
