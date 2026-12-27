#pragma once

#include "dice/error.hpp"
#include "odds/bigint.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <vector>

namespace dice::detail {

inline int add_total(int left, int right) {
    const long long total =
        static_cast<long long>(left) + static_cast<long long>(right);
    if (total < std::numeric_limits<int>::min() || total > std::numeric_limits<int>::max()) {
        throw Error("added total does not fit in int");
    }
    return static_cast<int>(total);
}

struct IntHash {
    constexpr int operator()(int value) const noexcept { return value; }
};

template <class Weight>
Weight unit_weight() {
    if constexpr (std::is_same_v<Weight, odds::BigInt>) {
        return odds::BigInt{1};
    } else {
        return static_cast<Weight>(1);
    }
}

template <class Weight>
Weight int_weight(int weight) {
    if constexpr (std::is_same_v<Weight, odds::BigInt>) {
        return odds::BigInt{static_cast<std::uint64_t>(weight)};
    } else {
        return static_cast<Weight>(weight);
    }
}

template <class Weight>
long double weight_to_long_double(const Weight& weight) {
    if constexpr (std::is_same_v<Weight, odds::BigInt>) {
        return static_cast<long double>(odds::bigint_to_double(weight));
    } else {
        return static_cast<long double>(weight);
    }
}

/// Fraction of total mass as `double`, without converting huge integers independently.
template <class Weight>
double weight_fraction_as_double(const Weight& numerator, const Weight& denominator) {
    if constexpr (std::is_same_v<Weight, odds::BigInt>) {
        return odds::bigint_ratio_as_double(numerator, denominator);
    } else {
        return static_cast<double>(weight_to_long_double(numerator) /
                                   weight_to_long_double(denominator));
    }
}

#ifdef DICE_COUNT_ODDS_BUILDS
inline int& odds_build_counter() {
    static int count = 0;
    return count;
}

inline void reset_odds_build_counter() { odds_build_counter() = 0; }

inline int odds_build_count() { return odds_build_counter(); }
#endif

template <class Odds>
long double mean_from_odds_table(const Odds& dist) {
    using Weight = std::decay_t<decltype(dist.total())>;
    const Weight& total = dist.total();
    if constexpr (std::is_same_v<Weight, odds::BigInt>) {
        if (total.is_zero()) {
            throw Error("mean of an empty roll");
        }
        long double weighted = 0.0L;
        for (const auto& entry : dist.entries()) {
            weighted += static_cast<long double>(entry.data) *
                        weight_fraction_as_double(entry.weight, total);
        }
        return weighted;
    }
    const long double total_ld = weight_to_long_double(total);
    if (total_ld == 0.0L) {
        throw Error("mean of an empty roll");
    }
    long double weighted = 0.0L;
    for (const auto& entry : dist.entries()) {
        weighted += static_cast<long double>(entry.data) * weight_to_long_double(entry.weight);
    }
    return weighted / total_ld;
}

/// True when `cumulative` has reached the documented 50% threshold (smallest total at >= half).
template <class Weight>
bool weight_reaches_median_mass(const Weight& cumulative, const Weight& total) {
    if constexpr (std::is_same_v<Weight, odds::BigInt>) {
        odds::BigInt twice = cumulative;
        twice += cumulative;
        return twice >= total;
    } else {
        return static_cast<long double>(cumulative) * 2.0L >= static_cast<long double>(total);
    }
}

template <class Weight>
Weight weight_add(Weight left, const Weight& right) {
    left += right;
    return left;
}

/// Smallest total whose cumulative mass is at least 50%.
template <class Odds>
int median_from_odds_table(const Odds& dist) {
    using Weight = std::decay_t<decltype(dist.total())>;
    const Weight& total = dist.total();
    if constexpr (std::is_same_v<Weight, odds::BigInt>) {
        if (total.is_zero()) {
            throw Error("median of an empty roll");
        }
        auto entries = dist.entries();
        std::sort(entries.begin(), entries.end(),
                  [](const auto& left, const auto& right) { return left.data < right.data; });
        Weight cumulative{};
        for (const auto& entry : entries) {
            cumulative = weight_add(cumulative, entry.weight);
            if (weight_reaches_median_mass(cumulative, total)) {
                return entry.data;
            }
        }
        return entries.back().data;
    }
    const long double total_ld = weight_to_long_double(total);
    if (total_ld == 0.0L) {
        throw Error("median of an empty roll");
    }
    auto entries = dist.entries();
    std::sort(entries.begin(), entries.end(),
              [](const auto& left, const auto& right) { return left.data < right.data; });
    long double cumulative = 0.0L;
    const long double half = total_ld / 2.0L;
    for (const auto& entry : entries) {
        cumulative += weight_to_long_double(entry.weight);
        if (cumulative >= half) {
            return entry.data;
        }
    }
    return entries.back().data;
}

/// Population standard deviation of totals in `dist`.
template <class Odds>
long double stddev_from_odds_table(const Odds& dist) {
    using Weight = std::decay_t<decltype(dist.total())>;
    const Weight& total = dist.total();
    if constexpr (std::is_same_v<Weight, odds::BigInt>) {
        if (total.is_zero()) {
            throw Error("stddev of an empty roll");
        }
    } else if (weight_to_long_double(total) == 0.0L) {
        throw Error("stddev of an empty roll");
    }
    const long double mu = mean_from_odds_table(dist);
    if constexpr (std::is_same_v<Weight, odds::BigInt>) {
        long double sq = 0.0L;
        for (const auto& entry : dist.entries()) {
            const long double delta = static_cast<long double>(entry.data) - mu;
            sq += delta * delta * weight_fraction_as_double(entry.weight, total);
        }
        return std::sqrt(sq);
    }
    const long double total_ld = weight_to_long_double(total);
    long double sq = 0.0L;
    for (const auto& entry : dist.entries()) {
        const long double delta = static_cast<long double>(entry.data) - mu;
        sq += delta * delta * weight_to_long_double(entry.weight);
    }
    return std::sqrt(sq / total_ld);
}

template <class Odds>
double range_fraction_from_odds_table(const Odds& dist, int lo, int hi) {
    using Weight = std::decay_t<decltype(dist.total())>;
    const Weight& total = dist.total();
    if constexpr (std::is_same_v<Weight, odds::BigInt>) {
        if (total.is_zero()) {
            throw Error("probability of an empty roll");
        }
    } else if (weight_to_long_double(total) == 0.0L) {
        throw Error("probability of an empty roll");
    }
    const auto mass =
        dist.condition_weight([&](const auto& entry) { return entry.data >= lo && entry.data <= hi; });
    return weight_fraction_as_double(mass, total);
}

template <class Weight>
Weight weight_mul(const Weight& left, const Weight& right) {
    if constexpr (std::is_same_v<Weight, odds::BigInt>) {
        return odds::multiply(left, right);
    } else {
        return left * right;
    }
}

/// Convolution hook: independent integer rolls add.
struct SumConvolve {
    template <class Odds, class Entry>
    std::vector<Entry> operator()(Odds*, const Entry& left, const Entry& right) const {
        const int next = add_total(left.data, right.data);
        return {Entry{next, next, unit_weight<std::decay_t<decltype(left.weight)>>()}};
    }
};

}  // namespace dice::detail
