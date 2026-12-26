#include "dice/long_double.hpp"
#include "test_support.hpp"

int main() {
    test_backend<dice::long_double::Roll>("dice_long_double_test");
    test_strings(dice::long_double::parse, dice::long_double::save);
    return finish_tests("dice_long_double_test");
}
