#include "dice/dice.hpp"
#include "dice/version.hpp"
#include "odds/bigint.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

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
              << "dice analyze <expr> [sd...]\n"
              << "                     one expression argument, then optional sd bands\n"
              << "dice mode [int|float]\n"
              << "                     show or set the odds backend\n"
              << "dice --help          show this help\n"
              << "dice --version       print the version\n";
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

void print_stat(long double value) {
    std::cout << std::defaultfloat << std::setprecision(4) << value;
}

template <class Roll>
double band_percent(const Roll& roll, long double low, long double high) {
    const long double lo = std::ceil(low);
    const long double hi = std::floor(high);
    if (lo > hi || lo > static_cast<long double>(std::numeric_limits<int>::max()) ||
        hi < static_cast<long double>(std::numeric_limits<int>::min())) {
        return 0.0;
    }
    const int lo_i = lo < static_cast<long double>(std::numeric_limits<int>::min())
                         ? std::numeric_limits<int>::min()
                         : static_cast<int>(lo);
    const int hi_i = hi > static_cast<long double>(std::numeric_limits<int>::max())
                         ? std::numeric_limits<int>::max()
                         : static_cast<int>(hi);
    return 100.0 * roll.range(lo_i, hi_i);
}

template <class Roll>
void print_analyze(const Roll& roll, Mode mode, const std::vector<long double>& sds) {
    const long double mu = roll.mean();
    const int mid = roll.median();
    const long double sigma = roll.stddev();

    std::cout << "{\n"
              << "  \"mode\": " << json_escape(mode_name(mode)) << ",\n"
              << "  \"expression\": " << json_escape(roll.str()) << ",\n"
              << "  \"complete\": " << (roll.odds_complete() ? "true" : "false") << ",\n"
              << "  \"mean\": ";
    print_stat(mu);
    std::cout << ",\n  \"median\": " << mid << ",\n  \"stddev\": ";
    print_stat(sigma);
    std::cout << ",\n  \"bands\": [";
    for (std::size_t i = 0; i < sds.size(); ++i) {
        const long double sd = sds[i];
        const long double low = mu - sd * sigma;
        const long double high = mu + sd * sigma;
        std::cout << (i == 0 ? "\n" : ",\n") << "    {\"sd\": ";
        print_stat(sd);
        std::cout << ", \"low\": ";
        print_stat(low);
        std::cout << ", \"high\": ";
        print_stat(high);
        std::cout << ", \"percent\": " << std::defaultfloat << std::setprecision(4)
                  << band_percent(roll, low, high) << '}';
    }
    if (!sds.empty()) {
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
        if (argc < 3) {
            fail("usage: dice analyze <expr> [sd...]");
        }
        if (argc > 3) {
            long double probe = 0;
            if (!parse_number(argv[3], probe)) {
                fail("expression must be a single argument; quote expressions with spaces");
            }
        }
        const std::string expr = argv[2];
        std::vector<long double> sds{1};
        for (int i = 3; i < argc; ++i) {
            const long double sd = parse_sd(argv[i]);
            if (std::find(sds.begin(), sds.end(), sd) == sds.end()) {
                sds.push_back(sd);
            }
        }
        const Mode mode = load_mode();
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
