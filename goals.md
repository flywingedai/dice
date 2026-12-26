# Goals

C++ dice package. Extra roll kinds can wait until the core model is settled.

## Must have

- [x] Rewrite in C++
- [x] CMake project, C++20, same general shape as `odds`
- [x] Header-only if possible
- [x] Namespace `dice`
- [x] Use the C++ `odds` package (`flywingedai/odds` 0.1.0); do not vendor or duplicate `odds` in this repo
- [x] Two mass backends: bigint and long double
- [x] Headers: `#include <dice/bigint.hpp>` and `#include <dice/long_double.hpp>`
- [x] Same API on both backends
- [x] Combine both backends into one header if that stays clean
- [x] Create a roll by chaining, in the style `2*d(6) + 2`
- [x] `+` sums independent rolls
- [x] `2*d(6)` and `d(6)+d(6)` are the same roll
- [x] `*` in v1 means repetition, not face multiplication
- [x] n-sided dice with faces `1..n`
- [x] Add dice / rolls together, including mixed pools (`d(6) + d(8) + 2`)
- [x] Constants as a one-entry odds object
- [x] Conditions rewrite a roll's odds and rolls to 0/1: at least, at most, inclusive range
- [x] Example: `1d6>=3` → about 66% `1` and 33% `0`
- [x] After a condition, that roll stays 0/1
- [x] Probability queries such as `at_least`, `at_most`, and `range` on a roll
- [x] Count successes by summing conditioned rolls, e.g. `(d(6)>=4) + (d(8)>=4) + (d(10)>=4)`
- [x] Sample from the completed odds
- [x] Also roll by evaluating each part individually
- [x] A concrete roll shows the individual dice that contributed
- [x] After a condition, a concrete roll still shows what the dice did; the total is 0 or 1
- [x] Default RNG, plus an explicit seed/engine for reproducible draws
- [x] Public access to the finished odds object
- [x] Mean / expected value from the finished odds
- [x] Reject invalid input by throwing and aborting the call
- [x] Minimal test suite for now

## Design goals for later

- [x] Create a roll from a string of characters
- [x] Loader/saver that parses those strings
- [ ] Straight face multiplication, with its own notation
- [x] Keep, including advantage/disadvantage as `kh1` / `kl1`
- [x] Explode
- [ ] Weighted dice and other roll kinds
- [ ] Monte Carlo `AnalyzeN` / `AnalyzeTime`
- [x] CLI: `dice roll`, `dice odds`, and `dice mode int|float`

String notation is a repository goal. Parser rules wait until after this first rewrite.

## Odds dependency

Use installed `odds` 0.1.0 when present. Otherwise consume a sibling checkout. Do not copy `odds` sources into this repo.

## Caching

Build each roll's odds when needed. Skip a shared cache unless a cheap per-object cache falls out naturally.

## Tests

Keep the first suite small. Expand it together after the bones work.

## Open

None for the first rewrite bones. Implementation can start when you want it.
