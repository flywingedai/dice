#include "dice/dice.hpp"
#include "odds/bigint.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>

namespace {

enum class Mode { integer, floating };

[[noreturn]] void fail(const std::string& message) {
    throw dice::Error(message);
}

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

const char* mode_name(Mode mode) {
    return mode == Mode::integer ? "int" : "float";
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
    std::cout << "dice roll <expr>     roll and print faces, then the total\n"
              << "dice odds <expr>     print outcome weights as JSON\n"
              << "dice mode [int|float]\n"
              << "                     show or set the odds backend\n";
}

void print_roll(const dice::Outcome& outcome) {
    std::cout << "dice";
    for (int face : outcome.dice) {
        std::cout << ' ' << face;
    }
    std::cout << '\n' << "total " << outcome.total << '\n';
}

std::string json_escape(std::string_view text) {
    std::string out;
    out.push_back('"');
    for (char ch : text) {
        switch (ch) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\n':
                out += "\\n";
                break;
            default:
                out.push_back(ch);
                break;
        }
    }
    out.push_back('"');
    return out;
}

template <class Roll>
void print_odds(const Roll& roll, Mode mode) {
    auto dist = roll.odds();
    auto entries = dist.entries();
    std::sort(entries.begin(), entries.end(),
              [](const auto& left, const auto& right) { return left.data < right.data; });

    std::cout << "{\n"
              << "  \"mode\": " << json_escape(mode_name(mode)) << ",\n"
              << "  \"expression\": " << json_escape(roll.str()) << ",\n";
    if constexpr (std::is_same_v<typename Roll::odds_type, dice::bigint::Odds>) {
        std::cout << "  \"total\": " << json_escape(odds::bigint_string(dist.total()))
                  << ",\n  \"outcomes\": [";
    } else {
        std::cout << "  \"total\": 100,\n  \"outcomes\": [";
    }
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const auto& entry = entries[i];
        std::cout << (i == 0 ? "\n" : ",\n") << "    {\"value\": " << entry.data;
        if constexpr (std::is_same_v<typename Roll::odds_type, dice::bigint::Odds>) {
            std::cout << ", \"weight\": " << json_escape(odds::bigint_string(entry.weight));
        } else {
            std::cout << ", \"percent\": " << std::defaultfloat << std::setprecision(4)
                      << dist.weight_as_percent(entry.weight);
        }
        std::cout << '}';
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

    if (command != "roll" && command != "odds") {
        fail("unknown command");
    }
    if (argc < 3) {
        fail(std::string("usage: dice ") + std::string(command) + " <expr>");
    }

    const std::string expr = join_args(argc, argv, 2);
    const Mode mode = load_mode();
    if (command == "roll") {
        if (mode == Mode::integer) {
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
