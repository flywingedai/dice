#include "dice/long_double.hpp"
#include "test_support.hpp"

int main() {
    test_backend<dice::long_double::Roll>("dice_long_double_test");
    test_strings(dice::long_double::parse, dice::long_double::save);
    test_semantic_round_trips<dice::long_double::Roll>(dice::long_double::parse,
                                                       dice::long_double::save);
    test_probability_fraction_precision(dice::long_double::parse);
    test_explode_completeness<dice::long_double::Roll>(dice::long_double::parse);
    test_keep_odds_optimization<dice::long_double::Roll>();
    return finish_tests("dice_long_double_test");
}
