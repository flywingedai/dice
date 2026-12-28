# dice

CLI for rolling dice, printing outcome odds, and analyzing a finished roll.

Requires GCC or Clang on Linux and C++20.

## Build and test

Building needs [`odds`](https://github.com/flywingedai/odds) 0.1.1. Install it, clone it next to this repo as `../odds`, or pass `-DDICE_ODDS_ROOT=/path/to/odds`. If `odds` is installed outside a default prefix, pass `-DCMAKE_PREFIX_PATH=/path/to/odds/prefix`.

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
./build/dice roll 2d6
```

`make test` runs the same configure, build, and CTest steps. Tests and the CLI build by default when this repository is the top-level project. Pass `-DDICE_BUILD_TESTS=OFF` or `-DDICE_BUILD_CLI=OFF` to skip them.

## Install

Install [`odds`](https://github.com/flywingedai/odds) 0.1.1 before installing dice. Installed dice headers include `odds`, and `find_package(dice)` looks for `odds`. If `odds` is installed outside a default prefix, pass `-DCMAKE_PREFIX_PATH=/path/to/odds/prefix`.

```bash
cmake -S . -B build -DCMAKE_INSTALL_PREFIX=/usr/local
cmake --build build
cmake --install build
```

`make install` installs into the default prefix.

## Usage

```bash
dice roll 2d6
dice roll --seed 42 2d6
dice odds 2d6
dice analyze 2d6
dice analyze 2d6 1 2 3
dice odds --mode float 2d6
dice analyze --mode int '2d6' 2
dice mode int
dice mode float
dice --help
dice --version
```

`dice roll` prints every contributing face, then the total. `dice odds` and `dice analyze` print JSON. `int` mode writes exact weights and percents with 4 significant figures. `float` mode writes percents with 4 significant figures. The default mode is `int`, stored in `$XDG_CONFIG_HOME/dice/mode` or `~/.config/dice/mode`. If neither location is set, `roll`, `odds`, and `analyze` use `int`.

`roll`, `odds`, and `analyze` accept an optional leading `--mode int` or `--mode float` before the expression. That choice applies only to the current invocation and does not read or update the saved mode file. Precedence is: explicit `--mode`, then the saved mode from `dice mode`, then the default `int` when no config is available. `--mode` must appear before the expression; duplicate or malformed `--mode` values are rejected.

`dice roll` alone accepts an optional leading `--seed N` before the expression (`N` is a decimal `uint64`, including `0` and `18446744073709551615`). It fixes `std::mt19937_64` for that invocation so the same seed, expression, and build produce the same faces and total. Reproducibility is not guaranteed across different compilers, standard libraries, or dice versions. `--seed` may appear before or after `--mode`; duplicate, missing, negative, malformed, or out-of-range seeds are rejected. `odds` and `analyze` reject `--seed`.

Quote expressions that contain `>`, `<`, `!`, `{`, `}`, `[`, or `]`:

```bash
dice odds '2d6>10'
dice roll '(2d6)!>=10'
dice odds 'd{1:1,6:2}'
dice odds '1d6[3,5]'
```

## Notation

Whitespace is ignored. `d6` is one d6. `3d6` sums three d6s. The parser rejects `d(6)`. `d{1:1,6:2}` is one weighted die with `{face:weight}` pairs. `3d{1:1,6:2}` sums three copies. Save writes faces in ascending order and combines duplicate faces.

In the shell, quote every expression you pass to `dice` (Usage lists characters that need quoting). Parentheses and `*` are common reasons to quote:

```bash
dice odds '(1d6+1d8)*2'
dice odds '2d6*3>=20'
dice roll 'd6+(d6>=4)'
```

| Feature | Examples |
| --- | --- |
| Standard dice | `d6`, `3d6` |
| Weighted dice | `d{1:1,6:2}`, `3d{1:1,6:2}`, `2d{1:1,6:2}kh1`, `d{1:1,6:2}>=6` |
| Add and subtract | `2d6+2`, `2d6-1`, `d6-d4`, `2d12-(d4+3)`, `1d6+1d8+2` |
| Multiply and divide | `2d6*3`, `d6*d4`, `(1d6+1d8)*2`, `(2d12+3)*d4`, `2d6*3>=20`, `d6/d4`, `d6/^4`, `d6/~d4`, `(2d12+3)/4` |
| Grouping and repeats | `3(1d6>=4)`, `3(1d6[4,6])`, `(1d6>=4)+1`, `1d6+(1d6>=4)` |
| Comparisons | `3d6>=10`, `1d20+5>=13`, `2d6-1>=10`, `1d6==6`, `1d6!=6` (`<=`, `>`, `<` too) |
| Inclusive ranges | `1d6[3,5]`, `2d6[8,10]`, `1d20+5[13,18]`, `1d6[3,3]` (same as `1d6==3`) |
| Keep ranks | `2d20kh1`, `2d20kl1`, `3d20k2`, `4d6k2,3`, `4d6k2-4`, `4d6kl2-4`, `(4d6k2)-4` — `khN`/`klN` keep the N highest/lowest; `k` picks high ranks (rank 1 is best, so `k2` is second-highest) |
| Exploding | `(2d6)!>=10`, `(2d6)!3>=10`, `1d6!==6` — reroll the same term and add while the latest total matches; a count after `!` caps rerolls |

### Evaluation

Parentheses group subexpressions. Keep (`k`, `kh`, `kl`) and explode (`!`) attach to a dice term—the die, count, weighted block, or parenthesized inner roll—not to a bare `+`/`-` chain.

Precedence, tightest first: parentheses and dice terms; `*`, `/`, `/^`, and `/~` (left-associative); `+` and `-` (left-associative); comparisons (`==`, `!=`, `<=`, `>=`, `>`, `<`) and inclusive ranges (`[lo,hi]`). So `d6+d4*d8` is `d6+(d4*d8)`, `d6/d4*d8` is `(d6/d4)*d8`, and `12/5*2` is `4` because each division rounds before the next step. `/` floors, `/^` ceils, and `/~` rounds to nearest with halves away from zero, including on negative quotients (`-5/2` is `-3`, `-5/^2` is `-2`).

A comparison or range applies to the full arithmetic expression on its left: `1d20+5>=13`, `1d20+5[13,18]`, and `2d6-1>=10` test the combined total. To use a check inside arithmetic, parenthesize it: `3(1d6>=4)` counts successes. Unparenthesized `1d6>=4+1` and `1d6[3,5]+1` are rejected. `d6+d6>=4` (saved as `(1d6+1d6)>=4`) checks whether both dice sum to at least 4; `d6+(d6>=4)` adds one die to a `0`/`1` success term. Keep-rank spans use `-` inside the keep suffix (`4d6k2-4` keeps ranks 2–4), so subtract after keep with parentheses: `(4d6k2)-4`.

Multiply scales totals (`2d6*3` totals are multiples of 3); each divide rounds its quotient. Explode after scaling binds to the whole multiply/divide chain, as in `2d6*3/2!>=20` (saved as `((2d6*3)/2)!>=20`).

`!=` is a not-equal check (`1d6!=6` is `0` or `1`). `!==` is unlimited explode on equals (`1d6!==6` matches exploding while the latest roll is 6).

Division rejects any divisor that can be zero (`d6/(d4-1)`, `d6/(d6>=4)`). Unlimited explode inside a divisor is truncated at the same odds-table limits as standalone explode; if that truncated table might hide a zero outcome, `roll`, `odds`, and `analyze` report `cannot validate divisor for division` instead of guessing.

A condition still prints every face rolled; the total is `0` or `1`.

```bash
dice roll '3d6>=10'
# dice 6 6 4
# total 1
```

Unlimited explode throws when the full inner support proves every outcome still matches the condition (`1d1!>=1`); a truncated odds table alone does not prove that. An explicit cap still works (`1d1!3>=1`). For `odds` and `analyze`, explode without a count builds only until the odds table would exceed 800 outcomes in `int` mode or 2000 in `float` mode (truncation, not a roll stop). When a truncated inner proxy lists only outcomes that still match the explode condition (no stop outcome in the table), odds building stops immediately and folds that exploding mass into the finished table; that result is incomplete and approximate. JSON and `odds_with_metadata()` / `odds_complete()` report `"complete": false` when truncation may omit mass, and mean/median/stddev/percents are approximate in that case. `dice roll` keeps rerolling until the condition fails or the 100000-explosion safety cap throws.

## Limits

A die has at most 1000 sides. A repeated roll count is at most 100. Keep uses at most 10 rolls and 10000 intermediate combinations while odds are built; contiguous `khN` / `klN` rank lists use a smaller DP state keyed by the kept dice, but arbitrary rank lists still enumerate full sorted pools and hit that cap sooner (for example `10d20k2`). Explode max is at most 20. Any odds table is limited to 2000 outcomes, including a weighted die with more than 2000 distinct faces. Expressions that exceed these limits throw `dice::Error`.

## Odds output

`int` mode prints exact decimal weights and percents. Weights may exceed 2^53; parse `weight` as a decimal integer.

```json
{
  "mode": "int",
  "expression": "2d6",
  "complete": true,
  "total": 36,
  "outcomes": [
    {"value": 2, "weight": 1, "percent": 2.778},
    {"value": 3, "weight": 2, "percent": 5.556},
    {"value": 4, "weight": 3, "percent": 8.333},
    {"value": 5, "weight": 4, "percent": 11.11},
    {"value": 6, "weight": 5, "percent": 13.89},
    {"value": 7, "weight": 6, "percent": 16.67},
    {"value": 8, "weight": 5, "percent": 13.89},
    {"value": 9, "weight": 4, "percent": 11.11},
    {"value": 10, "weight": 3, "percent": 8.333},
    {"value": 11, "weight": 2, "percent": 5.556},
    {"value": 12, "weight": 1, "percent": 2.778}
  ]
}
```

`float` mode:

```json
{
  "mode": "float",
  "expression": "1d6",
  "complete": true,
  "total": 100,
  "outcomes": [
    {"value": 1, "percent": 16.67},
    {"value": 2, "percent": 16.67},
    {"value": 3, "percent": 16.67},
    {"value": 4, "percent": 16.67},
    {"value": 5, "percent": 16.67},
    {"value": 6, "percent": 16.67}
  ]
}
```

## Analyze output

`dice analyze <expr>` takes one expression argument, then optional positive `sd` band arguments. Unlike `roll` and `odds`, it does not join split argv tokens into one expression: unquoted `dice analyze 2 d6 3` is rejected instead of analyzing `2d63`. Quote expressions that contain spaces (`dice analyze '2 d6' 3`). `roll` and `odds` still join unquoted tokens (`dice roll 2 d6` rolls `2d6`). The command prints mean, median, stddev, and the 1σ band. Extra `sd` arguments add those bands. The 1σ band is always first; later bands follow the extra arguments in the order given, and each `sd` is printed once. Values come from the finished odds table: mean is the expected total, median is the smallest total whose cumulative mass is at least 50%, and stddev is the population standard deviation. Band `low`/`high` are `mean ± sd * stddev`. Band `percent` is the chance the total lies in `[low, high]`. `mean`, `median`, `stddev`, `low`, and `high` use 4 significant figures when they are not integers. `percent` matches odds output. When `"complete"` is false, those statistics describe only the truncated table shown by `odds`, not necessarily the true distribution.

```json
{
  "mode": "int",
  "expression": "2d6",
  "complete": true,
  "mean": 7,
  "median": 7,
  "stddev": 2.415,
  "bands": [
    {"sd": 1, "low": 4.585, "high": 9.415, "percent": 66.67}
  ]
}
```

## Library

The same engine is a header-only C++20 library. `d(n)` is an n-sided die with faces `1..n`.

```cpp
#include <dice/bigint.hpp>

auto attack = 2 * dice::bigint::d(6) + 2;
auto doubled = dice::bigint::d(6).multiply(2);
auto product = dice::bigint::d(6).multiply(dice::bigint::d(4));
auto quotient = dice::bigint::d(6).divide(dice::bigint::d(4));
auto ceiling =
    dice::bigint::constant(-5).divide(dice::bigint::constant(2), dice::RoundMode::ceiling);
auto loaded = dice::bigint::weighted({{1, 1}, {6, 2}});
auto hit = dice::bigint::parse("2d20kh1");
auto table = hit.odds_with_metadata();
auto mid = hit.median();
auto spread = hit.stddev();
bool exact_odds = table.complete;
```

`#include <dice/long_double.hpp>` selects the float backend. `#include <dice/dice.hpp>` includes both.

## Consume

Consume means another C++ project uses this library. That project can add this repository as a subdirectory, or it can use an installed CMake package.

Add this repository as a subdirectory. Tests and the CLI stay off unless requested. `odds` must already be findable: installed, present as `../odds` next to this repo, or pointed to with `DICE_ODDS_ROOT`.

```cmake
add_subdirectory(path/to/dice)
target_link_libraries(my_app PRIVATE dice::dice)
```

Or use an installed package. Both `odds` 0.1.1 and `dice` must be installed, and CMake must be able to find both packages. Set `CMAKE_PREFIX_PATH` if they are not in a default prefix.

```cmake
find_package(dice 0.1.2 REQUIRED)
target_link_libraries(my_app PRIVATE dice::dice)
```

Include the umbrella header or a single backend. `dice/version.hpp` defines `DICE_VERSION` (`"0.1.2"`). Dice headers include `odds`.

```cpp
#include <dice/dice.hpp>
#include <dice/bigint.hpp>
```

