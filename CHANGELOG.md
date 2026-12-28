# Changelog

## 0.1.2 — 2026-12-27

Dice 0.1.2 requires [`odds` 0.1.1](https://github.com/flywingedai/odds/releases/tag/v0.1.1) or newer for overflow-safe BigInt weight percents and the scale-safe ratio helper ([odds#38](https://github.com/flywingedai/odds/issues/38), [odds#39](https://github.com/flywingedai/odds/pull/39)).

### Added

- Optional `--mode int|float` before the expression on `roll`, `odds`, and `analyze` without reading or updating the saved mode file (#51).
- Optional `--seed N` on `dice roll` for reproducible face and total output (#52).

### Fixed

- Roll totals and odds convolution reject `int` overflow instead of wrapping (#42).
- Saved notation round-trips without changing roll semantics when reparsed (#43).
- Truncated unlimited-explode odds no longer claim an explode condition is always true; `odds_with_metadata()`, `odds_complete()`, and JSON `"complete"` expose truncation (#45). Repro: `dice odds '(1d6!==6)!<=1000'` finishes with `"complete": false` instead of `explode condition is always true`; a scripted `d6` roll of 167 sixes then a one totals 1003 on `(1d6!==6)!<=1000` (the pre-fix guard threw on the truncated inner proxy). `dice roll` with an uncontrolled RNG can still hit the explosion safety cap; `1d1!>=1` still throws.
- BigInt `median`, `mean`, `stddev`, and probability queries use exact integer mass and scale-safe ratios (#44). Repro: `dice analyze '100(4d6>=14)'` no longer prints `-nan` mean/stddev (finite `55.63` / `4.968`, median `56`); `dice analyze '((4d{0:2147483647,1:1}==4)+d2)>=2'` median is `1` instead of `0`.
- `dice analyze` requires one expression argument; extra argv values are `sd` bands (#46). Repro: `dice analyze 2 d6 3` errors instead of analyzing `2d63` without the 3σ band; `dice analyze '2d6' 1 2 3` still prints 1σ–3σ bands.
- `dice analyze` rejects non-finite derived statistics and band bounds before printing JSON (#47). Repro: `dice analyze 2d6 1e4932` exits 1 with stderr instead of partial JSON containing `-inf`/`inf` bounds.

### Changed

- CLI tests isolate config and working directories; CI adds Clang UBSan coverage (#48).
- `dice analyze` builds the odds distribution once per invocation (#49).
- Roll internals split into notation, odds-building, evaluation, and CLI analyze modules (#50).
- Contiguous keep-high and keep-low odds use bounded DP for larger pools (#53).

## 0.1.1 — 2026-12-27

### Added

- Independent expression arithmetic: multiply (`d6*d4`), subtract (`d6-d4`), and divide with floor (`/`), ceiling (`/^`), or nearest rounding with halves away from zero (`/~`). Available in the CLI and both C++ backends (#33, #34, #35).
- Inclusive range checks such as `1d6[3,5]` and keep-rank spans such as `4d6k2-4` (#29).

### Fixed

- Unlimited explode on equals, such as `1d6!==6`, rerolls and adds while the latest roll equals 6 (#28).
- Comparisons bind after arithmetic. Saved expressions preserve grouped checks and arithmetic operands (#27, #33, #34, #35).

### Changed

- Reorganized the README notation reference around features, precedence, and shell quoting (#36).

## 0.1.0 — 2026-12-26

Internal release for use before a public 1.0.0.

### Fixed

- `dice analyze` keeps the 1σ band when extra `sd` arguments are given (#21).
- Integers that do not fit in `int` are rejected in roll strings (#1).
- Unlimited explode whose condition is always true throws `dice::Error` (#2).
- Huge dice, keep, explode, and oversized odds tables throw `dice::Error` (#3).
- `dice roll`, `dice odds`, and `dice analyze` use `int` mode when `HOME` and `XDG_CONFIG_HOME` are unset (#4).
- README examples, notation, install, and quoting match current CLI and library behavior (#6).
- README states compiler requirements, odds install order, and CMake consumption (#22).
- README documents `CMAKE_PREFIX_PATH` when `odds` is installed outside a default prefix (#25).

### Changed

- `int` mode prints `total` and `weight` as JSON numbers and includes `percent` (#5).

### Added

- Face multiplication: `2d6*3` and `Roll::multiply` (#8).
- Weighted dice: `d{1:1,6:2}` and `weighted()` (#9).
- `dice analyze` and library `median()` / `stddev()` (#17).
- `dice --version` prints `0.1.0`.
- GitHub Actions CI on GCC and Clang, including install and a `find_package(dice)` consumer.
