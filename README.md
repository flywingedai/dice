# dice

CLI for rolling dice, printing outcome odds, and analyzing a finished roll.

Requires GCC or Clang on Linux and C++20.

## Build and test

Building needs [`odds`](https://github.com/flywingedai/odds) 0.1.0. Install it, clone it next to this repo as `../odds`, or pass `-DDICE_ODDS_ROOT=/path/to/odds`. If `odds` is installed outside a default prefix, pass `-DCMAKE_PREFIX_PATH=/path/to/odds/prefix`.

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
./build/dice roll 2d6
```

`make test` runs the same configure, build, and CTest steps. Tests and the CLI build by default when this repository is the top-level project. Pass `-DDICE_BUILD_TESTS=OFF` or `-DDICE_BUILD_CLI=OFF` to skip them.

## Install

Install [`odds`](https://github.com/flywingedai/odds) 0.1.0 before installing dice. Installed dice headers include `odds`, and `find_package(dice)` looks for `odds`. If `odds` is installed outside a default prefix, pass `-DCMAKE_PREFIX_PATH=/path/to/odds/prefix`.

```bash
cmake -S . -B build -DCMAKE_INSTALL_PREFIX=/usr/local
cmake --build build
cmake --install build
```

`make install` installs into the default prefix.

## Usage

```bash
dice roll 2d6
dice odds 2d6
dice analyze 2d6
dice analyze 2d6 1 2 3
dice mode int
dice mode float
dice --help
dice --version
```

`dice roll` prints every contributing face, then the total. `dice odds` and `dice analyze` print JSON. `int` mode writes exact weights and percents with 4 significant figures. `float` mode writes percents with 4 significant figures. The default mode is `int`, stored in `$XDG_CONFIG_HOME/dice/mode` or `~/.config/dice/mode`. If neither location is set, `roll`, `odds`, and `analyze` use `int`.

Quote expressions that contain `>`, `<`, `!`, `{`, `}`, `[`, or `]`:

```bash
dice odds '2d6>10'
dice roll '(2d6)!>=10'
dice odds 'd{1:1,6:2}'
dice odds '1d6[3,5]'
```

## Notation

Whitespace is ignored. `d6` is one d6. `3d6` sums three d6s. The parser rejects `d(6)`. `d{1:1,6:2}` is one weighted die with those `{face:weight}` pairs. `3d{1:1,6:2}` sums three copies. Save writes faces in ascending order and combines duplicate faces.

| Expression | Meaning |
| --- | --- |
| `d{1:1,6:2}` | Weighted die; face 6 has twice the mass of face 1 |
| `3d{1:1,6:2}` | Sum three weighted dice |
| `2d6+2` | Sum independent rolls and constants |
| `2d6-1` | Subtract a constant |
| `d6-d4` | Subtract one independent roll from another |
| `2d12-(d4+3)` | Subtract a grouped total |
| `2d6*3` | Multiply the total by a constant |
| `(1d6+1d8)*2` | Multiply a grouped total |
| `d6*d4` | Multiply two independent rolls |
| `(2d12+3)*d4` | Multiply a grouped total by a die |
| `2d6*3>=20` | Check the multiplied total |
| `d6*d4>=20` | Check the product of two rolls |
| `d6/d4` | Divide one independent total by another; `/` rounds down |
| `d6/^4` | Divide and round up |
| `d6/~d4` | Divide and round to nearest, halves away from zero |
| `(2d12+3)/4` | Divide a grouped total; `12/5*2` is `4` |
| `d6/(d4-1)` | Rejects any divisor that can be zero |
| `d{1:1,6:2}>=6` | Check a weighted die |
| `2d{1:1,6:2}kh1` | Keep the highest of two weighted dice |
| `1d6+1d8+2` | Mixed pool |
| `3d6>=10` | Check the sum; result is `0` or `1` |
| `1d20+5>=13` | Check the additive total |
| `2d6-1>=10` | Check the subtracted total |
| `1d6==6` | Also `<=`, `>`, `<`, `!=` |
| `1d6[3,5]` | Check the total is in `[3, 5]` |
| `2d6[8,10]` | Check the sum is in `[8, 10]` |
| `1d20+5[13,18]` | Check the additive total |
| `3(1d6[4,6])` | Count range successes |
| `1d6[3,3]` | Same check as `1d6==3` |
| `3(1d6>=4)` | Count successes |
| `(1d6>=4)+1` | Add 1 to a success check |
| `1d6+(1d6>=4)` | Add a die to a success check |
| `2d20kh1` | Keep the highest of two d20s |
| `2d20kl1` | Keep the lowest |
| `3d20k2` | Keep the second-highest |
| `4d6k2,3` | Keep those ranks |
| `4d6k2-4` | Keep highest ranks 2, 3, and 4 |
| `4d6kh2-4` | Same as `4d6k2-4` |
| `4d6kl2-4` | Keep lowest ranks 2, 3, and 4 |
| `6d6k2-4,6` | Keep ranks 2, 3, 4, and 6 |
| `(4d6k2)-4` | Subtract 4 after keep |
| `(2d6)!>=10` | Reroll and add while the latest `2d6` is at least 10 |
| `1d6!==6` | Reroll and add while the latest `1d6` equals 6 |
| `(2d6)!3>=10` | Explode at most 3 times |

Expressions evaluate left to right. Parentheses group first. Keep and explode attach to a dice term. `*`, `/`, `/^`, and `/~` bind tighter than `+` and `-`. Comparisons and range conditions bind last, so `1d20+5>=13` and `1d20+5[13,18]` check the sum and `2d6-1>=10` checks the subtracted total. Parenthesize a comparison or range when it is part of a larger sum, as in `3(1d6>=4)`, `(1d6>=4)+1`, `1d6+(1d6>=4)`, and `3(1d6[4,6])`. Unparenthesized `1d6>=4+1` and `1d6[3,5]+1` are rejected, and `1d6+1d6>=4` checks the sum of both dice. Keep-rank spans use `-` inside the keep suffix, so subtract after keep with parentheses, as in `(4d6k2)-4`. Division rejects any divisor that can be zero; if a divisor cannot be validated within the same odds and explode limits, `roll`, `odds`, and `analyze` report `cannot validate divisor for division` instead of guessing.

A condition still prints the faces that were rolled. The total is `0` or `1`.

```bash
dice roll '3d6>=10'
# dice 6 6 4
# total 1
```

Explode without a count stops when the odds table reaches the software size cap: 800 entries in `int` mode, 2000 in `float` mode. Unlimited explode is rejected when every inner outcome matches the condition. An explicit max still works, such as `1d1!3>=1`.

## Limits

A die has at most 1000 sides. A repeated roll count is at most 100. Keep uses at most 10 rolls and 10000 intermediate combinations. Explode max is at most 20. Any odds table is limited to 2000 outcomes, including a weighted die with more than 2000 distinct faces. Expressions that exceed these limits throw `dice::Error`.

## Odds output

`int` mode prints exact decimal weights and percents. Weights may exceed 2^53; parse `weight` as a decimal integer.

```json
{
  "mode": "int",
  "expression": "2d6",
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

`dice analyze <expr>` prints mean, median, stddev, and the 1σ band. Extra positive `sd` arguments add those bands. The 1σ band is always first; later bands follow the extra arguments in the order given, and each `sd` is printed once. Values come from the finished odds table: mean is the expected total, median is the smallest total whose cumulative mass is at least 50%, and stddev is the population standard deviation. Band `low`/`high` are `mean ± sd * stddev`. Band `percent` is the chance the total lies in `[low, high]`. `mean`, `median`, `stddev`, `low`, and `high` use 4 significant figures when they are not integers. `percent` matches odds output.

```json
{
  "mode": "int",
  "expression": "2d6",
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
auto mid = hit.median();
auto spread = hit.stddev();
```

`#include <dice/long_double.hpp>` selects the float backend. `#include <dice/dice.hpp>` includes both.

## Consume

Consume means another C++ project uses this library. That project can add this repository as a subdirectory, or it can use an installed CMake package.

Add this repository as a subdirectory. Tests and the CLI stay off unless requested. `odds` must already be findable: installed, present as `../odds` next to this repo, or pointed to with `DICE_ODDS_ROOT`.

```cmake
add_subdirectory(path/to/dice)
target_link_libraries(my_app PRIVATE dice::dice)
```

Or use an installed package. Both `odds` 0.1.0 and `dice` must be installed, and CMake must be able to find both packages. Set `CMAKE_PREFIX_PATH` if they are not in a default prefix.

```cmake
find_package(dice 0.1.0 REQUIRED)
target_link_libraries(my_app PRIVATE dice::dice)
```

Include the umbrella header or a single backend. `dice/version.hpp` defines `DICE_VERSION` (`"0.1.0"`). Dice headers include `odds`.

```cpp
#include <dice/dice.hpp>
#include <dice/bigint.hpp>
```

