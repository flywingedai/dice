#pragma once

#include "dice/detail/hooks.hpp"
#include "dice/error.hpp"
#include "dice/outcome.hpp"
#include "dice/round_mode.hpp"
#include "odds/error.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <sstream>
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

template <class Odds, std::size_t MaxOddsSize = 800>
class BasicRoll {
public:
    using odds_type = Odds;
    using entry_type = typename Odds::Entry;

    BasicRoll() : node_(make_constant(0)) {}

    static BasicRoll die(int sides) {
        if (sides < 1) {
            throw Error("d(n) requires n >= 1");
        }
        if (sides > max_die_sides) {
            throw Error("d(n) requires n <= " + std::to_string(max_die_sides));
        }
        auto node = std::make_shared<Node>();
        node->kind = Kind::die;
        node->sides = sides;
        return BasicRoll{std::move(node)};
    }

    static BasicRoll weighted(std::vector<std::pair<int, int>> faces) {
        if (faces.empty()) {
            throw Error("weighted die requires at least one face");
        }
        std::map<int, int> combined;
        for (const auto& [face, weight] : faces) {
            if (weight < 1) {
                throw Error("weighted die requires positive weights");
            }
            const long long next = static_cast<long long>(combined[face]) + weight;
            if (next > std::numeric_limits<int>::max()) {
                throw Error("weighted die combined weight exceeds int");
            }
            combined[face] = static_cast<int>(next);
        }
        auto node = std::make_shared<Node>();
        node->kind = Kind::weighted;
        node->faces.assign(combined.begin(), combined.end());
        return BasicRoll{std::move(node)};
    }

    static BasicRoll weighted(std::initializer_list<std::pair<int, int>> faces) {
        return weighted(std::vector<std::pair<int, int>>(faces));
    }

    static BasicRoll constant(int value) { return BasicRoll{make_constant(value)}; }

    Odds odds() const { return checked_odds(build_odds(*node_)); }

    int sample() const { return sample(default_engine()); }

    template <class URBG>
    int sample(URBG& rng) const {
        const Odds dist = odds();
        const auto drawn = dist.sample(rng);
        if (!drawn) {
            throw Error("cannot sample an empty roll");
        }
        return drawn->data;
    }

    Outcome roll() const { return roll(default_engine()); }

    template <class URBG>
    Outcome roll(URBG& rng) const {
        validate_for_roll(*node_);
        return evaluate(*node_, rng);
    }

    long double mean() const {
        const Odds dist = odds();
        const long double total = weight_to_long_double(dist.total());
        if (total == 0.0L) {
            throw Error("mean of an empty roll");
        }
        long double weighted = 0.0L;
        for (const auto& entry : dist.entries()) {
            weighted += static_cast<long double>(entry.data) * weight_to_long_double(entry.weight);
        }
        return weighted / total;
    }

    /// Smallest total whose cumulative mass is at least 50%.
    int median() const {
        const Odds dist = odds();
        const long double total = weight_to_long_double(dist.total());
        if (total == 0.0L) {
            throw Error("median of an empty roll");
        }
        auto entries = dist.entries();
        std::sort(entries.begin(), entries.end(),
                  [](const auto& left, const auto& right) { return left.data < right.data; });
        long double cumulative = 0.0L;
        const long double half = total / 2.0L;
        for (const auto& entry : entries) {
            cumulative += weight_to_long_double(entry.weight);
            if (cumulative >= half) {
                return entry.data;
            }
        }
        return entries.back().data;
    }

    /// Population standard deviation of the total.
    long double stddev() const {
        const Odds dist = odds();
        const long double total = weight_to_long_double(dist.total());
        if (total == 0.0L) {
            throw Error("stddev of an empty roll");
        }
        long double weighted = 0.0L;
        for (const auto& entry : dist.entries()) {
            weighted += static_cast<long double>(entry.data) * weight_to_long_double(entry.weight);
        }
        const long double mu = weighted / total;
        long double sq = 0.0L;
        for (const auto& entry : dist.entries()) {
            const long double delta = static_cast<long double>(entry.data) - mu;
            sq += delta * delta * weight_to_long_double(entry.weight);
        }
        return std::sqrt(sq / total);
    }

    double at_least(int threshold) const {
        return probability([&](int value) { return value >= threshold; });
    }

    double at_most(int threshold) const {
        return probability([&](int value) { return value <= threshold; });
    }

    double range(int lo, int hi) const {
        require_range(lo, hi);
        return probability([&](int value) { return value >= lo && value <= hi; });
    }

    BasicRoll success_at_least(int threshold) const { return condition(Cond::ge, threshold, 0); }

    BasicRoll success_at_most(int threshold) const { return condition(Cond::le, threshold, 0); }

    BasicRoll success_range(int lo, int hi) const {
        require_range(lo, hi);
        return condition(Cond::range, lo, hi);
    }

    /// Roll this expression `times` times, then keep and sum the given ranks.
    /// Rank 1 is the highest total when `high` is true, otherwise the lowest.
    BasicRoll keep(int times, std::vector<int> ranks, bool high = true) const {
        return make_keep(times, std::move(ranks), high);
    }

    BasicRoll keep(int times, std::initializer_list<int> ranks, bool high = true) const {
        return make_keep(times, std::vector<int>(ranks), high);
    }

    /// Roll `times` times and keep the highest `count` totals.
    BasicRoll keep_high(int times, int count) const {
        return make_keep(times, consecutive_ranks(count), true);
    }

    /// Roll `times` times and keep the lowest `count` totals.
    BasicRoll keep_low(int times, int count) const {
        return make_keep(times, consecutive_ranks(count), false);
    }

    /// Scale every outcome of this roll by `factor`.
    BasicRoll multiply(int factor) const {
        auto node = std::make_shared<Node>();
        node->kind = Kind::multiply;
        node->value = factor;
        node->children = {node_};
        return BasicRoll{std::move(node)};
    }

    /// Multiply this roll's total by an independent roll total.
    BasicRoll multiply(const BasicRoll& other) const {
        auto node = std::make_shared<Node>();
        node->kind = Kind::multiply;
        node->children = {node_, other.node_};
        return BasicRoll{std::move(node)};
    }

    /// Reroll and add while the latest result is at least `threshold`.
    /// `max_explosions < 0` means the software odds-size cap chooses the limit.
    /// An explicit max must be at most `max_explode`.
    BasicRoll explode_ge(int threshold, int max_explosions = -1) const {
        return make_explode(Cond::ge, threshold, max_explosions);
    }

    BasicRoll explode_le(int threshold, int max_explosions = -1) const {
        return make_explode(Cond::le, threshold, max_explosions);
    }

    BasicRoll explode_gt(int threshold, int max_explosions = -1) const {
        return make_explode(Cond::gt, threshold, max_explosions);
    }

    BasicRoll explode_lt(int threshold, int max_explosions = -1) const {
        return make_explode(Cond::lt, threshold, max_explosions);
    }

    BasicRoll explode_eq(int threshold, int max_explosions = -1) const {
        return make_explode(Cond::eq, threshold, max_explosions);
    }

    BasicRoll explode_ne(int threshold, int max_explosions = -1) const {
        return make_explode(Cond::ne, threshold, max_explosions);
    }

    std::string str() const { return print_node(*node_); }

    /// Subtract an independent roll total from this roll total.
    BasicRoll subtract(const BasicRoll& other) const {
        auto node = std::make_shared<Node>();
        node->kind = Kind::subtract;
        node->children = {node_, other.node_};
        return BasicRoll{std::move(node)};
    }

    /// Divide this roll's total by an independent roll total.
    BasicRoll divide(const BasicRoll& other, RoundMode mode = RoundMode::floor) const {
        auto node = std::make_shared<Node>();
        node->kind = Kind::divide;
        node->divide_round = mode;
        node->children = {node_, other.node_};
        return BasicRoll{std::move(node)};
    }

    friend BasicRoll operator+(const BasicRoll& left, const BasicRoll& right) {
        auto node = std::make_shared<Node>();
        node->kind = Kind::sum;
        node->children = {left.node_, right.node_};
        return BasicRoll{std::move(node)};
    }

    friend BasicRoll operator+(const BasicRoll& left, int right) {
        return left + BasicRoll::constant(right);
    }

    friend BasicRoll operator+(int left, const BasicRoll& right) {
        return BasicRoll::constant(left) + right;
    }

    friend BasicRoll operator-(const BasicRoll& left, int right) {
        return left.subtract(BasicRoll::constant(right));
    }

    friend BasicRoll operator-(const BasicRoll& left, const BasicRoll& right) {
        return left.subtract(right);
    }

    friend BasicRoll operator*(const BasicRoll& roll, int count) {
        return repeat(roll, count);
    }

    friend BasicRoll operator*(int count, const BasicRoll& roll) {
        return repeat(roll, count);
    }

    friend BasicRoll operator>=(const BasicRoll& roll, int threshold) {
        return roll.condition(Cond::ge, threshold, 0);
    }

    friend BasicRoll operator<=(const BasicRoll& roll, int threshold) {
        return roll.condition(Cond::le, threshold, 0);
    }

    friend BasicRoll operator>(const BasicRoll& roll, int threshold) {
        return roll.condition(Cond::gt, threshold, 0);
    }

    friend BasicRoll operator<(const BasicRoll& roll, int threshold) {
        return roll.condition(Cond::lt, threshold, 0);
    }

    friend BasicRoll operator==(const BasicRoll& roll, int threshold) {
        return roll.condition(Cond::eq, threshold, 0);
    }

    friend BasicRoll operator!=(const BasicRoll& roll, int threshold) {
        return roll.condition(Cond::ne, threshold, 0);
    }

private:
    explicit BasicRoll(std::shared_ptr<const Node> node) : node_(std::move(node)) {}

    std::shared_ptr<const Node> node_;

    static std::shared_ptr<Node> make_constant(int value) {
        auto node = std::make_shared<Node>();
        node->kind = Kind::constant;
        node->value = value;
        return node;
    }

    static void require_range(int lo, int hi) {
        if (lo > hi) {
            throw Error("range requires lo <= hi");
        }
    }

    static BasicRoll repeat(const BasicRoll& roll, int count) {
        if (count < 1) {
            throw Error("repetition count must be >= 1");
        }
        if (count > max_pool_size) {
            throw Error("repetition count must be <= " + std::to_string(max_pool_size));
        }
        if (count == 1) {
            return roll;
        }
        auto node = std::make_shared<Node>();
        node->kind = Kind::repeat;
        node->count = count;
        node->children = {roll.node_};
        return BasicRoll{std::move(node)};
    }

    BasicRoll make_keep(int times, std::vector<int> ranks, bool high) const {
        if (times < 1) {
            throw Error("keep requires times >= 1");
        }
        if (times > max_keep_times) {
            throw Error("keep requires times <= " + std::to_string(max_keep_times));
        }
        if (ranks.empty()) {
            throw Error("keep requires at least one rank");
        }
        std::vector<int> seen(static_cast<std::size_t>(times) + 1, 0);
        for (int rank : ranks) {
            if (rank < 1 || rank > times) {
                throw Error("keep rank is out of range");
            }
            if (seen[static_cast<std::size_t>(rank)] != 0) {
                throw Error("keep ranks must be unique");
            }
            seen[static_cast<std::size_t>(rank)] = 1;
        }
        auto node = std::make_shared<Node>();
        node->kind = Kind::keep;
        node->count = times;
        node->keep_high = high;
        node->ranks = std::move(ranks);
        node->children = {node_};
        return BasicRoll{std::move(node)};
    }

    BasicRoll make_explode(Cond cond, int threshold, int max_explosions) const {
        if (max_explosions == 0 || max_explosions < -1) {
            throw Error("explode max must be >= 1");
        }
        if (max_explosions > max_explode) {
            throw Error("explode max must be <= " + std::to_string(max_explode));
        }
        auto node = std::make_shared<Node>();
        node->kind = Kind::explode;
        node->cond = cond;
        node->value = threshold;
        node->count = max_explosions;
        node->children = {node_};
        return BasicRoll{std::move(node)};
    }

    BasicRoll condition(Cond cond, int threshold, int range_hi) const {
        auto node = std::make_shared<Node>();
        node->kind = Kind::condition;
        node->cond = cond;
        node->value = threshold;
        node->range_hi = range_hi;
        node->children = {node_};
        return BasicRoll{std::move(node)};
    }

    template <class Pred>
    double probability(Pred pred) const {
        const Odds dist = odds();
        const long double total = weight_to_long_double(dist.total());
        if (total == 0.0L) {
            throw Error("probability of an empty roll");
        }
        const auto mass = dist.condition_weight([&](const auto& entry) { return pred(entry.data); });
        return static_cast<double>(weight_to_long_double(mass) / total);
    }

    static Odds make_odds() {
        return Odds{IntHash{}, {}, {}, {}, SumConvolve{}};
    }

    static Odds build_odds(const Node& node) {
        switch (node.kind) {
            case Kind::die: {
                Odds dist = make_odds();
                const auto one = unit_weight<std::decay_t<decltype(dist.total())>>();
                for (int face = 1; face <= node.sides; ++face) {
                    check_status(dist.add(face, one), "die odds");
                }
                return dist;
            }
            case Kind::weighted: {
                Odds dist = make_odds();
                using Weight = std::decay_t<decltype(dist.total())>;
                for (const auto& [face, weight] : node.faces) {
                    check_status(dist.add(face, int_weight<Weight>(weight)), "weighted die odds");
                }
                return dist;
            }
            case Kind::constant: {
                Odds dist = make_odds();
                check_status(dist.add(node.value, unit_weight<std::decay_t<decltype(dist.total())>>()),
                             "constant odds");
                return dist;
            }
            case Kind::sum: {
                Odds dist = build_odds(*node.children.front());
                for (std::size_t i = 1; i < node.children.size(); ++i) {
                    check_status(dist.convolve(build_odds(*node.children[i])), "sum odds");
                    dist = checked_odds(std::move(dist));
                }
                return dist;
            }
            case Kind::subtract:
                return difference_odds(checked_odds(build_odds(*node.children.front())),
                                       checked_odds(build_odds(*node.children.back())));
            case Kind::repeat: {
                Odds child = build_odds(*node.children.front());
                Odds dist = child.copy();
                for (int i = 1; i < node.count; ++i) {
                    check_status(dist.convolve(child), "repeat odds");
                    dist = checked_odds(std::move(dist));
                }
                return dist;
            }
            case Kind::condition: {
                Odds dist = build_odds(*node.children.front());
                check_status(dist.extend([&](const auto& entry) {
                                 return matches(node.cond, entry.data, node.value, node.range_hi) ? 1
                                                                                                  : 0;
                             }),
                             "condition odds");
                return dist;
            }
            case Kind::keep:
                return keep_odds(build_odds(*node.children.front()), node.count, node.ranks,
                                 node.keep_high);
            case Kind::explode:
                return explode_odds(build_odds(*node.children.front()), node.cond, node.value,
                                    node.count);
            case Kind::multiply: {
                if (node.children.size() == 2) {
                    return product_odds(checked_odds(build_odds(*node.children.front())),
                                      checked_odds(build_odds(*node.children.back())));
                }
                if (const std::optional<int> folded = constant_value(node)) {
                    Odds dist = make_odds();
                    check_status(dist.add(*folded, unit_weight<std::decay_t<decltype(dist.total())>>()),
                                 "multiply odds");
                    return dist;
                }
                Odds dist = build_odds(*node.children.front());
                check_status(dist.extend([&](const auto& entry) {
                                 return scaled_total(entry.data, node.value);
                             }),
                             "multiply odds");
                return dist;
            }
            case Kind::divide: {
                ensure_divisor_nonzero(*node.children.back());
                return quotient_odds(checked_odds(build_odds(*node.children.front())),
                                     checked_odds(build_odds(*node.children.back())),
                                     node.divide_round);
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

    enum class DivisorZero { never, possible, uncertain };

    struct ValueSupport {
        std::set<int> values;
        bool complete = true;
    };

    static void add_support_value(ValueSupport& support, int value) {
        support.values.insert(value);
        if (support.values.size() > max_odds_entries) {
            support.complete = false;
        }
    }

    static ValueSupport intersect_support(ValueSupport left, ValueSupport right) {
        ValueSupport out;
        out.complete = left.complete && right.complete;
        if (!left.complete || !right.complete) {
            if (left.values.size() * right.values.size() > max_odds_entries) {
                out.complete = false;
            }
        }
        for (int a : left.values) {
            for (int b : right.values) {
                add_support_value(out, a + b);
            }
        }
        return out;
    }

    static ValueSupport subtract_support(ValueSupport left, ValueSupport right) {
        ValueSupport out;
        out.complete = left.complete && right.complete;
        if (!left.complete || !right.complete) {
            if (left.values.size() * right.values.size() > max_odds_entries) {
                out.complete = false;
            }
        }
        for (int a : left.values) {
            for (int b : right.values) {
                add_support_value(out, a - b);
            }
        }
        return out;
    }

    static ValueSupport multiply_support(ValueSupport left, ValueSupport right) {
        ValueSupport out;
        out.complete = left.complete && right.complete;
        if (!left.complete || !right.complete) {
            if (left.values.size() * right.values.size() > max_odds_entries) {
                out.complete = false;
            }
        }
        for (int a : left.values) {
            for (int b : right.values) {
                add_support_value(out, scaled_total(a, b));
            }
        }
        return out;
    }

    static ValueSupport scale_support(ValueSupport inner, int factor) {
        ValueSupport out;
        out.complete = inner.complete;
        for (int value : inner.values) {
            add_support_value(out, scaled_total(value, factor));
        }
        return out;
    }

    static bool support_always_explodes(const ValueSupport& inner, Cond cond, int threshold) {
        if (inner.values.empty()) {
            return false;
        }
        for (int value : inner.values) {
            if (!matches(cond, value, threshold, 0)) {
                return false;
            }
        }
        return true;
    }

    static ValueSupport explode_support(const ValueSupport& inner, Cond cond, int threshold,
                                        int max_explosions) {
        std::set<int> finished;
        std::set<int> exploding;
        for (int value : inner.values) {
            if (matches(cond, value, threshold, 0)) {
                exploding.insert(value);
            } else {
                finished.insert(value);
            }
        }

        constexpr int safety_cap = 100000;
        const bool software_limit = max_explosions < 0;
        bool complete = inner.complete;
        if (software_limit && support_always_explodes(inner, cond, threshold)) {
            throw Error("explode condition is always true");
        }

        int explosions = 0;
        while (!exploding.empty()) {
            if (!software_limit && explosions >= max_explosions) {
                complete = false;
                break;
            }
            if (software_limit && explosions >= safety_cap) {
                complete = false;
                break;
            }

            std::set<int> next_finished = finished;
            std::set<int> next_exploding;
            for (int pending : exploding) {
                for (int roll : inner.values) {
                    const int total = pending + roll;
                    if (matches(cond, roll, threshold, 0)) {
                        next_exploding.insert(total);
                    } else {
                        next_finished.insert(total);
                    }
                }
            }
            if (software_limit && next_finished.size() + next_exploding.size() > MaxOddsSize) {
                complete = false;
                break;
            }
            finished = std::move(next_finished);
            exploding = std::move(next_exploding);
            ++explosions;
        }

        if (!exploding.empty()) {
            complete = false;
            for (int value : exploding) {
                finished.insert(value);
            }
        }

        return ValueSupport{finished, complete};
    }

    static ValueSupport value_support(const Node& node) {
        switch (node.kind) {
            case Kind::die: {
                ValueSupport out;
                for (int face = 1; face <= node.sides; ++face) {
                    add_support_value(out, face);
                }
                return out;
            }
            case Kind::weighted: {
                ValueSupport out;
                for (const auto& [face, weight] : node.faces) {
                    (void)weight;
                    add_support_value(out, face);
                }
                return out;
            }
            case Kind::constant:
                return ValueSupport{{node.value}, true};
            case Kind::sum: {
                ValueSupport out{{}, true};
                for (const auto& child : node.children) {
                    out = intersect_support(out, value_support(*child));
                }
                return out;
            }
            case Kind::subtract:
                return subtract_support(value_support(*node.children.front()),
                                        value_support(*node.children.back()));
            case Kind::multiply:
                if (node.children.size() == 2) {
                    return multiply_support(value_support(*node.children.front()),
                                            value_support(*node.children.back()));
                }
                if (const std::optional<int> folded = constant_value(node)) {
                    return ValueSupport{{*folded}, true};
                }
                return scale_support(value_support(*node.children.front()), node.value);
            case Kind::repeat: {
                ValueSupport child = value_support(*node.children.front());
                ValueSupport out = child;
                for (int i = 1; i < node.count; ++i) {
                    out = intersect_support(out, child);
                }
                return out;
            }
            case Kind::condition:
                return ValueSupport{{0, 1}, true};
            case Kind::keep: {
                ValueSupport child = value_support(*node.children.front());
                std::set<std::vector<int>> current{{}};
                for (int i = 0; i < node.count; ++i) {
                    std::set<std::vector<int>> next;
                    for (const auto& tuple : current) {
                        for (int value : child.values) {
                            std::vector<int> grown = tuple;
                            grown.push_back(value);
                            std::sort(grown.begin(), grown.end());
                            next.insert(std::move(grown));
                            if (next.size() > max_keep_tuples) {
                                throw Error("keep odds exceed computation limit");
                            }
                        }
                    }
                    current = std::move(next);
                }
                ValueSupport out;
                out.complete = child.complete;
                for (const auto& tuple : current) {
                    add_support_value(out, kept_total(tuple, node.ranks, node.keep_high));
                }
                return out;
            }
            case Kind::explode:
                return explode_support(value_support(*node.children.front()), node.cond, node.value,
                                       node.count);
            case Kind::divide:
                return value_support(*node.children.back());
        }
        throw Error("unknown roll kind");
    }

    static std::optional<int> min_support_value(const ValueSupport& support) {
        if (support.values.empty()) {
            return std::nullopt;
        }
        return *support.values.begin();
    }

    static std::optional<int> max_support_value(const ValueSupport& support) {
        if (support.values.empty()) {
            return std::nullopt;
        }
        return *support.values.rbegin();
    }

    static bool supports_share_value(const ValueSupport& left, const ValueSupport& right) {
        for (int value : left.values) {
            if (right.values.count(value) != 0) {
                return true;
            }
        }
        return false;
    }

    static bool explode_reaches_target(const Node& child, Cond cond, int threshold,
                                       int max_explosions, int target) {
        const ValueSupport inner = value_support(child);
        std::set<int> finished;
        std::set<int> exploding;
        for (int value : inner.values) {
            if (value == target) {
                return true;
            }
            if (matches(cond, value, threshold, 0)) {
                exploding.insert(value);
            } else {
                finished.insert(value);
            }
        }

        constexpr int safety_cap = 100000;
        const bool software_limit = max_explosions < 0;
        if (software_limit && support_always_explodes(inner, cond, threshold)) {
            return false;
        }

        int explosions = 0;
        while (!exploding.empty()) {
            if (!software_limit && explosions >= max_explosions) {
                return false;
            }
            if (software_limit && explosions >= safety_cap) {
                return false;
            }

            std::set<int> next_finished = finished;
            std::set<int> next_exploding;
            for (int pending : exploding) {
                for (int roll : inner.values) {
                    const int total = pending + roll;
                    if (total == target) {
                        return true;
                    }
                    if (matches(cond, roll, threshold, 0)) {
                        next_exploding.insert(total);
                    } else {
                        next_finished.insert(total);
                    }
                }
            }
            if (software_limit && next_finished.size() + next_exploding.size() > MaxOddsSize) {
                return false;
            }
            finished = std::move(next_finished);
            exploding = std::move(next_exploding);
            ++explosions;
        }

        for (int value : exploding) {
            if (value == target) {
                return true;
            }
        }
        return false;
    }

    static bool total_reachable(const Node& node, int target) {
        switch (node.kind) {
            case Kind::constant:
                return node.value == target;
            case Kind::die:
                return target >= 1 && target <= node.sides;
            case Kind::weighted:
                for (const auto& [face, weight] : node.faces) {
                    (void)weight;
                    if (face == target) {
                        return true;
                    }
                }
                return false;
            case Kind::sum:
                if (node.children.size() == 1) {
                    return total_reachable(*node.children.front(), target);
                }
                return total_reachable(
                           *node.children.front(),
                           target -
                               min_support_value(value_support(*node.children.back())).value_or(0)) ||
                       total_reachable(
                           *node.children.front(),
                           target -
                               max_support_value(value_support(*node.children.back())).value_or(0));
            case Kind::subtract: {
                if (const std::optional<int> constant = constant_value(*node.children.back())) {
                    return total_reachable(*node.children.front(), target + *constant);
                }
                const ValueSupport right_support = value_support(*node.children.back());
                for (int subtrahend : right_support.values) {
                    if (total_reachable(*node.children.front(), target + subtrahend)) {
                        return true;
                    }
                }
                return false;
            }
            case Kind::multiply:
                if (node.children.size() == 2) {
                    const ValueSupport left = value_support(*node.children.front());
                    for (int factor : left.values) {
                        if (factor != 0 && target % factor == 0 &&
                            total_reachable(*node.children.back(), target / factor)) {
                            return true;
                        }
                    }
                    return false;
                }
                if (node.value != 0 && target % node.value == 0) {
                    return total_reachable(*node.children.front(), target / node.value);
                }
                return false;
            case Kind::repeat:
                return node.count == 1 && total_reachable(*node.children.front(), target);
            case Kind::condition:
                return target == 0 || target == 1;
            case Kind::explode:
                return explode_reaches_target(*node.children.front(), node.cond, node.value,
                                               node.count, target);
            case Kind::keep:
            case Kind::divide:
                return false;
        }
        return false;
    }

    static DivisorZero analyze_subtract_zero(const Node& left, const Node& right,
                                             const ValueSupport& left_support,
                                             const ValueSupport& right_support) {
        if (supports_share_value(left_support, right_support)) {
            return DivisorZero::possible;
        }
        if (left_support.complete && right_support.complete) {
            return DivisorZero::never;
        }
        if (const std::optional<int> constant = constant_value(right)) {
            if (total_reachable(left, *constant)) {
                return DivisorZero::possible;
            }
            const auto left_min = min_support_value(left_support);
            const auto left_max = max_support_value(left_support);
            if (left_support.complete && left_min && left_max &&
                (*constant < *left_min || *constant > *left_max)) {
                return DivisorZero::never;
            }
            return DivisorZero::uncertain;
        }
        const auto left_min = min_support_value(left_support);
        const auto left_max = max_support_value(left_support);
        const auto right_min = min_support_value(right_support);
        const auto right_max = max_support_value(right_support);
        if (left_support.complete && right_support.complete && left_min && right_max &&
            *left_min > *right_max) {
            return DivisorZero::never;
        }
        if (left_support.complete && right_support.complete && left_max && right_min &&
            *left_max < *right_min) {
            return DivisorZero::never;
        }
        return DivisorZero::uncertain;
    }

    static DivisorZero analyze_divisor_zero(const Node& node) {
        switch (node.kind) {
            case Kind::die:
                return DivisorZero::never;
            case Kind::weighted:
                for (const auto& [face, weight] : node.faces) {
                    (void)weight;
                    if (face == 0) {
                        return DivisorZero::possible;
                    }
                }
                return DivisorZero::never;
            case Kind::constant:
                return node.value == 0 ? DivisorZero::possible : DivisorZero::never;
            case Kind::sum: {
                const ValueSupport support = value_support(node);
                if (support.values.count(0) != 0) {
                    return DivisorZero::possible;
                }
                if (support.complete) {
                    return DivisorZero::never;
                }
                const auto min_v = min_support_value(support);
                const auto max_v = max_support_value(support);
                if (min_v && *min_v > 0) {
                    return DivisorZero::never;
                }
                if (max_v && *max_v < 0) {
                    return DivisorZero::never;
                }
                return DivisorZero::uncertain;
            }
            case Kind::subtract: {
                const ValueSupport left_support = value_support(*node.children.front());
                const ValueSupport right_support = value_support(*node.children.back());
                return analyze_subtract_zero(*node.children.front(), *node.children.back(),
                                             left_support, right_support);
            }
            case Kind::multiply: {
                const ValueSupport support = value_support(node);
                if (support.values.count(0) != 0) {
                    return DivisorZero::possible;
                }
                if (support.complete) {
                    return DivisorZero::never;
                }
                return DivisorZero::uncertain;
            }
            case Kind::condition:
                return DivisorZero::never;
            case Kind::repeat:
            case Kind::keep:
            case Kind::explode: {
                const ValueSupport support = value_support(node);
                if (support.values.count(0) != 0) {
                    return DivisorZero::possible;
                }
                if (support.complete) {
                    return DivisorZero::never;
                }
                if (node.kind == Kind::explode && is_die_kind(node.children.front()->kind)) {
                    const auto min_v = min_support_value(support);
                    if (min_v && *min_v > 0) {
                        return DivisorZero::never;
                    }
                }
                return DivisorZero::uncertain;
            }
            case Kind::divide:
                return analyze_divisor_zero(*node.children.back());
        }
        throw Error("unknown roll kind");
    }

    static void ensure_divisor_nonzero(const Node& node) {
        const DivisorZero status = analyze_divisor_zero(node);
        if (status == DivisorZero::possible) {
            throw Error("division by zero");
        }
        if (status == DivisorZero::uncertain) {
            throw Error("cannot validate divisor for division");
        }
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

    static void validate_for_roll(const Node& node) {
        switch (node.kind) {
            case Kind::die:
            case Kind::weighted:
            case Kind::constant:
                return;
            case Kind::divide: {
                ensure_divisor_nonzero(*node.children.back());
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

    static bool subtract_right_needs_parens(const Node& node) {
        return node.kind == Kind::sum || node.kind == Kind::subtract || node.kind == Kind::condition ||
               node.kind == Kind::keep ||
               (node.kind == Kind::repeat && !is_die_kind(node.children.front()->kind));
    }

    static std::string print_subtract_right(const Node& node) {
        std::string body = print_node(node);
        if (subtract_right_needs_parens(node)) {
            body = "(" + body + ")";
        }
        return body;
    }

    static bool infix_operand_needs_parens(const Node& node) {
        return node.kind == Kind::sum || node.kind == Kind::subtract || node.kind == Kind::condition ||
               node.kind == Kind::multiply || node.kind == Kind::divide ||
               (node.kind == Kind::repeat && !is_die_kind(node.children.front()->kind));
    }

    static std::string print_infix_operand(const Node& node) {
        std::string body = print_node(node);
        if (infix_operand_needs_parens(node)) {
            body = "(" + body + ")";
        }
        return body;
    }

    static const char* divide_op_text(RoundMode mode) {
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

    static Odds explode_odds(const Odds& inner, Cond cond, int threshold, int max_explosions) {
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
        if (software_limit && always_explodes(inner, cond, threshold)) {
            throw Error("explode condition is always true");
        }
        int explosions = 0;
        while (exploding.size() > 0) {
            if (!software_limit && explosions >= max_explosions) {
                break;
            }
            if (software_limit && explosions >= safety_cap) {
                break;
            }
            Odds next_finished = finished.copy();
            check_status(next_finished.scale(inner.total()), "explode odds");
            Odds next_exploding = make_odds();
            for (const auto& pending : exploding.entries()) {
                for (const auto& roll : inner.entries()) {
                    const int total = pending.data + roll.data;
                    if (matches(cond, roll.data, threshold, 0)) {
                        add_scaled(next_exploding, total, pending.weight, roll.weight);
                    } else {
                        add_scaled(next_finished, total, pending.weight, roll.weight);
                    }
                }
            }
            if (software_limit && next_finished.size() + next_exploding.size() > MaxOddsSize) {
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
        return finished;
    }

    static int kept_total(std::vector<int> values, const std::vector<int>& ranks, bool high) {
        std::sort(values.begin(), values.end());
        if (high) {
            std::reverse(values.begin(), values.end());
        }
        int total = 0;
        for (int rank : ranks) {
            total += values[static_cast<std::size_t>(rank - 1)];
        }
        return total;
    }

    static Odds keep_odds(const Odds& child, int times, const std::vector<int>& ranks, bool high) {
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

    static void collect_sum(const Node& node, std::vector<const Node*>& parts) {
        if (node.kind != Kind::sum) {
            parts.push_back(&node);
            return;
        }
        for (const auto& child : node.children) {
            collect_sum(*child, parts);
        }
    }

    static bool prints_with_trailing_keep_suffix(const Node& node) {
        switch (node.kind) {
            case Kind::keep:
                return true;
            case Kind::sum: {
                std::vector<const Node*> parts;
                collect_sum(node, parts);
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

    static bool subtract_left_needs_parens(const Node& node) {
        return node.kind == Kind::condition || node.kind == Kind::keep || node.kind == Kind::sum ||
               prints_with_trailing_keep_suffix(node);
    }

    static bool sum_summand_needs_parens(const Node& node) {
        return node.kind == Kind::condition;
    }

    static std::string print_subtract_left(const Node& node) {
        std::string body = print_node(node);
        if (subtract_left_needs_parens(node)) {
            body = "(" + body + ")";
        }
        return body;
    }

    static std::string print_keep_suffix(const Node& node) {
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
        out << (node.keep_high ? "k" : "kl");
        for (std::size_t i = 0; i < node.ranks.size(); ++i) {
            if (i != 0) {
                out << ',';
            }
            out << node.ranks[i];
        }
        return out.str();
    }

    static std::string print_weighted(const Node& node) {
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

    static std::string print_node(const Node& node) {
        switch (node.kind) {
            case Kind::die:
                return "1d" + std::to_string(node.sides);
            case Kind::weighted:
                return "1" + print_weighted(node);
            case Kind::constant:
                return std::to_string(node.value);
            case Kind::sum: {
                std::vector<const Node*> parts;
                collect_sum(node, parts);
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
                                  child.kind == Kind::multiply || child.kind == Kind::divide ||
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

    template <class URBG>
    static Outcome evaluate(const Node& node, URBG& rng) {
        Outcome outcome;
        switch (node.kind) {
            case Kind::die: {
                std::uniform_int_distribution<int> dist(1, node.sides);
                const int face = dist(rng);
                outcome.total = face;
                outcome.dice = {face};
                return outcome;
            }
            case Kind::weighted: {
                unsigned long long total = 0;
                for (const auto& entry : node.faces) {
                    total += static_cast<unsigned long long>(entry.second);
                }
                std::uniform_int_distribution<unsigned long long> dist(0, total - 1);
                unsigned long long ticket = dist(rng);
                int face = node.faces.back().first;
                for (const auto& [candidate, weight] : node.faces) {
                    if (ticket < static_cast<unsigned long long>(weight)) {
                        face = candidate;
                        break;
                    }
                    ticket -= static_cast<unsigned long long>(weight);
                }
                outcome.total = face;
                outcome.dice = {face};
                return outcome;
            }
            case Kind::constant:
                outcome.total = node.value;
                return outcome;
            case Kind::sum:
                for (const auto& child : node.children) {
                    Outcome part = evaluate(*child, rng);
                    outcome.total += part.total;
                    collect_dice(part, outcome.dice);
                    outcome.children.push_back(std::move(part));
                }
                return outcome;
            case Kind::subtract: {
                Outcome left_part = evaluate(*node.children.front(), rng);
                Outcome right_part = evaluate(*node.children.back(), rng);
                collect_dice(left_part, outcome.dice);
                collect_dice(right_part, outcome.dice);
                outcome.children.push_back(std::move(left_part));
                outcome.children.push_back(std::move(right_part));
                outcome.total =
                    subtract_total(outcome.children[0].total, outcome.children[1].total);
                return outcome;
            }
            case Kind::repeat:
                for (int i = 0; i < node.count; ++i) {
                    Outcome part = evaluate(*node.children.front(), rng);
                    outcome.total += part.total;
                    collect_dice(part, outcome.dice);
                    outcome.children.push_back(std::move(part));
                }
                return outcome;
            case Kind::condition: {
                Outcome part = evaluate(*node.children.front(), rng);
                outcome.dice = part.dice;
                outcome.children.push_back(part);
                outcome.total =
                    matches(node.cond, part.total, node.value, node.range_hi) ? 1 : 0;
                return outcome;
            }
            case Kind::keep: {
                std::vector<Outcome> parts;
                std::vector<int> totals;
                parts.reserve(static_cast<std::size_t>(node.count));
                totals.reserve(static_cast<std::size_t>(node.count));
                for (int i = 0; i < node.count; ++i) {
                    Outcome part = evaluate(*node.children.front(), rng);
                    totals.push_back(part.total);
                    collect_dice(part, outcome.dice);
                    parts.push_back(std::move(part));
                }
                outcome.total = kept_total(totals, node.ranks, node.keep_high);
                outcome.children = std::move(parts);
                return outcome;
            }
            case Kind::explode: {
                constexpr int safety_cap = 100000;
                if (node.count < 0 &&
                    always_explodes(build_odds(*node.children.front()), node.cond, node.value)) {
                    throw Error("explode condition is always true");
                }
                int explosions = 0;
                while (true) {
                    Outcome part = evaluate(*node.children.front(), rng);
                    outcome.total += part.total;
                    collect_dice(part, outcome.dice);
                    const bool triggered =
                        matches(node.cond, part.total, node.value, node.range_hi);
                    outcome.children.push_back(std::move(part));
                    if (!triggered) {
                        return outcome;
                    }
                    if (node.count >= 0 && explosions >= node.count) {
                        return outcome;
                    }
                    if (explosions >= safety_cap) {
                        throw Error("explode exceeded safety cap");
                    }
                    ++explosions;
                }
            }
            case Kind::multiply: {
                if (node.children.size() == 2) {
                    Outcome left_part = evaluate(*node.children.front(), rng);
                    Outcome right_part = evaluate(*node.children.back(), rng);
                    collect_dice(left_part, outcome.dice);
                    collect_dice(right_part, outcome.dice);
                    outcome.children.push_back(std::move(left_part));
                    outcome.children.push_back(std::move(right_part));
                    outcome.total =
                        scaled_total(outcome.children[0].total, outcome.children[1].total);
                    return outcome;
                }
                Outcome part = evaluate(*node.children.front(), rng);
                outcome.dice = part.dice;
                outcome.children.push_back(std::move(part));
                outcome.total = scaled_total(part.total, node.value);
                return outcome;
            }
            case Kind::divide: {
                Outcome left_part = evaluate(*node.children.front(), rng);
                Outcome right_part = evaluate(*node.children.back(), rng);
                collect_dice(left_part, outcome.dice);
                collect_dice(right_part, outcome.dice);
                outcome.children.push_back(std::move(left_part));
                outcome.children.push_back(std::move(right_part));
                outcome.total = divide_total(outcome.children[0].total, outcome.children[1].total,
                                             node.divide_round);
                return outcome;
            }
        }
        throw Error("unknown roll kind");
    }
};

}  // namespace dice::detail
