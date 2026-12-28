#pragma once

#include "dice/detail/hooks.hpp"
#include "dice/error.hpp"
#include "dice/outcome.hpp"
#include "dice/round_mode.hpp"
#include "odds/error.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace dice::detail {

enum class Kind {
    die,
    weighted,
    constant,
    sum,
    subtract,
    repeat,
    condition,
    keep,
    explode,
    multiply,
    divide
};

using RoundMode = dice::RoundMode;

enum class Cond { ge, le, gt, lt, eq, ne, range };

struct Node {
    Kind kind = Kind::constant;
    int sides = 0;
    int value = 0;
    std::vector<std::pair<int, int>> faces;
    int range_hi = 0;
    int count = 0;
    bool keep_high = true;
    Cond cond = Cond::ge;
    RoundMode divide_round = RoundMode::floor;
    std::vector<int> ranks;
    std::vector<std::shared_ptr<const Node>> children;
};

inline std::mt19937_64& default_engine() {
    thread_local std::mt19937_64 engine{std::random_device{}()};
    return engine;
}

inline void check_status(odds::Status status, const char* what) {
    if (!status) {
        throw Error(std::string(what) + ": " + odds::error_string(status.error));
    }
}

inline bool matches(Cond cond, int value, int threshold, int range_hi) {
    switch (cond) {
        case Cond::ge:
            return value >= threshold;
        case Cond::le:
            return value <= threshold;
        case Cond::gt:
            return value > threshold;
        case Cond::lt:
            return value < threshold;
        case Cond::eq:
            return value == threshold;
        case Cond::ne:
            return value != threshold;
        case Cond::range:
            return value >= threshold && value <= range_hi;
    }
    return false;
}

inline const char* cond_text(Cond cond) {
    switch (cond) {
        case Cond::ge:
            return ">=";
        case Cond::le:
            return "<=";
        case Cond::gt:
            return ">";
        case Cond::lt:
            return "<";
        case Cond::eq:
            return "==";
        case Cond::ne:
            return "!=";
        case Cond::range:
            return "";
    }
    return "";
}

inline void collect_dice(const Outcome& outcome, std::vector<int>& dice) {
    dice.insert(dice.end(), outcome.dice.begin(), outcome.dice.end());
}

inline std::vector<int> consecutive_ranks(int count) {
    std::vector<int> ranks;
    ranks.reserve(static_cast<std::size_t>(count));
    for (int rank = 1; rank <= count; ++rank) {
        ranks.push_back(rank);
    }
    return ranks;
}

inline bool ranks_contiguous_from_one(const std::vector<int>& ranks) {
    return ranks == consecutive_ranks(static_cast<int>(ranks.size()));
}

/// Extend a keep DP state with one roll, keeping only values relevant to top/bottom ranks.
inline void grow_keep_relevant(std::vector<int>& tuple, int value, int keep_count, bool high) {
    tuple.push_back(value);
    std::sort(tuple.begin(), tuple.end());
    if (static_cast<int>(tuple.size()) > keep_count) {
        if (high) {
            tuple.erase(tuple.begin());
        } else {
            tuple.pop_back();
        }
    }
}

inline int scaled_total(int value, int factor) {
    const long long scaled = static_cast<long long>(value) * static_cast<long long>(factor);
    if (scaled < std::numeric_limits<int>::min() || scaled > std::numeric_limits<int>::max()) {
        throw Error("multiplied total does not fit in int");
    }
    return static_cast<int>(scaled);
}

inline int subtract_total(int minuend, int subtrahend) {
    const long long result =
        static_cast<long long>(minuend) - static_cast<long long>(subtrahend);
    if (result < std::numeric_limits<int>::min() || result > std::numeric_limits<int>::max()) {
        throw Error("subtracted total does not fit in int");
    }
    return static_cast<int>(result);
}

inline unsigned long long unsigned_abs(long long value) {
    if (value == std::numeric_limits<long long>::min()) {
        return static_cast<unsigned long long>(std::numeric_limits<long long>::max()) + 1ULL;
    }
    return static_cast<unsigned long long>(value < 0 ? -value : value);
}

inline int explode_step_total(int pending, int roll) { return add_total(pending, roll); }

inline int divide_total(int dividend, int divisor, RoundMode mode) {
    if (divisor == 0) {
        throw Error("division by zero");
    }
    if (divisor == -1 && dividend == std::numeric_limits<int>::min()) {
        throw Error("divided total is unrepresentable");
    }
    const long long a = dividend;
    const long long b = divisor;
    long long q = a / b;
    const long long r = a % b;
    switch (mode) {
        case RoundMode::floor:
            if (r != 0 && ((a < 0) ^ (b < 0))) {
                q -= 1;
            }
            break;
        case RoundMode::ceiling:
            if (r != 0 && ((r > 0) == (b > 0))) {
                q += 1;
            }
            break;
        case RoundMode::nearest:
            if (r != 0) {
                const unsigned long long abs_r = unsigned_abs(r);
                const unsigned long long abs_b = unsigned_abs(b);
                if (2 * abs_r > abs_b || 2 * abs_r == abs_b) {
                    if ((a > 0) == (b > 0)) {
                        q += 1;
                    } else {
                        q -= 1;
                    }
                }
            }
            break;
    }
    if (q < std::numeric_limits<int>::min() || q > std::numeric_limits<int>::max()) {
        throw Error("divided total does not fit in int");
    }
    return static_cast<int>(q);
}

inline std::optional<int> constant_value(const Node& node) {
    if (node.kind == Kind::constant) {
        return node.value;
    }
    if (node.kind == Kind::multiply && node.children.size() == 1) {
        if (const std::optional<int> inner = constant_value(*node.children.front())) {
            return scaled_total(*inner, node.value);
        }
    }
    if (node.kind == Kind::multiply && node.children.size() == 2) {
        const std::optional<int> left = constant_value(*node.children.front());
        const std::optional<int> right = constant_value(*node.children.back());
        if (left && right) {
            return scaled_total(*left, *right);
        }
    }
    return std::nullopt;
}

inline bool is_die_kind(Kind kind) { return kind == Kind::die || kind == Kind::weighted; }

inline constexpr int max_die_sides = 1000;
inline constexpr int max_pool_size = 100;
inline constexpr int max_keep_times = 10;
inline constexpr std::size_t max_keep_tuples = 10000;
inline constexpr int max_explode = 20;
inline constexpr std::size_t max_odds_entries = 2000;


inline int kept_total(std::vector<int> values, const std::vector<int>& ranks, bool high) {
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

}  // namespace dice::detail
