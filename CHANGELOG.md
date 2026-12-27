# Changelog

## 0.1.0 — 2026-12-26

Internal release for use before a public 1.0.0.

### Fixed

- Unlimited explode on equals, such as `1d6!==6`, parses as explode while the roll equals 6 (#28).
- Comparisons bind looser than `+` and `-`, so `1d20+5>=13` and `2d6-1>=10` check the full total (#27).
- Saved sums parenthesize conditioned summands so `(1d6>=4)+1` and `1d6+(1d6>=4)` round-trip.
- `dice analyze` keeps the 1σ band when extra `sd` arguments are given (#21).
- Integers that do not fit in `int` are rejected in roll strings (#1).
- Unlimited explode whose condition is always true throws `dice::Error` (#2).
- Huge dice, keep, explode, and oversized odds tables throw `dice::Error` (#3).
- `dice roll`, `dice odds`, and `dice analyze` use `int` mode when `HOME` and `XDG_CONFIG_HOME` are unset (#4).
- README examples, notation, install, and quoting match current CLI and library behavior (#6).
- README states compiler requirements, odds install order, and CMake consumption (#22).
- README documents `CMAKE_PREFIX_PATH` when `odds` is installed outside a default prefix (#25).

### Changed

- Comparisons bind after the full additive expression. Unparenthesized `1d6>=4+1` is rejected; write `(1d6>=4)+1`. `1d6+1d6>=4` checks the sum of both dice.
- `int` mode prints `total` and `weight` as JSON numbers and includes `percent` (#5).

### Added

- Expression division: `d6/d4`, `d6/^4`, `d6/~d4`, and `Roll::divide(Roll, RoundMode)` divide independent totals with floor, ceiling, or nearest rounding (#35). Divisor validation uses bounded support analysis instead of truncated odds tables and reports `cannot validate divisor for division` when zero cannot be ruled out within explode and odds limits.
- Expression subtraction: `d6-d4`, `2d12-(d4+3)`, and `Roll::subtract(Roll)` subtract independent totals (#34).
- Expression multiplication: `d6*d4`, `(2d12+3)*d4`, and `Roll::multiply(Roll)` multiply independent totals (#33).
- Range conditions: `1d6[3,5]` checks that the total is in `[3, 5]` (#29).
- Keep-rank spans: `4d6k2-4` keeps ranks 2, 3, and 4. Subtract after keep with parentheses, as in `(4d6k2)-4` (#29).
- Face multiplication: `2d6*3` and `Roll::multiply` (#8).
- Weighted dice: `d{1:1,6:2}` and `weighted()` (#9).
- `dice analyze` and library `median()` / `stddev()` (#17).
- `dice --version` prints `0.1.0`.
- GitHub Actions CI on GCC and Clang, including install and a `find_package(dice)` consumer.
