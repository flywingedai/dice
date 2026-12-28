#include "cli_analyze.hpp"
#include "dice/dice.hpp"
#include "dice/version.hpp"
#include "odds/bigint.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace {

using dice_cli::Mode;
using dice_cli::fail;
using dice_cli::json_escape;
using dice_cli::mode_name;
using dice_cli::print_analyze;

std::string join_args(int argc, char** argv, int start) {
    std::string text;
    for (int i = start; i < argc; ++i) {
        if (i != start) {
            text.push_back(' ');
        }
        text += argv[i];
    }
    return text;
}

std::optional<std::filesystem::path> mode_path() {
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg != nullptr && xdg[0] != '\0') {
        return std::filesystem::path(xdg) / "dice" / "mode";
    }
    if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0') {
        return std::filesystem::path(home) / ".config" / "dice" / "mode";
    }
    return std::nullopt;
}

Mode parse_mode(std::string_view text) {
    if (text == "int") {
        return Mode::integer;
    }
    if (text == "float") {
        return Mode::floating;
    }
    fail("mode must be int or float");
}

Mode load_mode() {
    const auto path = mode_path();
    if (!path) {
        return Mode::integer;
    }
    std::ifstream in(*path);
    if (!in) {
        return Mode::integer;
    }
    std::string text;
    in >> text;
    if (text.empty()) {
        return Mode::integer;
    }
    return parse_mode(text);
}

void save_mode(Mode mode) {
    const auto path = mode_path();
    if (!path) {
        fail("HOME or XDG_CONFIG_HOME is required to store dice mode");
    }
    std::filesystem::create_directories(path->parent_path());
    std::ofstream out(*path);
    if (!out) {
        fail("could not write dice mode");
    }
    out << mode_name(mode) << '\n';
}

void print_help() {
    std::cout << "dice roll [--mode int|float] [--seed N] <expr>\n"
              << "                     roll and print faces, then the total\n"
              << "dice odds [--mode int|float] <expr>\n"
              << "                     print outcome weights as JSON\n"
              << "dice analyze [--mode int|float] <expr> [sd...]\n"
              << "                     one expression argument, then optional sd bands\n"
              << "dice mode [int|float]\n"
              << "                     show or set the odds backend\n"
              << "dice --help          show this help\n"
              << "dice --version       print the version\n"
              << "\n"
              << "Per-command --mode overrides the saved backend for one invocation.\n"
              << "It must appear before the expression and does not change saved mode.\n"
              << "Optional --seed on roll fixes std::mt19937_64 for reproducible output in this\n"
              << "build; it does not apply to odds or analyze.\n";
}

struct CommandOptions {
    std::optional<Mode> mode_override;
    std::optional<std::uint64_t> seed;
};

void reject_misplaced_options(char** argv, int from, int to) {
    for (int i = from; i < to; ++i) {
        const std::string_view token = argv[i];
        if (token == "--mode" || token == "--seed") {
            fail("options must precede the expression");
        }
    }
}

std::uint64_t parse_seed(std::string_view text) {
    if (text.empty()) {
        fail("--seed requires a non-negative integer");
    }
    if (text.front() == '-') {
        fail("seed must be non-negative");
    }
    std::uint64_t value = 0;
    const auto result =
        std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec == std::errc::result_out_of_range) {
        fail("seed out of range");
    }
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        fail("seed must be a non-negative integer");
    }
    return value;
}

CommandOptions parse_command_options(int argc, char** argv, int& index, bool allow_seed) {
    CommandOptions options;
    while (index < argc) {
        const std::string_view token = argv[index];
        if (token == "--mode") {
            if (options.mode_override) {
                fail("duplicate --mode");
            }
            if (index + 1 >= argc) {
                fail("--mode requires int or float");
            }
            options.mode_override = parse_mode(argv[index + 1]);
            index += 2;
            continue;
        }
        if (token == "--seed") {
            if (!allow_seed) {
                fail("unknown option");
            }
            if (options.seed) {
                fail("duplicate --seed");
            }
            if (index + 1 >= argc) {
                fail("--seed requires a non-negative integer");
            }
            options.seed = parse_seed(argv[index + 1]);
            index += 2;
            continue;
        }
        if (token.starts_with("--")) {
            fail("unknown option");
        }
        break;
    }
    return options;
}

Mode resolve_mode(const CommandOptions& options) {
    if (options.mode_override) {
        return *options.mode_override;
    }
    return load_mode();
}

bool parse_number(std::string_view text, long double& value) {
    if (text.empty()) {
        return false;
    }
    const std::string token(text);
    char* end = nullptr;
    value = std::strtold(token.c_str(), &end);
    return end != token.c_str() && *end == '\0' && std::isfinite(value);
}

long double parse_sd(std::string_view text) {
    long double value = 0;
    if (!parse_number(text, value) || value <= 0.0L) {
        fail("sd must be a positive number");
    }
    return value;
}

void print_roll(const dice::Outcome& outcome) {
    std::cout << "dice";
    for (int face : outcome.dice) {
        std::cout << ' ' << face;
    }
    std::cout << '\n' << "total " << outcome.total << '\n';
}

template <class Roll>
void print_odds(const Roll& roll, Mode mode) {
    auto meta = roll.odds_with_metadata();
    auto dist = std::move(meta.dist);
    const bool complete = meta.complete;
    auto entries = dist.entries();
    std::sort(entries.begin(), entries.end(),
              [](const auto& left, const auto& right) { return left.data < right.data; });

    std::cout << "{\n"
              << "  \"mode\": " << json_escape(mode_name(mode)) << ",\n"
              << "  \"expression\": " << json_escape(roll.str()) << ",\n"
              << "  \"complete\": " << (complete ? "true" : "false") << ",\n";
    if constexpr (std::is_same_v<typename Roll::odds_type, dice::bigint::Odds>) {
        std::cout << "  \"total\": " << odds::bigint_string(dist.total())
                  << ",\n  \"outcomes\": [";
    } else {
        std::cout << "  \"total\": 100,\n  \"outcomes\": [";
    }
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const auto& entry = entries[i];
        std::cout << (i == 0 ? "\n" : ",\n") << "    {\"value\": " << entry.data;
        if constexpr (std::is_same_v<typename Roll::odds_type, dice::bigint::Odds>) {
            std::cout << ", \"weight\": " << odds::bigint_string(entry.weight);
        }
        std::cout << ", \"percent\": " << std::defaultfloat << std::setprecision(4)
                  << dist.weight_as_percent(entry.weight) << '}';
    }
    if (!entries.empty()) {
        std::cout << '\n' << "  ";
    }
    std::cout << "]\n}\n";
}

int run(int argc, char** argv) {
    if (argc < 2) {
        print_help();
        return 1;
    }
    const std::string_view command = argv[1];
    if (command == "-h" || command == "--help" || command == "help") {
        print_help();
        return 0;
    }
    if (command == "--version") {
        std::cout << DICE_VERSION << '\n';
        return 0;
    }

    if (command == "mode") {
        if (argc == 2) {
            std::cout << mode_name(load_mode()) << '\n';
            return 0;
        }
        if (argc != 3) {
            fail("usage: dice mode [int|float]");
        }
        const Mode mode = parse_mode(argv[2]);
        save_mode(mode);
        std::cout << mode_name(mode) << '\n';
        return 0;
    }

    if (command == "analyze") {
        int index = 2;
        const CommandOptions options = parse_command_options(argc, argv, index, false);
        if (index >= argc) {
            fail("usage: dice analyze [--mode int|float] <expr> [sd...]");
        }
        reject_misplaced_options(argv, index + 1, argc);
        if (index + 1 < argc) {
            long double probe = 0;
            if (!parse_number(argv[index + 1], probe)) {
                fail("expression must be a single argument; quote expressions with spaces");
            }
        }
        const std::string expr = argv[index];
        std::vector<long double> sds{1};
        for (int i = index + 1; i < argc; ++i) {
            const long double sd = parse_sd(argv[i]);
            if (std::find(sds.begin(), sds.end(), sd) == sds.end()) {
                sds.push_back(sd);
            }
        }
        const Mode mode = resolve_mode(options);
        if (mode == Mode::integer) {
            print_analyze(dice::bigint::parse(expr), mode, sds);
        } else {
            print_analyze(dice::long_double::parse(expr), mode, sds);
        }
        return 0;
    }

    if (command != "roll" && command != "odds") {
        fail("unknown command");
    }
    const bool allow_seed = (command == "roll");
    int index = 2;
    const CommandOptions options = parse_command_options(argc, argv, index, allow_seed);
    if (index >= argc) {
        const char* usage_suffix = allow_seed ? " [--mode int|float] [--seed N] <expr>"
                                              : " [--mode int|float] <expr>";
        fail(std::string("usage: dice ") + std::string(command) + usage_suffix);
    }
    reject_misplaced_options(argv, index, argc);

    const std::string expr = join_args(argc, argv, index);
    const Mode mode = resolve_mode(options);
    if (command == "roll") {
        if (options.seed) {
            std::mt19937_64 rng(*options.seed);
            if (mode == Mode::integer) {
                print_roll(dice::bigint::parse(expr).roll(rng));
            } else {
                print_roll(dice::long_double::parse(expr).roll(rng));
            }
        } else if (mode == Mode::integer) {
            print_roll(dice::bigint::parse(expr).roll());
        } else {
            print_roll(dice::long_double::parse(expr).roll());
        }
        return 0;
    }

    if (mode == Mode::integer) {
        print_odds(dice::bigint::parse(expr), mode);
    } else {
        print_odds(dice::long_double::parse(expr), mode);
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const dice::Error& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
