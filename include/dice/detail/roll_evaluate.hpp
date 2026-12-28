#pragma once

#include "dice/detail/roll_ast.hpp"
#include "dice/detail/roll_odds_build.hpp"

#include <random>
#include <utility>
#include <vector>

namespace dice::detail {

template <class Odds, std::size_t MaxOddsSize, class URBG>
inline Outcome evaluate_roll(const Node& node, URBG& rng) {
    Outcome outcome;
    switch (node.kind) {
        case Kind::die: {
            std::uniform_int_distribution<int> dist(1, node.sides);
            const int face = dist(rng);
            outcome.total = face;
            outcome.dice = {face};
            return outcome;
        }
        case Kind::weighted: {
            unsigned long long total = 0;
            for (const auto& entry : node.faces) {
                total += static_cast<unsigned long long>(entry.second);
            }
            std::uniform_int_distribution<unsigned long long> dist(0, total - 1);
            unsigned long long ticket = dist(rng);
            int face = node.faces.back().first;
            for (const auto& [candidate, weight] : node.faces) {
                if (ticket < static_cast<unsigned long long>(weight)) {
                    face = candidate;
                    break;
                }
                ticket -= static_cast<unsigned long long>(weight);
            }
            outcome.total = face;
            outcome.dice = {face};
            return outcome;
        }
        case Kind::constant:
            outcome.total = node.value;
            return outcome;
        case Kind::sum:
            for (const auto& child : node.children) {
                Outcome part = evaluate_roll<Odds, MaxOddsSize>(*child, rng);
                outcome.total = add_total(outcome.total, part.total);
                collect_dice(part, outcome.dice);
                outcome.children.push_back(std::move(part));
            }
            return outcome;
        case Kind::subtract: {
            Outcome left_part = evaluate_roll<Odds, MaxOddsSize>(*node.children.front(), rng);
            Outcome right_part = evaluate_roll<Odds, MaxOddsSize>(*node.children.back(), rng);
            collect_dice(left_part, outcome.dice);
            collect_dice(right_part, outcome.dice);
            outcome.children.push_back(std::move(left_part));
            outcome.children.push_back(std::move(right_part));
            outcome.total =
                subtract_total(outcome.children[0].total, outcome.children[1].total);
            return outcome;
        }
        case Kind::repeat:
            for (int i = 0; i < node.count; ++i) {
                Outcome part = evaluate_roll<Odds, MaxOddsSize>(*node.children.front(), rng);
                outcome.total = add_total(outcome.total, part.total);
                collect_dice(part, outcome.dice);
                outcome.children.push_back(std::move(part));
            }
            return outcome;
        case Kind::condition: {
            Outcome part = evaluate_roll<Odds, MaxOddsSize>(*node.children.front(), rng);
            outcome.dice = part.dice;
            outcome.children.push_back(part);
            outcome.total =
                matches(node.cond, part.total, node.value, node.range_hi) ? 1 : 0;
            return outcome;
        }
        case Kind::keep: {
            std::vector<Outcome> parts;
            std::vector<int> totals;
            parts.reserve(static_cast<std::size_t>(node.count));
            totals.reserve(static_cast<std::size_t>(node.count));
            for (int i = 0; i < node.count; ++i) {
                Outcome part = evaluate_roll<Odds, MaxOddsSize>(*node.children.front(), rng);
                totals.push_back(part.total);
                collect_dice(part, outcome.dice);
                parts.push_back(std::move(part));
            }
            outcome.total = kept_total(totals, node.ranks, node.keep_high);
            outcome.children = std::move(parts);
            return outcome;
        }
        case Kind::explode: {
            constexpr int safety_cap = 100000;
            if (node.count < 0) {
                const RollOddsBuild<Odds> inner_odds =
                    RollOddsBuilder<Odds, MaxOddsSize>::build_odds_meta(*node.children.front());
                if (inner_odds.complete &&
                    RollOddsBuilder<Odds, MaxOddsSize>::always_explodes(inner_odds.dist, node.cond, node.value)) {
                    throw Error("explode condition is always true");
                }
            }
            int explosions = 0;
            while (true) {
                Outcome part = evaluate_roll<Odds, MaxOddsSize>(*node.children.front(), rng);
                outcome.total = explode_step_total(outcome.total, part.total);
                collect_dice(part, outcome.dice);
                const bool triggered =
                    matches(node.cond, part.total, node.value, node.range_hi);
                outcome.children.push_back(std::move(part));
                if (!triggered) {
                    return outcome;
                }
                if (node.count >= 0 && explosions >= node.count) {
                    return outcome;
                }
                if (explosions >= safety_cap) {
                    throw Error("explode exceeded safety cap");
                }
                ++explosions;
            }
        }
        case Kind::multiply: {
            if (node.children.size() == 2) {
                Outcome left_part = evaluate_roll<Odds, MaxOddsSize>(*node.children.front(), rng);
                Outcome right_part = evaluate_roll<Odds, MaxOddsSize>(*node.children.back(), rng);
                collect_dice(left_part, outcome.dice);
                collect_dice(right_part, outcome.dice);
                outcome.children.push_back(std::move(left_part));
                outcome.children.push_back(std::move(right_part));
                outcome.total =
                    scaled_total(outcome.children[0].total, outcome.children[1].total);
                return outcome;
            }
            Outcome part = evaluate_roll<Odds, MaxOddsSize>(*node.children.front(), rng);
            outcome.dice = part.dice;
            outcome.children.push_back(std::move(part));
            outcome.total = scaled_total(part.total, node.value);
            return outcome;
        }
        case Kind::divide: {
            Outcome left_part = evaluate_roll<Odds, MaxOddsSize>(*node.children.front(), rng);
            Outcome right_part = evaluate_roll<Odds, MaxOddsSize>(*node.children.back(), rng);
            collect_dice(left_part, outcome.dice);
            collect_dice(right_part, outcome.dice);
            outcome.children.push_back(std::move(left_part));
            outcome.children.push_back(std::move(right_part));
            outcome.total = divide_total(outcome.children[0].total, outcome.children[1].total,
                                         node.divide_round);
            return outcome;
        }
    }
    throw Error("unknown roll kind");
}

}  // namespace dice::detail
