#include "dice/bigint.hpp"
#include "test_support.hpp"

int main() {
    test_backend<dice::bigint::Roll>("dice_bigint_test");
    test_strings(dice::bigint::parse, dice::bigint::save);
    test_semantic_round_trips<dice::bigint::Roll>(dice::bigint::parse, dice::bigint::save);
    test_bigint_analysis(dice::bigint::parse);
    test_analyze_single_odds_build(dice::bigint::parse);
    test_explode_completeness<dice::bigint::Roll>(dice::bigint::parse);
    return finish_tests("dice_bigint_test");
}
