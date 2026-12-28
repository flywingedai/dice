#pragma once

#include "dice/detail/hooks.hpp"
#include "dice/detail/roll_ast.hpp"
#include "dice/detail/roll_evaluate.hpp"
#include "dice/detail/roll_notation.hpp"
#include "dice/detail/roll_odds_build.hpp"
#include "dice/error.hpp"
#include "dice/outcome.hpp"
#include "dice/round_mode.hpp"
#include "odds/error.hpp"

#include <cmath>
#include <cstddef>
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace dice::detail {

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

    struct OddsWithMetadata {
        Odds dist;
        bool complete = true;
    };

    /// Exact odds table plus whether unlimited-explode truncation may omit outcomes.
    OddsWithMetadata odds_with_metadata() const {
        OddsBuild build = build_odds_meta(*node_);
        const bool complete = build.complete;
        return {checked_odds(std::move(build.dist)), complete};
    }

    Odds odds() const {
        OddsBuild build = build_odds_meta(*node_);
        return checked_odds(std::move(build.dist));
    }

    /// False when unlimited-explode truncation may omit outcomes; stats from `odds()` are approximate.
    bool odds_complete() const { return build_odds_meta(*node_).complete; }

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

    long double mean() const { return mean_from_odds_table(odds()); }

    /// Smallest total whose cumulative mass is at least 50%.
    int median() const { return median_from_odds_table(odds()); }

    /// Population standard deviation of the total.
    long double stddev() const { return stddev_from_odds_table(odds()); }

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
    using OddsBuild = RollOddsBuild<Odds>;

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
        using Weight = std::decay_t<decltype(dist.total())>;
        const Weight& total = dist.total();
        if constexpr (std::is_same_v<Weight, odds::BigInt>) {
            if (total.is_zero()) {
                throw Error("probability of an empty roll");
            }
        } else if (weight_to_long_double(total) == 0.0L) {
            throw Error("probability of an empty roll");
        }
        const auto mass = dist.condition_weight([&](const auto& entry) { return pred(entry.data); });
        return weight_fraction_as_double(mass, total);
    }

    static Odds build_odds(const Node& node) {
        return RollOddsBuilder<Odds, MaxOddsSize>::build_odds(node);
    }

    static OddsBuild build_odds_meta(const Node& node) {
        return RollOddsBuilder<Odds, MaxOddsSize>::build_odds_meta(node);
    }

    static Odds checked_odds(Odds dist) {
        return RollOddsBuilder<Odds, MaxOddsSize>::checked_odds(std::move(dist));
    }

    static void validate_for_roll(const Node& node) {
        RollOddsBuilder<Odds, MaxOddsSize>::validate_for_roll(node);
    }

    static std::string print_node(const Node& node) { return ::dice::detail::print_node(node); }

    template <class URBG>
    static Outcome evaluate(const Node& node, URBG& rng) {
        return evaluate_roll<Odds, MaxOddsSize>(node, rng);
    }

};

}  // namespace dice::detail
