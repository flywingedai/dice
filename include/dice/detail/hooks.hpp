#pragma once

#include "odds/bigint.hpp"

#include <cstdint>
#include <type_traits>
#include <vector>

namespace dice::detail {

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

template <class Weight>
Weight weight_add(Weight left, const Weight& right) {
    left += right;
    return left;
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
        const int next = left.data + right.data;
        return {Entry{next, next, unit_weight<std::decay_t<decltype(left.weight)>>()}};
    }
};

}  // namespace dice::detail
