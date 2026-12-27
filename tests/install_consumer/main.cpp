#include <dice/dice.hpp>
#include <dice/version.hpp>

#include <cstring>

int main() {
    if (DICE_VERSION_MAJOR != 0 || DICE_VERSION_MINOR != 1 || DICE_VERSION_PATCH != 1) {
        return 1;
    }
    if (std::strcmp(DICE_VERSION, "0.1.1") != 0) {
        return 1;
    }

    const auto outcome = dice::bigint::parse("1d6").roll();
    if (outcome.dice.size() != 1 || outcome.dice[0] < 1 || outcome.dice[0] > 6) {
        return 1;
    }
    return outcome.total == outcome.dice[0] ? 0 : 1;
}
