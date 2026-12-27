#pragma once

#include "dice/detail/hooks.hpp"
#include "dice/detail/parse.hpp"
#include "dice/detail/roll.hpp"
#include "dice/error.hpp"
#include "dice/outcome.hpp"
#include "dice/round_mode.hpp"
#include "dice/version.hpp"
#include "odds/odds.hpp"

#include <cstddef>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>

namespace dice::long_double {

using RoundMode = dice::RoundMode;

/// Stop growing an odds object once it has this many entries.
inline constexpr std::size_t max_odds_size = 2000;

/// Approximate `long double` mass distribution over roll totals.
using Odds = odds::OddsLongDouble<int, int, detail::IntHash, odds::IdentityCopy, odds::NoHook,
                                  odds::NoHook, detail::SumConvolve>;

using Roll = detail::BasicRoll<Odds, max_odds_size>;

/// n-sided die with faces `1..n`.
inline Roll d(int sides) { return Roll::die(sides); }

/// Weighted die. Each pair is `{face, weight}`.
inline Roll weighted(std::initializer_list<std::pair<int, int>> faces) {
    return Roll::weighted(faces);
}

/// Constant roll with a single outcome.
inline Roll constant(int value) { return Roll::constant(value); }

/// Parse a roll string. Whitespace is ignored.
inline Roll parse(std::string_view text) { return detail::parse_roll<Roll>(text); }

/// Canonical string for `roll`.
inline std::string save(const Roll& roll) { return roll.str(); }

}  // namespace dice::long_double
