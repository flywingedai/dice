#pragma once

#include <vector>

namespace dice {

/// Result of evaluating a roll part by part.
///
/// `total` is the value after sums, conditions, and multiplication. `dice`
/// lists every n-sided face that contributed, in evaluation order. Constants
/// do not appear in `dice`. `children` keeps the same tree shape as the roll.
struct Outcome {
    int total = 0;
    std::vector<int> dice;
    std::vector<Outcome> children;
};

}  // namespace dice
