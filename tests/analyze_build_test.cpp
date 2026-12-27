#include "cli_analyze.hpp"
#include "dice/bigint.hpp"
#include "dice/long_double.hpp"
#include "test_support.hpp"

#include <string>
#include <utility>
#include <vector>

namespace {

template <class Roll>
struct CountingRoll {
    Roll roll;
    int& odds_builds;

    std::string str() const { return roll.str(); }

    auto odds_with_metadata() const {
        ++odds_builds;
        return roll.odds_with_metadata();
    }
};

template <class Roll>
void expect_single_analyze_build(Roll roll, dice_cli::Mode mode, std::vector<long double> sds,
                                 const char* message) {
    int odds_builds = 0;
    const CountingRoll wrapped{std::move(roll), odds_builds};
    const std::string json = dice_cli::render_analyze_json(wrapped, mode, sds);
    expect(odds_builds == 1, message);
    expect(json.find("\"bands\"") != std::string::npos, "analyze JSON includes bands");
}

void test_analyze_odds_build_count() {
    expect_single_analyze_build(dice::bigint::parse("4d6kh3"), dice_cli::Mode::integer, {1.0L},
                                "int analyze default 1sd band uses one odds build");
    expect_single_analyze_build(dice::bigint::parse("4d6kh3"), dice_cli::Mode::integer,
                                {1.0L, 2.0L, 3.0L, 4.0L, 5.0L, 6.0L},
                                "int analyze six sd bands still use one odds build");

    expect_single_analyze_build(dice::long_double::parse("4d6kh3"), dice_cli::Mode::floating,
                                {1.0L}, "float analyze default 1sd band uses one odds build");
    expect_single_analyze_build(dice::long_double::parse("4d6kh3"), dice_cli::Mode::floating,
                                {1.0L, 2.0L, 3.0L, 4.0L, 5.0L, 6.0L},
                                "float analyze six sd bands still use one odds build");
}

}  // namespace

int main() {
    test_analyze_odds_build_count();
    return finish_tests("dice_analyze_build_test");
}