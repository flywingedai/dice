#pragma once

#include "dice/bigint.hpp"
#include "dice/detail/hooks.hpp"
#include "dice/detail/roll.hpp"
#include "dice/detail/roll_ast.hpp"
#include "dice/error.hpp"
#include "dice/long_double.hpp"
#include "dice/round_mode.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <map>
#include <random>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

inline int g_failures = 0;

inline void expect(bool cond, const char* message) {
    if (!cond) {
        std::cerr << "FAIL: " << message << '\n';
        ++g_failures;
    }
}

inline bool near(long double left, long double right, long double eps = 1e-12L) {
    return std::fabs(left - right) <= eps;
}

inline int finish_tests(const char* suite) {
    if (g_failures != 0) {
        std::cerr << g_failures << " checks failed in " << suite << '\n';
        return 1;
    }
    std::cout << suite << " passed\n";
    return 0;
}

template <class Roll>
void test_backend(const char* suite_name) {
    using odds_type = typename Roll::odds_type;

    auto mass_of = [](const odds_type& dist, int value) {
        const auto* entry = dist.find(value);
        return entry == nullptr ? typename odds_type::Entry{}.weight : entry->weight;
    };

    {
        const Roll die = Roll::die(6);
        const auto dist = die.odds();
        expect(dist.size() == 6, "d6 has 6 faces");
        bool unit = true;
        for (int face = 1; face <= 6; ++face) {
            const auto* entry = dist.find(face);
            unit = unit && entry != nullptr && entry->weight == mass_of(dist, 1);
        }
        expect(unit, "d6 faces are equally likely");
        expect(near(die.mean(), 3.5L), "d6 mean is 3.5");
        expect(die.median() == 3, "d6 median is the first total at 50%");
        expect(near(die.stddev(), std::sqrt(35.0L / 12.0L)), "d6 population stddev");
        expect(near(die.at_least(3), 4.0L / 6.0L), "d6 at_least(3)");
        expect(near(die.at_most(2), 2.0L / 6.0L), "d6 at_most(2)");
        expect(near(die.range(3, 5), 3.0L / 6.0L), "d6 range(3,5)");
    }

    {
        const Roll die = Roll::weighted({{1, 1}, {6, 2}});
        const auto dist = die.odds();
        expect(dist.size() == 2, "weighted die has 2 faces");
        expect(mass_of(dist, 6) == mass_of(dist, 1) + mass_of(dist, 1),
               "weighted die uses integer mass");
        expect(near(die.mean(), 13.0L / 3.0L), "weighted die mean");
        expect(die.median() == 6, "weighted die median follows cumulative mass");
        expect(near(die.at_least(6), 2.0L / 3.0L), "weighted die at_least(6)");
        expect(near((3 * die).mean(), 13.0L), "3 weighted dice mean");
        expect(near(die.multiply(2).mean(), 26.0L / 3.0L), "weighted die multiply mean");
        expect(near((die >= 6).mean(), 2.0L / 3.0L), "weighted die condition mean");
        expect(near(die.keep_high(2, 1).mean() > die.mean(), true), "weighted keep high raises mean");

        const Roll combined = Roll::weighted({{6, 1}, {1, 1}, {6, 1}});
        expect(combined.str() == "1d{1:1,6:2}", "duplicate faces combine");
        expect(near(combined.mean(), die.mean()), "combined duplicates match");

        const Roll signed_faces = Roll::weighted({{-2, 1}, {3, 2}});
        expect(near(signed_faces.mean(), 4.0L / 3.0L), "weighted die allows negative faces");

        std::mt19937_64 rng{8};
        const auto outcome = die.roll(rng);
        expect(outcome.dice.size() == 1, "weighted roll records the face");
        expect(outcome.dice[0] == 1 || outcome.dice[0] == 6, "weighted face is in the map");
        expect(outcome.total == outcome.dice[0], "weighted total is the face");

        const auto exploded = die.explode_eq(6, 1).odds();
        expect(exploded.find(6) == nullptr, "weighted explode replaces 6");
        expect(exploded.size() > 0, "weighted explode still finishes");
    }

    {
        const Roll two = Roll::die(6) + Roll::die(6);
        const Roll repeated = 2 * Roll::die(6);
        const auto a = two.odds();
        const auto b = repeated.odds();
        expect(a.size() == 11 && b.size() == 11, "2d6 support is 2..12");
        bool same = true;
        for (int total = 2; total <= 12; ++total) {
            same = same && mass_of(a, total) == mass_of(b, total);
        }
        expect(same, "2*d(6) matches d(6)+d(6)");
        expect(mass_of(a, 2) == mass_of(a, 12), "2d6 endpoints match");
        expect(near(two.mean(), 7.0L), "2d6 mean is 7");
        expect(two.median() == 7, "2d6 median is 7");
        expect(near(two.stddev(), std::sqrt(35.0L / 6.0L)), "2d6 population stddev");
        expect(near((2 * Roll::die(6)).mean(), 7.0L), "2*d(6) remains repetition");
    }

    {
        const Roll scaled = (2 * Roll::die(6)).multiply(3);
        const auto dist = scaled.odds();
        expect(dist.size() == 11, "2d6*3 support is 6..36");
        expect(dist.find(6) != nullptr && dist.find(36) != nullptr, "2d6*3 endpoints");
        expect(dist.find(2) == nullptr && dist.find(7) == nullptr, "2d6*3 skips unscaled totals");
        expect(near(scaled.mean(), 21.0L), "2d6*3 mean is 21");
        expect(near(scaled.at_least(21), (2 * Roll::die(6)).at_least(7)),
               "2d6*3 at_least uses scaled totals");
        expect(near(((Roll::die(6) + Roll::die(8)).multiply(2)).mean(), 16.0L),
               "(1d6+1d8)*2 mean");
        expect(near((scaled + 1).mean(), 22.0L), "2d6*3+1 mean");

        std::mt19937_64 rng{6};
        const auto outcome = scaled.roll(rng);
        expect(outcome.dice.size() == 2, "2d6*3 records original faces");
        expect(outcome.total == (outcome.dice[0] + outcome.dice[1]) * 3, "2d6*3 total is scaled");
        expect(outcome.children.size() == 1, "multiply keeps the inner roll");
        expect(outcome.children[0].total == outcome.dice[0] + outcome.dice[1],
               "multiply child total is unscaled");

        std::mt19937_64 sample_rng{6};
        const int sampled = scaled.sample(sample_rng);
        expect(sampled >= 6 && sampled <= 36 && sampled % 3 == 0, "2d6*3 sample is scaled");
        expect(near((scaled >= 21).mean(), scaled.at_least(21)), "condition sees scaled totals");
    }

    {
        const Roll product = Roll::die(6).multiply(Roll::die(4));
        const auto dist = product.odds();
        expect(dice::detail::weight_to_long_double(dist.total()) == 24.0L,
               "d6*d4 total weight is 24");
        expect(mass_of(dist, 6) == mass_of(dist, 1) + mass_of(dist, 1) + mass_of(dist, 1),
               "d6*d4 weight at 6 is 3");
        expect(mass_of(dist, 24) == mass_of(dist, 1), "d6*d4 weight at 24 is 1");

        const Roll grouped = (2 * Roll::die(12) + 3).multiply(Roll::die(4));
        expect(grouped.odds().size() > 0, "(2d12+3)*d4 odds are finite");
        const Roll precedence = Roll::die(6) + Roll::die(4).multiply(Roll::die(8));
        expect(near(precedence.mean(),
                       Roll::die(6).mean() + Roll::die(4).multiply(Roll::die(8)).mean()),
               "d6+d4*d8 respects multiply precedence");

        std::mt19937_64 rng{99};
        const auto outcome = product.roll(rng);
        expect(outcome.dice.size() == 2, "d6*d4 records two faces");
        expect(outcome.total == outcome.dice[0] * outcome.dice[1], "d6*d4 total is the product");
        expect(outcome.children.size() == 2, "expression multiply keeps both operands");
        expect(outcome.children[0].total * outcome.children[1].total == outcome.total,
               "expression multiply child totals match");

        const Roll scaled = (2 * Roll::die(6)).multiply(3);
        expect(scaled.odds().size() == 11, "2d6*3 still scales by constant");
        expect((2 * Roll::die(6)).multiply(Roll::die(6)).odds().size() > 11,
               "2d6*1d6 multiplies independent rolls");
    }

    {
        const Roll diff = Roll::die(6).subtract(Roll::die(4));
        const auto dist = diff.odds();
        expect(dice::detail::weight_to_long_double(dist.total()) == 24.0L,
               "d6-d4 total weight is 24");
        expect(dist.find(-3) != nullptr && dist.find(5) != nullptr, "d6-d4 endpoints are -3 and 5");
        expect(dice::detail::weight_to_long_double(mass_of(dist, -3)) == 1.0L,
               "d6-d4 weight at -3 is 1");
        expect(dice::detail::weight_to_long_double(mass_of(dist, 5)) == 1.0L,
               "d6-d4 weight at 5 is 1");
        expect(dice::detail::weight_to_long_double(mass_of(dist, 0)) == 4.0L,
               "d6-d4 weight at 0 is 4");
        expect(near(diff.mean(), 1.0L), "d6-d4 mean is 1");

        const Roll grouped = (2 * Roll::die(12) + 3).subtract(Roll::die(4) + 3);
        expect(grouped.odds().size() > 0, "(2d12+3)-(d4+3) odds are finite");
        const Roll precedence = Roll::die(6).subtract(Roll::die(4).multiply(Roll::die(8)));
        expect(near(precedence.mean(),
                       Roll::die(6).mean() - Roll::die(4).multiply(Roll::die(8)).mean()),
               "d6-d4*d8 respects multiply precedence");
        expect(near(Roll::die(6).subtract(Roll::constant(2).multiply(3)).mean(),
                       Roll::die(6).mean() - 6.0L),
               "d6-2*3 binds multiply before subtraction");

        std::mt19937_64 rng{101};
        const auto outcome = diff.roll(rng);
        expect(outcome.dice.size() == 2, "d6-d4 records two faces");
        expect(outcome.total == outcome.dice[0] - outcome.dice[1], "d6-d4 total is the difference");
        expect(outcome.children.size() == 2, "expression subtract keeps both operands");
        expect(outcome.children[0].total - outcome.children[1].total == outcome.total,
               "expression subtract child totals match");
    }

    {
        const Roll quotient = Roll::die(6).divide(Roll::die(4));
        const auto dist = quotient.odds();
        expect(dice::detail::weight_to_long_double(dist.total()) == 24.0L,
               "d6/d4 total weight is 24");
        expect(dice::detail::weight_to_long_double(mass_of(dist, 0)) == 6.0L,
               "d6/d4 weight at 0 is 6");

        expect(Roll::constant(-5).divide(Roll::constant(2)).odds().find(-3) != nullptr,
               "-5/2 floors to -3");
        expect(Roll::constant(-5)
                       .divide(Roll::constant(2), dice::RoundMode::ceiling)
                       .odds()
                       .find(-2) != nullptr,
               "-5/^2 ceilings to -2");
        expect(Roll::constant(-5)
                       .divide(Roll::constant(2), dice::RoundMode::nearest)
                       .odds()
                       .find(-3) != nullptr,
               "-5/~2 rounds to -3");
        expect(Roll::constant(5)
                       .divide(Roll::constant(2), dice::RoundMode::nearest)
                       .odds()
                       .find(3) != nullptr,
               "5/~2 rounds to 3");

        const Roll grouped = (2 * Roll::die(12) + 3).divide(Roll::die(4) + 1);
        expect(grouped.odds().size() > 0, "(2d12+3)/(d4+1) odds are finite");
        const Roll precedence = Roll::die(6).divide(Roll::die(4)).multiply(Roll::die(8));
        expect(near(precedence.mean(),
                       Roll::die(6).divide(Roll::die(4)).mean() * Roll::die(8).mean()),
               "d6/d4*d8 is left-associative with multiply");
        expect(Roll::constant(10).divide(Roll::constant(-3)).odds().find(-4) != nullptr,
               "10/-3 floors to -4");
        expect(Roll::constant(-10).divide(Roll::constant(-3)).odds().find(3) != nullptr,
               "-10/-3 floors to 3");
        expect(near(Roll::constant(12).divide(Roll::constant(5)).multiply(Roll::constant(2)).mean(),
                       4.0L),
               "12/5*2 divides before multiplying");
        expect(near(Roll::die(6)
                           .subtract(Roll::constant(2).multiply(3).divide(Roll::constant(2)))
                       .mean(),
                       Roll::die(6).mean() - 3.0L),
               "d6-2*3/2 binds multiply before division");

        std::mt19937_64 rng{111};
        const auto outcome = quotient.roll(rng);
        expect(outcome.dice.size() == 2, "d6/d4 records two faces");
        expect(outcome.total == dice::detail::divide_total(outcome.children[0].total,
                                                           outcome.children[1].total,
                                                           dice::RoundMode::floor),
               "d6/d4 total is the quotient");
        expect(outcome.children.size() == 2, "expression divide keeps both operands");
    }

    {
        const Roll mixed = Roll::die(6) + Roll::die(8) + 2;
        expect(near(mixed.mean(), 3.5L + 4.5L + 2.0L), "mixed pool mean");
        const auto dist = mixed.odds();
        expect(dist.find(4) != nullptr && dist.find(16) != nullptr, "1d6+1d8+2 support");
        expect(dist.find(3) == nullptr && dist.find(17) == nullptr, "1d6+1d8+2 bounds");
    }

    {
        const Roll hit = Roll::die(6) >= 3;
        const auto dist = hit.odds();
        expect(dist.size() == 2, "condition support is 0/1");
        expect(near(hit.mean(), 4.0L / 6.0L), "d6>=3 mean");
        expect(hit.median() == 1, "d6>=3 median is 1");
        expect(Roll::die(2).median() == 1, "d2 median is 1 when P(1) is 50%");
        expect(Roll::constant(4).median() == 4, "constant median is the value");
        expect(near(Roll::constant(4).stddev(), 0.0L), "constant stddev is 0");
        expect(near(hit.at_least(1), 4.0L / 6.0L), "conditioned at_least(1)");
        expect((hit + 0).odds().find(2) == nullptr, "condition stays 0/1");
    }

    {
        const Roll count = (Roll::die(6) >= 4) + (Roll::die(8) >= 4) + (Roll::die(10) >= 4);
        expect(near(count.mean(), 3.0L / 6.0L + 5.0L / 8.0L + 7.0L / 10.0L),
               "success count mean");
        const auto dist = count.odds();
        expect(dist.find(0) != nullptr && dist.find(3) != nullptr, "success count support");
        expect(dist.find(4) == nullptr, "success count max is 3");
    }

    {
        std::mt19937_64 rng{1};
        const Roll pool = 2 * Roll::die(6) + 2;
        const auto outcome = pool.roll(rng);
        expect(outcome.dice.size() == 2, "2d6+2 records two faces");
        expect(outcome.dice[0] >= 1 && outcome.dice[0] <= 6, "first face in range");
        expect(outcome.dice[1] >= 1 && outcome.dice[1] <= 6, "second face in range");
        expect(outcome.total == outcome.dice[0] + outcome.dice[1] + 2, "2d6+2 total");

        std::mt19937_64 sample_rng{1};
        const int first = pool.sample(sample_rng);
        std::mt19937_64 sample_rng_again{1};
        const int second = pool.sample(sample_rng_again);
        expect(first == second, "seeded sample is reproducible");
        expect(first >= 4 && first <= 14, "2d6+2 sample in range");
    }

    {
        std::mt19937_64 rng{2};
        const Roll hit = Roll::die(6) >= 3;
        const auto outcome = hit.roll(rng);
        expect(outcome.dice.size() == 1, "conditioned roll keeps the face");
        expect(outcome.total == 0 || outcome.total == 1, "conditioned total is 0/1");
        expect(outcome.total == (outcome.dice[0] >= 3 ? 1 : 0), "conditioned total matches face");
    }

    {
        const Roll adv = Roll::die(2).keep_high(2, 1);
        const Roll dis = Roll::die(2).keep_low(2, 1);
        expect(near(adv.mean(), 1.75L), "d2 keep high mean");
        expect(near(dis.mean(), 1.25L), "d2 keep low mean");
        expect(near(adv.at_least(2), 0.75L), "d2 keep high P(2)");
        expect(near(dis.at_most(1), 0.75L), "d2 keep low P(1)");
        expect(near(Roll::die(20).keep_high(2, 1).mean(), 13.825L), "2d20kh1 mean");
        expect(near((Roll::die(20) + 5).keep_high(2, 1).mean(), 18.825L),
               "keep applies to the whole roll");
        expect(near(Roll::die(6).keep(4, {2, 3}).mean() > 0.0, true), "keep ranks 2 and 3");

        std::mt19937_64 rng{3};
        const auto outcome = Roll::die(20).keep_high(2, 1).roll(rng);
        expect(outcome.dice.size() == 2, "keep records both faces");
        expect(outcome.children.size() == 2, "keep keeps both child rolls");
        expect(outcome.total == std::max(outcome.children[0].total, outcome.children[1].total),
               "keep high keeps the higher total");
    }

    {
        const Roll once = Roll::die(6).explode_eq(6, 1);
        expect(near(once.mean(), 3.5L + 3.5L / 6.0L), "d6 explode once on 6");
        const auto dist = once.odds();
        expect(dist.find(6) == nullptr, "exploded 6 is replaced by 6 plus another roll");
        expect(dist.find(7) != nullptr && dist.find(12) != nullptr, "one explosion support");

        const auto software = Roll::die(6).explode_ge(6).odds();
        expect(software.size() > 0, "unlimited explode still finishes");
        const auto explicit_few = Roll::die(6).explode_ge(6, 3).odds();
        expect(explicit_few.size() > 0, "explicit explode max 3 still works");

        std::mt19937_64 rng{4};
        const auto outcome = (2 * Roll::die(6)).explode_ge(10, 3).roll(rng);
        expect(!outcome.dice.empty(), "explode records faces");
        int sum = 0;
        for (int face : outcome.dice) {
            sum += face;
        }
        expect(outcome.total == sum, "explode total sums every rolled face");
    }

    {
        auto throws_error = [](auto&& fn) {
            try {
                fn();
                return false;
            } catch (const dice::Error&) {
                return true;
            }
        };
        const Roll always = Roll::die(1).explode_ge(1);
        expect(throws_error([&] { (void)always.odds(); }), "always-true explode odds throws");
        expect(throws_error([&] { (void)always.sample(); }), "always-true explode sample throws");
        expect(throws_error([&] { (void)always.mean(); }), "always-true explode mean throws");
        expect(throws_error([&] { (void)always.median(); }), "always-true explode median throws");
        expect(throws_error([&] { (void)always.stddev(); }), "always-true explode stddev throws");
        expect(throws_error([&] { (void)always.at_least(1); }),
               "always-true explode at_least throws");
        expect(throws_error([&] { (void)always.at_most(1); }),
               "always-true explode at_most throws");
        expect(throws_error([&] { (void)always.range(1, 1); }),
               "always-true explode range throws");
        std::mt19937_64 rng{5};
        expect(throws_error([&] { (void)always.roll(rng); }), "always-true explode roll throws");
        expect(throws_error([&] { (void)Roll::die(6).explode_ge(1).odds(); }),
               "d6 explode on >=1 throws");

        const Roll finite = Roll::die(1).explode_ge(1, 3);
        expect(near(finite.mean(), 4.0L), "finite always-true explode still works");
        expect(finite.odds().find(4) != nullptr, "1d1!3>=1 totals 4");
        expect(finite.roll(rng).total == 4, "1d1!3>=1 roll totals 4");

        expect(Roll::die(6).explode_ge(6).odds().size() > 0, "stoppable explode still finishes");

        expect(near((2 * Roll::die(6)).mean(), 7.0L), "tabletop 2d6 still works");
        expect(Roll::die(6).keep_high(4, 3).odds().size() > 0, "tabletop 4d6kh3 still works");
        expect(near(Roll::die(20).keep_high(2, 1).mean(), 13.825L), "tabletop 2d20kh1 still works");
        expect(Roll::die(6).explode_ge(6).odds().size() > 0, "tabletop 1d6!>=6 still works");

        expect(throws_error([&] { (void)Roll::die(1001); }), "d(1001) throws");
        expect(throws_error([&] { (void)Roll::die(100000); }), "d(100000) throws");
        expect(throws_error([&] { (void)Roll::die(2147483647); }), "d(INT_MAX) throws");
        expect(throws_error([&] { (void)(101 * Roll::die(6)); }), "101d6 throws");
        expect(throws_error([&] { (void)Roll::die(6).keep_high(11, 1); }), "keep 11 times throws");
        expect(Roll::die(20).keep_high(10, 1).odds().size() > 0,
               "10d20kh1 contiguous keep odds");
        expect(throws_error([&] { (void)Roll::die(6).explode_ge(6, 21); }), "explode max 21 throws");
        expect(throws_error([&] { (void)Roll::die(6).explode_ge(6, 500); }),
               "explode max 500 throws");
        expect(throws_error([&] { (void)(100 * Roll::die(100)).odds(); }),
               "100d100 exceeds odds table size");
        expect(Roll::die(1000).odds().size() == 1000, "d1000 still works");
        expect((100 * Roll::die(6)).odds().size() == 501, "100d6 still works");

        expect(throws_error([&] { (void)Roll::weighted({}); }), "empty weighted die throws");
        expect(throws_error([&] { (void)Roll::weighted({{1, 0}}); }), "zero weight throws");
        expect(throws_error([&] { (void)Roll::weighted({{1, -1}}); }), "negative weight throws");
        expect(throws_error([&] {
                   (void)Roll::weighted({{1, std::numeric_limits<int>::max()}, {1, 1}});
               }),
               "combined weight overflow throws");

        std::vector<std::pair<int, int>> wide;
        wide.reserve(2001);
        for (int face = 0; face < 2001; ++face) {
            wide.push_back({face, 1});
        }
        expect(throws_error([&] { (void)Roll::weighted(wide).odds(); }),
               "weighted die above odds-table cap throws");
        wide.pop_back();
        expect(Roll::weighted(wide).odds().size() == 2000, "weighted die at odds-table cap works");

        expect(throws_error([&] { (void)Roll::die(6).divide(Roll::constant(0)).odds(); }),
               "divide by zero constant odds throws");
        expect(throws_error([&] { (void)Roll::die(6).divide(Roll::die(4) - Roll::constant(1)).odds(); }),
               "divide by possible zero odds throws");
        expect(throws_error([&] { (void)Roll::die(6).divide(Roll::die(6) >= 4).odds(); }),
               "condition divisor with zero outcome throws");
        expect(throws_error([&] {
            (void)Roll::die(6).divide(Roll::die(6).divide(Roll::die(4))).odds();
        }),
               "nested division divisor with zero quotient throws");
        expect(throws_error([&] {
            (void)Roll::die(6).divide(Roll::die(6) + Roll::constant(-6)).odds();
        }),
               "summed divisor with zero outcome throws");
        expect(!throws_error([&] { (void)Roll::die(6).divide(Roll::die(6)).odds(); }),
               "positive die divisor remains usable");
        expect(!throws_error([&] {
            (void)Roll::die(6).divide(Roll::die(6).explode_eq(6)).odds();
        }),
               "unlimited positive die explode divisor remains usable");
        expect(throws_error([&] {
            std::mt19937_64 zero_rng{12};
            (void)Roll::die(6).divide(Roll::die(4) - Roll::constant(1)).roll(zero_rng);
        }),
               "divide by possible zero roll validates divisor first");
        expect(throws_error([&] {
            std::mt19937_64 cond_rng{14};
            (void)Roll::die(6).divide(Roll::die(6) >= 4).roll(cond_rng);
        }),
               "condition divisor roll validates before rng");
        expect(throws_error([&] {
            (void)Roll::constant(std::numeric_limits<int>::min())
                .divide(Roll::constant(-1))
                .odds();
        }),
               "INT_MIN / -1 reports unrepresentable quotient");
        expect(throws_error([&] {
            (void)Roll::weighted({{1, 1}, {2147483647, 1}}).explode_eq(2147483647).odds();
        }),
               "weighted explode sum overflow throws in odds");
    }

    {
        bool threw = false;
        try {
            (void)Roll::die(0);
        } catch (const dice::Error&) {
            threw = true;
        }
        expect(threw, "d(0) throws");

        threw = false;
        try {
            (void)(0 * Roll::die(6));
        } catch (const dice::Error&) {
            threw = true;
        }
        expect(threw, "0*d(6) throws");

        threw = false;
        try {
            (void)Roll::die(6).range(5, 3);
        } catch (const dice::Error&) {
            threw = true;
        }
        expect(threw, "reversed range throws");

        threw = false;
        try {
            (void)Roll::constant(2000000000).multiply(2).odds();
        } catch (const dice::Error&) {
            threw = true;
        }
        expect(threw, "scaled total overflow throws");

        threw = false;
        try {
            std::mt19937_64 overflow_rng{7};
            (void)Roll::constant(std::numeric_limits<int>::min()).multiply(-1).roll(overflow_rng);
        } catch (const dice::Error&) {
            threw = true;
        }
        expect(threw, "INT_MIN * -1 roll throws");

        threw = false;
        try {
            std::mt19937_64 overflow_rng{8};
            (void)(Roll::constant(0) - Roll::constant(std::numeric_limits<int>::min()))
                .roll(overflow_rng);
        } catch (const dice::Error&) {
            threw = true;
        }
        expect(threw, "0 - INT_MIN roll throws");
    }

    (void)suite_name;
}

template <class Roll>
void test_keep_odds_optimization() {
    using odds_type = typename Roll::odds_type;
    using Weight = std::decay_t<decltype(typename odds_type::Entry{}.weight)>;

    auto throws_error = [](auto&& fn) {
        try {
            fn();
            return false;
        } catch (const dice::Error&) {
            return true;
        }
    };

    auto odds_mass_map = [](const odds_type& dist) {
        std::map<int, Weight> masses;
        for (const auto& entry : dist.entries()) {
            masses[entry.data] =
                dice::detail::weight_add(masses[entry.data], entry.weight);
        }
        return masses;
    };

    auto brute_keep_mass_map = [&](const odds_type& child, int times,
                                   const std::vector<int>& ranks, bool high) {
        std::vector<std::pair<int, Weight>> faces;
        faces.reserve(child.size());
        for (const auto& entry : child.entries()) {
            faces.push_back({entry.data, entry.weight});
        }
        std::map<std::vector<int>, Weight> current;
        current[{}] = dice::detail::unit_weight<Weight>();
        for (int i = 0; i < times; ++i) {
            std::map<std::vector<int>, Weight> next;
            for (const auto& [tuple, tuple_weight] : current) {
                for (const auto& [face, face_weight] : faces) {
                    std::vector<int> grown = tuple;
                    grown.push_back(face);
                    std::sort(grown.begin(), grown.end());
                    next[grown] = dice::detail::weight_add(
                        next[grown], dice::detail::weight_mul(tuple_weight, face_weight));
                }
            }
            current = std::move(next);
        }
        std::map<int, Weight> masses;
        for (const auto& [tuple, tuple_weight] : current) {
            const int total = dice::detail::kept_total(tuple, ranks, high);
            masses[total] =
                dice::detail::weight_add(masses[total], tuple_weight);
        }
        return masses;
    };

    auto masses_match = [&](const std::map<int, Weight>& left,
                            const std::map<int, Weight>& right, const char* label) {
        if (left.size() != right.size()) {
            expect(false, label);
            return;
        }
        for (const auto& [total, mass] : left) {
            const auto it = right.find(total);
            if constexpr (std::is_same_v<Weight, odds::BigInt>) {
                if (it == right.end() || it->second != mass) {
                    expect(false, label);
                    return;
                }
            } else {
                if (it == right.end() ||
                    !near(dice::detail::weight_to_long_double(it->second),
                          dice::detail::weight_to_long_double(mass), 1e-12L)) {
                    expect(false, label);
                    return;
                }
            }
        }
        expect(true, label);
    };

    auto expect_matches_brute = [&](const Roll& roll, const odds_type& child, int times,
                                    std::vector<int> ranks, bool high, const char* label) {
        masses_match(odds_mass_map(roll.odds()), brute_keep_mass_map(child, times, ranks, high),
                     label);
    };

    const auto d6 = Roll::die(6);
    expect_matches_brute(d6.keep_high(3, 1), d6.odds(), 3, {1}, true, "3d6kh1 matches brute");
    expect_matches_brute(d6.keep_high(4, 3), d6.odds(), 4, {1, 2, 3}, true, "4d6kh3 matches brute");
    expect_matches_brute(d6.keep_low(4, 2), d6.odds(), 4, {1, 2}, false, "4d6kl2 matches brute");
    expect_matches_brute(d6.keep_high(10, 1), d6.odds(), 10, {1}, true, "10d6kh1 matches brute");

    const Roll weighted = Roll::weighted({{1, 1}, {3, 1}, {6, 2}});
    expect_matches_brute(weighted.keep_high(3, 2), weighted.odds(), 3, {1, 2}, true,
                         "weighted 3-roll kh2 matches brute");

    const Roll tied = Roll::weighted({{5, 1}, {5, 2}, {6, 1}});
    expect_matches_brute(tied.keep_high(3, 1), tied.odds(), 3, {1}, true,
                         "tied weighted kh1 matches brute");

    const Roll shifted = Roll::die(4) + Roll::constant(-2);
    expect_matches_brute(shifted.keep_high(3, 1), shifted.odds(), 3, {1}, true,
                         "shifted 3d4-2 kh1 matches brute");
    expect_matches_brute(shifted.keep_low(3, 2), shifted.odds(), 3, {1, 2}, false,
                         "shifted 3d4-2 kl2 matches brute");

    const Roll arbitrary = d6.keep(4, {2, 3}, true);
    expect_matches_brute(arbitrary, d6.odds(), 4, {2, 3}, true, "4d6k2,3 matches brute");

    expect(Roll::die(20).keep_high(10, 1).odds().size() > 0, "10d20kh1 odds table builds");
    expect(Roll::die(20).keep_low(10, 1).odds().size() > 0, "10d20kl1 odds table builds");

    expect(throws_error([&] { (void)Roll::die(20).keep(10, {2}, true).odds(); }),
           "10d20k2 still hits keep combination limit");
}

template <class Parse, class Save>
void test_strings(Parse parse, Save save) {
    auto round_trip = [&](const char* input, const char* canonical) {
        const auto roll = parse(input);
        expect(save(roll) == canonical, canonical);
        expect(save(parse(save(roll))) == canonical, "save/load is stable");
    };

    round_trip("d6", "1d6");
    round_trip("1d6", "1d6");
    round_trip("3d6", "3d6");
    round_trip(" 3d6 + 2 ", "3d6+2");
    round_trip("1d6+1d8+2", "1d6+1d8+2");
    round_trip("2d20kh1", "2d20kh1");
    round_trip("2d20kl1", "2d20kl1");
    round_trip("4d6k2,3", "4d6k2,3");
    round_trip("4d6k2-4", "4d6k2,3,4");
    round_trip("4d6kh2-4", "4d6k2,3,4");
    round_trip("4d6kl2-4", "4d6kl2,3,4");
    round_trip("4d6k2-2", "4d6k2");
    round_trip("6d6k2-4,6", "6d6k2,3,4,6");
    round_trip(" 4d6 k 2 - 4 ", "4d6k2,3,4");
    round_trip("(4d6k2)-4", "(4d6k2)-4");
    round_trip("d6-d4", "1d6-1d4");
    round_trip("d6-(d4-d2)", "1d6-(1d4-1d2)");
    round_trip("(4d6k2)-d4", "(4d6k2)-1d4");
    round_trip("2d12-(d4+3)", "2d12-(1d4+3)");
    round_trip("(4d6kh3)-1", "(4d6kh3)-1");
    round_trip("1d6+(4d6k2)-4", "(1d6+4d6k2)-4");
    round_trip("1d6+((4d6k2)-4)", "1d6+((4d6k2)-4)");
    round_trip("(d6>=4)-d2", "(1d6>=4)-1d2");
    round_trip("d6+(d4-d2)", "1d6+(1d4-1d2)");
    round_trip("(d6+4d6k2)-d4", "(1d6+4d6k2)-1d4");
    round_trip("(d6-4d6k2)-d4", "(1d6-(4d6k2))-1d4");
    round_trip("4d6k2+-4", "(4d6k2)+-4");
    round_trip("4d6k2+(-2147483648)", "(4d6k2)+(-2147483648)");
    round_trip("(4d6k2*2)-d4", "4d6k2*2-1d4");
    round_trip("3(1d6>=4)", "3(1d6>=4)");
    round_trip("(1d6>=4)+1", "(1d6>=4)+1");
    round_trip("1d6+(1d6>=4)", "1d6+(1d6>=4)");
    round_trip("(2d20kh1>=15)+1", "(2d20kh1>=15)+1");
    round_trip("1d6>=4", "1d6>=4");
    round_trip("3d6>=10", "3d6>=10");
    round_trip("1d20+5>=13", "(1d20+5)>=13");
    round_trip("(1d20+5)>=13", "(1d20+5)>=13");
    round_trip("2d6-1>=10", "(2d6-1)>=10");
    round_trip("1d6+2-1>=6", "((1d6+2)-1)>=6");
    round_trip("1d6==6", "1d6==6");
    round_trip("1d6[3,5]", "1d6[3,5]");
    round_trip(" 1d6 [ 3 , 5 ] ", "1d6[3,5]");
    round_trip("2d6[8,10]", "2d6[8,10]");
    round_trip("3(1d6[4,6])", "3(1d6[4,6])");
    round_trip("1d6[3,3]", "1d6[3,3]");
    round_trip("1d6[-2,3]", "1d6[-2,3]");
    round_trip("1d20+5[13,18]", "(1d20+5)[13,18]");
    round_trip("(1d20+5)[13,18]", "(1d20+5)[13,18]");
    round_trip("2d6-1[8,10]", "(2d6-1)[8,10]");
    round_trip("2d6*3[18,24]", "(2d6*3)[18,24]");
    round_trip("(1d6[3,5])+1", "(1d6[3,5])+1");
    round_trip("1d6+(1d6[3,5])", "1d6+(1d6[3,5])");
    round_trip("1d6!=1", "1d6!=1");
    round_trip("1d6!=6", "1d6!=6");
    round_trip("1d6>3", "1d6>3");
    round_trip("1d6<3", "1d6<3");
    round_trip("(2d6)!>=10", "(2d6)!>=10");
    round_trip("(2d6)!3>=10", "(2d6)!3>=10");
    round_trip("1d6!>=6", "1d6!>=6");
    round_trip("1d6!>=6+1", "1d6!>=6+1");
    round_trip("1d6!1>=6", "1d6!1>=6");
    round_trip("1d6!==6", "1d6!==6");
    round_trip("(1d6)!==6", "1d6!==6");
    round_trip("1d6!3==6", "1d6!3==6");
    round_trip("(1d6)!3==6", "1d6!3==6");
    round_trip("1d6!!=6", "1d6!!=6");
    round_trip("-2", "-2");
    round_trip("1d6-2", "1d6-2");
    round_trip("1d6>=-2", "1d6>=-2");
    round_trip("2d6*3", "2d6*3");
    round_trip(" 2d6 * 3 ", "2d6*3");
    round_trip("(1d6+1d8)*2", "(1d6+1d8)*2");
    round_trip("2d6*3+1", "2d6*3+1");
    round_trip("2d6*3-1", "2d6*3-1");
    round_trip("(2d6*3)>=10", "(2d6*3)>=10");
    round_trip("2d6*3>=20", "(2d6*3)>=20");
    round_trip("2d6*3!>=20", "(2d6*3)!>=20");
    round_trip("2d6*-3", "2d6*-3");
    round_trip("d6*d4", "1d6*1d4");
    round_trip("d6/d4", "1d6/1d4");
    round_trip("d6/^4", "1d6/^4");
    round_trip("d6/~d4", "1d6/~1d4");
    round_trip(" (2d12+3) / d4 ", "(2d12+3)/1d4");
    round_trip("12/5*2", "(12/5)*2");
    round_trip("d6+d4/d8", "1d6+1d4/1d8");
    round_trip("d6-2*3/2", "1d6-(2*3)/2");
    round_trip("(2d6*3)/2", "(2d6*3)/2");
    round_trip("2d6*3/2!>=20", "((2d6*3)/2)!>=20");
    round_trip("d6/(d4-1)", "1d6/(1d4-1)");
    round_trip("d6-2*3", "1d6-2*3");
    round_trip("(d6>=4)*2", "(1d6>=4)*2");
    round_trip("2147483647*(d2*(0))", "2147483647*(1d2*0)");
    round_trip("2d6*3!>=20", "(2d6*3)!>=20");
    round_trip(" (2d12+3) * d4 ", "(2d12+3)*1d4");
    round_trip("d6+d4*d8", "1d6+1d4*1d8");
    round_trip("d6*d4>=20", "(1d6*1d4)>=20");
    round_trip("2d20kh1>=15", "2d20kh1>=15");
    round_trip("2d20kl2-2", "2d20kl2-2");
    round_trip("10d20kl10", "10d20kl10");
    round_trip("10d20kl10-10", "10d20kl10-10");
    round_trip("1d6+(1d8+2)", "1d6+(1d8+2)");
    round_trip("2147483647+(1+-1)", "2147483647+(1+-1)");
    round_trip("-2147483648+(-1+1)", "(-2147483648)+(-1+1)");
    round_trip("(d6>=4)>=1", "(1d6>=4)>=1");
    round_trip("(1d6>=4)>=1", "(1d6>=4)>=1");
    round_trip("(2d20kh1>=15)>=1", "(2d20kh1>=15)>=1");
    round_trip("d{1:1,6:2}", "1d{1:1,6:2}");
    round_trip("  d { 1 : 1 , 6 : 2 }  ", "1d{1:1,6:2}");
    round_trip("3d{1:1,6:2}", "3d{1:1,6:2}");
    round_trip("d{6:1,1:1,6:1}", "1d{1:1,6:2}");
    round_trip("d{-2:1,3:2}", "1d{-2:1,3:2}");
    round_trip("d{1:1,6:2}>=6", "1d{1:1,6:2}>=6");
    round_trip("2d{1:1,6:2}kh1", "2d{1:1,6:2}kh1");
    round_trip("d{1:1,6:2}!>=6", "1d{1:1,6:2}!>=6");
    round_trip("d{1:1,6:2}*2", "1d{1:1,6:2}*2");
    round_trip("3d{1:1,6:2}>=10", "3d{1:1,6:2}>=10");

    expect(near(parse("3d6").mean(), 10.5L), "parsed 3d6 mean");
    expect(near(parse("2d6*3").mean(), 21.0L), "parsed 2d6*3 mean");
    expect(near(parse("(1d6+1d8)*2").mean(), 16.0L), "parsed grouped multiply mean");
    expect(near(parse("2d6*3+1").mean(), 22.0L), "parsed 2d6*3+1 mean");
    expect(parse("2d6*3").odds().find(7) == nullptr, "parsed 2d6*3 uses scaled totals");
    expect(near(parse("2d6*3>=20").mean(), parse("2d6*3").at_least(20)),
           "parsed 2d6*3>=20 checks the scaled total");
    expect(near(parse("(2d6*3)>=20").mean(), parse("2d6*3>=20").mean()),
           "parenthesized multiplied condition matches");
    expect(parse("2d6*3!>=20").odds().size() > 0, "parsed explode after multiply");
    expect(near(parse("3(1d6>=4)").mean(), 1.5L), "parsed success count mean");
    expect(near(parse("(1d6>=4)+1").mean(), 1.5L), "parsed conditioned summand plus one");
    expect(parse("(1d6>=4)+1").odds().find(1) != nullptr &&
               parse("(1d6>=4)+1").odds().find(2) != nullptr,
           "parsed (1d6>=4)+1 totals 1 or 2");
    expect(near(parse("1d6+(1d6>=4)").mean(), 4.0L), "parsed die plus conditioned summand");
    expect(parse("1d6+(1d6>=4)").odds().find(1) != nullptr &&
               parse("1d6+(1d6>=4)").odds().find(7) != nullptr &&
               parse("1d6+(1d6>=4)").odds().find(0) == nullptr,
           "parsed 1d6+(1d6>=4) keeps the 1..7 distribution");
    expect(near(parse("1d6+1d6>=4").mean(), parse("1d6+1d6").at_least(4)),
           "parsed 1d6+1d6>=4 checks the sum");
    expect(parse("1d6+1d6>=4").odds().find(0) != nullptr &&
               parse("1d6+1d6>=4").odds().find(1) != nullptr &&
               parse("1d6+1d6>=4").odds().find(2) == nullptr,
           "parsed 1d6+1d6>=4 is a 0/1 check");
    expect(near(parse("3d6>=10").mean(), parse("3d6").at_least(10)), "sum then condition");
    expect(near(parse("1d20+5>=13").mean(), parse("1d20+5").at_least(13)),
           "parsed 1d20+5>=13 checks the additive total");
    expect(near(parse("(1d20+5)>=13").mean(), parse("1d20+5>=13").mean()),
           "parenthesized additive condition matches");
    expect(near(parse("2d6-1>=10").mean(), parse("2d6-1").at_least(10)),
           "parsed 2d6-1>=10 checks the subtracted total");
    expect(near(parse("1d6+2-1>=6").mean(), parse("1d6+2-1").at_least(6)),
           "parsed mixed add-subtract condition checks the total");
    expect(near(parse("1d6[3,5]").mean(), parse("1d6").range(3, 5)),
           "parsed 1d6[3,5] checks the range");
    expect(parse("1d6[3,5]").odds().find(0) != nullptr &&
               parse("1d6[3,5]").odds().find(1) != nullptr &&
               parse("1d6[3,5]").odds().find(2) == nullptr,
           "parsed 1d6[3,5] is a 0/1 check");
    expect(near(parse("2d6[8,10]").mean(), parse("2d6").range(8, 10)),
           "parsed 2d6[8,10] checks the sum");
    expect(near(parse("3(1d6[4,6])").mean(), 1.5L), "parsed range success count mean");
    expect(near(parse("1d6[3,3]").mean(), parse("1d6==3").mean()),
           "parsed 1d6[3,3] matches 1d6==3");
    expect(near(parse("1d20+5[13,18]").mean(), parse("1d20+5").range(13, 18)),
           "parsed 1d20+5[13,18] checks the additive total");
    expect(near(parse("(1d20+5)[13,18]").mean(), parse("1d20+5[13,18]").mean()),
           "parenthesized additive range matches");
    expect(near(parse("4d6k2-4").mean(), parse("4d6k2,3,4").mean()),
           "parsed 4d6k2-4 matches rank list");
    expect(near(parse("4d6kh2-4").mean(), parse("4d6k2,3,4").mean()),
           "parsed 4d6kh2-4 matches rank list");
    expect(near(parse("4d6kl2-4").mean(), parse("4d6kl2,3,4").mean()),
           "parsed 4d6kl2-4 matches lowest rank list");
    expect(save(parse("10d20kl10-10")) == "10d20kl10-10", "10d20kl10-10 is not ambiguous kl10");
    expect(save(parse(save(parse("10d20kl10-10")))) == "10d20kl10-10",
           "10d20kl10-10 save is stable");
    expect(save(parse("10d20kl10")) == "10d20kl10", "10d20kl10 keeps lowest ten");
    expect(save(parse("10d12k9,10")) == "10d12k9,10", "multi-digit keep rank list");
    expect(save(parse("(10d20kl10)-10")) == "(10d20kl10)-10",
           "parenthesized keep subtracts after keep");
    expect(near(parse("4d6k2-2").mean(), parse("4d6k2").mean()), "parsed 4d6k2-2 keeps rank 2");
    expect(near(parse("6d6k2-4,6").mean(), parse("6d6k2,3,4,6").mean()),
           "parsed 6d6k2-4,6 matches mixed rank list");
    expect(near(parse("(4d6k2)-4").mean(), parse("4d6k2").mean() - 4.0L),
           "parsed (4d6k2)-4 still subtracts");
    expect(parse("(4d6k2)-4").odds().find(-3) != nullptr, "parsed (4d6k2)-4 includes negative totals");
    expect(near(parse("2d20kh1").mean(), 13.825L), "parsed advantage mean");
    expect(near(parse("2d20kh1>=15").mean(), parse("2d20kh1").at_least(15)),
           "keep then condition");
    expect(parse("(2d6)!3>=10").odds().size() > 0, "parsed explode odds");
    expect(near(parse("1d6!1==6").mean(), 3.5L + 3.5L / 6.0L), "parsed explode once mean");
    expect(parse("1d6!3>=6").odds().size() > 0, "parsed explicit explode still works");
    expect(parse("1d1!3>=1").odds().find(4) != nullptr, "parsed finite always-true explode");
    expect(parse("1d6!>=6").odds().size() > 0, "parsed stoppable explode still finishes");
    expect(near(parse("1d6!==6").mean(), parse("1d6!>=6").mean()),
           "parsed unlimited explode on equals matches d6 explode on >=6");
    expect(near(parse("(1d6)!==6").mean(), parse("1d6!==6").mean()),
           "parenthesized unlimited explode on equals matches");
    expect(parse("1d6!==6").odds().find(6) == nullptr, "unlimited explode on 6 replaces 6");
    expect(near(parse("(1d6)!3==6").mean(), parse("1d6!3==6").mean()),
           "parenthesized bounded explode on equals matches");
    expect(near(parse("1d6!=6").mean(), 5.0L / 6.0L), "parsed 1d6!=6 is a not-equal check");
    expect(parse("1d6!=6").odds().find(0) != nullptr && parse("1d6!=6").odds().find(1) != nullptr &&
               parse("1d6!=6").odds().find(2) == nullptr,
           "parsed 1d6!=6 is a 0/1 check");
    expect(parse("1d6!!=6").odds().size() > 0, "parsed explode on not-equal still finishes");
    expect(parse("2d6").odds().size() == 11, "parsed tabletop 2d6");
    expect(parse("4d6kh3").odds().size() > 0, "parsed tabletop 4d6kh3");
    expect(parse("2d20kh1").odds().size() > 0, "parsed tabletop 2d20kh1");
    expect(near(parse("d{1:1,6:2}").mean(), 13.0L / 3.0L), "parsed weighted die mean");
    expect(near(parse("3d{1:1,6:2}").mean(), 13.0L), "parsed 3 weighted dice mean");
    expect(near(parse("d{1:1,6:2}>=6").mean(), 2.0L / 3.0L), "parsed weighted condition mean");
    expect(parse("2d{1:1,6:2}kh1").odds().size() > 0, "parsed weighted keep odds");
    expect(parse("d{1:1,6:2}!>=6").odds().size() > 0, "parsed weighted explode odds");
    expect(near(parse("d{1:1,6:2}*2").mean(), 26.0L / 3.0L), "parsed weighted multiply mean");
    expect(dice::detail::weight_to_long_double(parse("d6*d4").odds().total()) == 24.0L,
           "parsed d6*d4 total weight is 24");
    expect(near(parse("d6*d4").mean(), 8.75L), "parsed d6*d4 mean");
    expect(near(parse("(2d12+3)*d4").mean(), parse("(2d12+3)").mean() * parse("d4").mean()),
           "parsed grouped expression multiply mean");
    expect(near(parse("d6+2*3").mean(), parse("d6").mean() + 6.0L), "parsed d6+2*3 binds multiply first");
    expect(near(parse("d6-2*3").mean(), parse("d6").mean() - 6.0L),
           "parsed d6-2*3 binds multiply before subtraction");
    {
        const auto d6_d4 = parse("d6-d4").odds();
        expect(dice::detail::weight_to_long_double(d6_d4.total()) == 24.0L,
               "parsed d6-d4 total weight is 24");
        expect(d6_d4.find(0) != nullptr &&
                   dice::detail::weight_to_long_double(d6_d4.find(0)->weight) == 4.0L,
               "parsed d6-d4 weight at 0 is 4");
        expect(d6_d4.find(-3) != nullptr &&
                   dice::detail::weight_to_long_double(d6_d4.find(-3)->weight) == 1.0L &&
                   d6_d4.find(5) != nullptr &&
                   dice::detail::weight_to_long_double(d6_d4.find(5)->weight) == 1.0L,
               "parsed d6-d4 endpoint weights are 1");
    }
    expect(near(parse("d6-d4").mean(), 1.0L), "parsed d6-d4 mean");
    expect(near(parse("d6-2*d4").mean(), parse("d6").mean() - parse("2d4").mean()),
           "parsed d6-2*d4 binds multiply before subtraction");
    expect(near(parse("d6-d4>=0").mean(), parse("d6-d4").at_least(0)),
           "parsed d6-d4>=0 checks the difference");
    expect(save(parse("2147483647*(d2*(0))")) == "2147483647*(1d2*0)",
           "constant product re-saves with grouping");
    expect(save(parse(save(parse("2147483647*(d2*(0))")))) == "2147483647*(1d2*0)",
           "zero-folded product save is stable");
    expect(dice::detail::weight_to_long_double(parse("d6*(0)").odds().total()) == 6.0L,
           "d6*(0) keeps the die mass on zero");
    expect(dice::detail::weight_to_long_double(parse("0*d6").odds().total()) == 6.0L,
           "0*d6 keeps the die mass on zero");
    expect(save(parse("d6*(0)")) == "1d6*0",
           "d6*(0) saves as scaled zero multiply");
    expect(dice::detail::weight_to_long_double(parse(save(parse("d6*(0)"))).odds().total()) == 6.0L,
           "saved d6*0 keeps full zero weight");
    bool zero_times_overflow = false;
    try {
        (void)parse("0*(2147483647*d2)").odds();
    } catch (const dice::Error&) {
        zero_times_overflow = true;
    }
    expect(zero_times_overflow, "zero times overflowing inner product still errors");
    expect(near(parse("d6*d4>=20").mean(), parse("d6*d4").at_least(20)),
           "parsed d6*d4>=20 checks the product");
    expect(dice::detail::weight_to_long_double(parse("d6/d4").odds().total()) == 24.0L,
           "parsed d6/d4 total weight is 24");
    {
        const auto d6_d4 = parse("d6/d4").odds();
        expect(d6_d4.find(0) != nullptr &&
                   dice::detail::weight_to_long_double(d6_d4.find(0)->weight) == 6.0L,
               "parsed d6/d4 weight at 0 is 6");
    }
    expect(near(parse("12/5*2").mean(), 4.0L), "parsed 12/5*2 is 4");
    expect(parse("-5/2").odds().find(-3) != nullptr, "parsed -5/2 floors to -3");
    expect(parse("-5/^2").odds().find(-2) != nullptr, "parsed -5/^2 ceilings to -2");
    expect(parse("-5/~2").odds().find(-3) != nullptr, "parsed -5/~2 rounds to -3");
    expect(parse("5/~2").odds().find(3) != nullptr, "parsed 5/~2 rounds to 3");
    expect(near(parse("d6+d4/d8").mean(),
                       parse("d6").mean() + parse("d4/d8").mean()),
           "parsed d6+d4/d8 binds division before addition");
    expect(near(parse("d6-2*3/2").mean(), parse("d6").mean() - 3.0L),
           "parsed d6-2*3/2 binds multiply before division");
    expect(near(parse("d6/d4>=0").mean(), parse("d6/d4").at_least(0)),
           "parsed d6/d4>=0 checks the quotient");
    expect(parse("2d6*3/2!>=20").odds().size() > 0, "parsed divide before explode on scale");

    auto expect_division_error = [&](const char* input) {
        bool threw = false;
        try {
            (void)parse(input).odds();
        } catch (const dice::Error&) {
            threw = true;
        }
        expect(threw, input);
    };
    expect_division_error("d6/0");
    expect_division_error("d6/(d4-1)");
    expect_division_error("d6/(d6>=4)");
    expect_division_error("d6/(d6/d4)");
    expect_division_error("d6/(d6+-6)");
    expect_division_error("d6/(d1000!==1000-1001)");
    expect_division_error("d6/(d1000!==1000-3001)");
    expect(parse("d6/(d4+1)").odds().size() > 0, "parsed d6/(d4+1) allows a nonzero divisor");
    expect(parse("d6/(d4>=1)").odds().size() > 0, "parsed d6/(d4>=1) allows a always-true condition");
    expect(parse("d6/(d6!==6)").odds().size() > 0, "parsed positive unlimited explode divisor");
    expect_division_error("d6/(d4-4)");
    auto expect_divisor_reject_before_roll = [&](const char* input) {
        bool odds_threw = false;
        try {
            (void)parse(input).odds();
        } catch (const dice::Error&) {
            odds_threw = true;
        }
        expect(odds_threw, input);
        bool roll_threw = false;
        try {
            std::mt19937_64 rng{13};
            (void)parse(input).roll(rng);
        } catch (const dice::Error&) {
            roll_threw = true;
        }
        expect(roll_threw, input);
    };
    expect_divisor_reject_before_roll("d6/(d4-1)");
    expect_divisor_reject_before_roll("d6/(d6>=4)");
    expect_divisor_reject_before_roll("d6/(d6/d4)");
    expect_divisor_reject_before_roll("d6/(d6+-6)");
    expect_division_error("1d{1:1,2147483647:1}!==2147483647");

    auto expect_throw = [&](const char* input, const char* message) {
        bool threw = false;
        try {
            (void)parse(input);
        } catch (const dice::Error&) {
            threw = true;
        }
        expect(threw, message);
    };

    expect_throw("3d6+", "invalid roll string throws");
    expect_throw("1d6>=4+1", "unparenthesized comparison then add throws");
    expect_throw("1d6[5,3]", "reversed range condition throws");
    expect_throw("1d6[3,5]+1", "unparenthesized range then add throws");
    expect_throw("1d6[3,5", "unclosed range condition throws");
    expect_throw("1d6[3 5]", "range condition missing comma throws");
    expect_throw("4d6k4-2", "reversed keep rank span throws");
    expect_throw("4d6kh4-2", "reversed kh rank span throws");
    expect_throw("4d6kl4-2", "reversed kl rank span throws");
    expect_throw("4d6k2-5", "keep rank span above times throws");
    expect_throw("4d6k2-4,6", "keep rank list with out-of-range rank throws");
    expect_throw("4d6k1-11", "keep rank span wider than times limit throws");
    expect_throw("9999999999d6", "overflowing count throws");
    expect_throw("2147483648d6", "count above INT_MAX throws");
    expect_throw("d9999999999", "overflowing sides throws");
    expect_throw("d2147483648", "sides above INT_MAX throws");
    expect_throw("1d6>=9999999999", "overflowing threshold throws");
    expect_throw("1d6>=2147483648", "threshold above INT_MAX throws");
    expect_throw("1d6>=-2147483649", "threshold below INT_MIN throws");
    expect_throw("2d20kh9999999999", "overflowing keep rank throws");
    expect_throw("2d20kh2147483648", "keep rank above INT_MAX throws");
    expect_throw("4d6k2,2147483648", "keep rank list overflow throws");
    expect_throw("(2d6)!9999999999>=10", "overflowing explode cap throws");
    expect_throw("(2d6)!2147483648>=10", "explode cap above INT_MAX throws");
    expect_throw("d1001", "sides above limit throws");
    expect_throw("d100000", "huge sides throws");
    expect_throw("d2147483647", "INT_MAX sides throws");
    expect_throw("101d6", "pool above limit throws");
    expect_throw("11d6kh1", "keep times above limit throws");
    expect_throw("1d6!21>=6", "explode max above limit throws");
    expect_throw("1d6!500>=6", "explode max 500 throws");
    expect_throw("2d6*9999999999", "overflowing multiplier throws");
    expect_throw("2d6*2147483648", "multiplier above INT_MAX throws");
    expect_throw("2d6*-2147483649", "multiplier below INT_MIN throws");
    expect_throw("2d6*", "missing multiplier throws");
    {
        const auto dist = parse("1d46*1d46").odds();
        expect(dist.size() == 683, "d46*d46 has 683 distinct totals");
        expect(dice::detail::weight_to_long_double(dist.total()) == 2116.0L,
               "d46*d46 total weight is 2116");
    }

    bool oversized_product = false;
    try {
        (void)parse("1d100*1d100").odds();
    } catch (const dice::Error&) {
        oversized_product = true;
    }
    expect(oversized_product, "oversized distinct product odds throw");

    auto expect_subtraction_error = [&](const char* input) {
        bool threw = false;
        try {
            (void)parse(input).odds();
        } catch (const dice::Error&) {
            threw = true;
        }
        expect(threw, input);
    };
    expect(parse("-1-1073741824*-2").median() == std::numeric_limits<int>::max(),
           "-1-1073741824*-2 folds to INT_MAX");
    expect_subtraction_error("0-1073741824*-2");
    expect_subtraction_error("0--2147483648");
    expect(parse("d{-1:1}--2147483648").median() == std::numeric_limits<int>::max(),
           "d{-1:1}--2147483648 folds to INT_MAX");
    expect_subtraction_error("d{2147483647:1}--1");
    bool int_min_sub_roll = false;
    try {
        std::mt19937_64 rng{9};
        (void)parse("d{2147483647:1}--1").roll(rng);
    } catch (const dice::Error&) {
        int_min_sub_roll = true;
    }
    expect(int_min_sub_roll, "d{2147483647:1}--1 roll throws");

    auto expect_addition_error = [&](const char* input) {
        bool threw = false;
        try {
            (void)parse(input).odds();
        } catch (const dice::Error&) {
            threw = true;
        }
        expect(threw, input);
    };
    expect(parse("2147483646+1").median() == std::numeric_limits<int>::max(),
           "2147483646+1 reaches INT_MAX");
    expect(parse("2147483647+0").median() == std::numeric_limits<int>::max(),
           "2147483647+0 stays at INT_MAX");
    expect_addition_error("2147483647+1");
    expect_addition_error("-2147483648+-1");
    expect_addition_error("2d{2147483647:1}");
    expect_addition_error("2d{2147483647:1}kh2");
    bool add_overflow_roll = false;
    try {
        std::mt19937_64 rng{10};
        (void)parse("2147483647+1").roll(rng);
    } catch (const dice::Error&) {
        add_overflow_roll = true;
    }
    expect(add_overflow_roll, "2147483647+1 roll throws");
    expect_throw("d{}", "empty weighted die throws");
    expect_throw("d{1:0}", "zero weight throws");
    expect_throw("d{1:-1}", "negative weight throws");
    expect_throw("d{1:1,1:2147483647}", "combined weight overflow throws");
    expect_throw("d{1:2147483648}", "weight above INT_MAX throws");
    expect_throw("d{1}", "weighted die missing weight throws");
    expect_throw("d{1:1", "unclosed weighted die throws");

    bool scaled_overflow = false;
    try {
        (void)parse("2000000000*2").odds();
    } catch (const dice::Error&) {
        scaled_overflow = true;
    }
    expect(scaled_overflow, "parsed scaled total overflow throws");

    expect(parse("10d20kh1").odds().size() > 0, "parsed 10d20kh1 contiguous keep odds");
    bool oversized_arbitrary_keep = false;
    try {
        (void)parse("10d20k2").odds();
    } catch (const dice::Error&) {
        oversized_arbitrary_keep = true;
    }
    expect(oversized_arbitrary_keep, "parsed 10d20k2 still exceeds keep combinations");

    bool always_threw = false;
    try {
        (void)parse("1d1!>=1").odds();
    } catch (const dice::Error&) {
        always_threw = true;
    }
    expect(always_threw, "parsed always-true explode throws");
}

template <class Roll, class Parse, class Save>
void test_semantic_round_trips(Parse parse, Save save) {
    using odds_type = typename Roll::odds_type;

    auto distributions_match = [](const odds_type& left, const odds_type& right) {
        if (left.size() != right.size()) {
            return false;
        }
        for (const auto& entry : left.entries()) {
            const auto* other = right.find(entry.data);
            if (other == nullptr || entry.weight != other->weight) {
                return false;
            }
        }
        return true;
    };

    auto semantic_round_trip = [&](const char* input) {
        const Roll original = parse(input);
        const std::string saved = save(original);
        Roll replayed;
        bool parsed = false;
        try {
            replayed = parse(saved);
            parsed = true;
        } catch (const dice::Error&) {
        }
        expect(parsed, input);
        if (!parsed) {
            return;
        }
        expect(distributions_match(original.odds(), replayed.odds()), input);
        expect(save(replayed) == saved, input);
    };

    semantic_round_trip("2d20kl2-2");
    semantic_round_trip("(d6>=4)>=1");
    semantic_round_trip("(1d6>=4)>=1");
    semantic_round_trip("(d6>=4)[0,1]");
    semantic_round_trip("((1d6+2)-1)>=6");
    semantic_round_trip("(1d20+5)[13,18]");
    semantic_round_trip("(2d6*3)>=20");
    semantic_round_trip("(4d6k2)-4");
    semantic_round_trip("1d6+(4d6k2)-4");
    semantic_round_trip("1d6+((4d6k2)-4)");
    semantic_round_trip("(d6>=4)-d2");
    semantic_round_trip("(4d6kl2)-2");
    semantic_round_trip("3d6kl2-2");
    semantic_round_trip("4d6k2-2");
    semantic_round_trip("1d6+(1d8+2)");
    semantic_round_trip("2147483647+(1+-1)");
    semantic_round_trip("-2147483648+(-1+1)");
    semantic_round_trip("(2d20kh1>=15)>=1");
}

/// URBG with range [0, 5] so `uniform_int_distribution(1, 6)` maps 0→1 … 5→6.
struct ScriptedD6Rng {
    std::vector<int> faces;
    std::size_t index = 0;
    using result_type = std::uint32_t;
    static constexpr result_type min() { return 0; }
    static constexpr result_type max() { return 5; }
    result_type operator()() {
        const int face = index < faces.size() ? faces[index++] : faces.back();
        return static_cast<result_type>(face);
    }
};

static ScriptedD6Rng rng_with_faces(std::vector<int> faces) {
    for (int face : faces) {
        expect(face >= 0 && face <= 5, "scripted d6 rng face fits [0, 5]");
    }
    ScriptedD6Rng rng;
    rng.faces = std::move(faces);
    return rng;
}

template <class Roll, class ParseFn>
void test_explode_completeness(ParseFn parse) {
    auto throws_error = [](auto&& fn) {
        try {
            fn();
            return false;
        } catch (const dice::Error&) {
            return true;
        }
    };

    const auto inner_meta = parse("1d6!==6").odds_with_metadata();
    expect(!inner_meta.complete, "inner unlimited explode on equals is incomplete");
    int inner_max = std::numeric_limits<int>::min();
    for (const auto& entry : inner_meta.dist.entries()) {
        inner_max = std::max(inner_max, entry.data);
    }
    expect(inner_meta.dist.size() > 0, "inner unlimited explode has truncated support");
    if constexpr (std::is_same_v<Roll, dice::bigint::Roll>) {
        bool all_le_1000 = true;
        for (const auto& entry : inner_meta.dist.entries()) {
            if (entry.data > 1000) {
                all_le_1000 = false;
            }
        }
        expect(all_le_1000, "issue #45 int inner proxy still matches outer <=1000");
        expect(inner_max == 954, "issue #45 int inner proxy tops out at 954");
    }

    const auto nested = parse("(1d6!==6)!<=1000");
    expect(nested.odds_with_metadata().complete == false, "issue #45 nested explode odds incomplete");
    expect(!throws_error([&] { (void)nested.odds(); }), "issue #45 nested explode odds finish");
    expect(!throws_error([&] { (void)nested.mean(); }), "issue #45 nested explode mean is approximate");
    expect(throws_error([&] { (void)parse("1d1!>=1").odds(); }), "proven always-true explode odds throw");
    expect(throws_error([&] { (void)parse("1d6!>=1").odds(); }),
           "full-support d6 explode on >=1 still throws");

    expect(parse("2d6").odds_complete(), "simple roll odds are complete");
    expect(parse("1d6!3==6").odds_complete(), "explicit explode cap stays complete");

    std::vector<int> six_then_one(167, 5);
    six_then_one.push_back(0);
    auto scripted = rng_with_faces(std::move(six_then_one));
    const auto outcome = nested.roll(scripted);
    expect(outcome.total == 1003, "issue #45 scripted nested roll totals 1003");
    expect(outcome.dice.size() == 168, "issue #45 scripted nested roll records 168 faces");

    if constexpr (std::is_same_v<Roll, dice::long_double::Roll>) {
        const auto nested_hi = parse("(1d6!==6)!<=2500");
        expect(!nested_hi.odds_with_metadata().complete, "float nested explode odds incomplete");
        std::vector<int> long_run(417, 5);
        long_run.push_back(0);
        auto hi_scripted = rng_with_faces(std::move(long_run));
        const auto hi_outcome = nested_hi.roll(hi_scripted);
        expect(hi_outcome.total == 2503, "float nested scripted roll exceeds outer <=2500");
    }
}

template <class ParseFn>
void test_bigint_analysis(ParseFn parse) {
    // Issue #44 repro: dice analyze '100(4d6>=14)' printed -nan mean and stddev.
    {
        const auto roll = parse("100(4d6>=14)");
        const long double mu = roll.mean();
        const long double sigma = roll.stddev();
        expect(std::isfinite(static_cast<double>(mu)), "issue #44 huge pool mean is finite");
        expect(std::isfinite(static_cast<double>(sigma)), "issue #44 huge pool stddev is finite");
        expect(mu > 55.0L && mu < 56.5L, "issue #44 huge pool mean is scale-safe");
        expect(roll.median() == 56, "issue #44 huge pool median uses exact mass");
    }
    expect(parse("d{1:1,2:1}").median() == 1,
           "bigint median at a true 50% tie picks the lower total");
    // Issue #44 repro: dice analyze '((4d{0:2147483647,1:1}==4)+d2)>=2' reported median 0.
    expect(parse("((4d{0:2147483647,1:1}==4)+d2)>=2").median() == 1,
           "issue #44 skewed near-tie median uses exact mass");
}

template <class ParseFn>
void test_probability_fraction_precision(ParseFn parse) {
    const long double exact = 15.0L / 216.0L;
    expect(parse("3d6").range(7, 7) == static_cast<double>(exact),
           "3d6 P(total=7) divides in long double before double cast");
}
