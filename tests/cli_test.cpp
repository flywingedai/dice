#include "dice/dice.hpp"
#include "test_support.hpp"

#include <sys/wait.h>
#include <unistd.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

std::string g_dice;
fs::path g_config;

class ScopedTempDir {
public:
    explicit ScopedTempDir(const char* prefix) {
        const fs::path pattern =
            fs::temp_directory_path() / (std::string(prefix) + "XXXXXX");
        const std::string pattern_string = pattern.string();
        buffer_.assign(pattern_string.begin(), pattern_string.end());
        buffer_.push_back('\0');
        if (::mkdtemp(buffer_.data()) == nullptr) {
            throw std::runtime_error("mkdtemp failed for cli test temp directory");
        }
        path_ = fs::path(buffer_.data());
    }

    ScopedTempDir(const ScopedTempDir&) = delete;
    ScopedTempDir& operator=(const ScopedTempDir&) = delete;

    ~ScopedTempDir() {
        if (!path_.empty()) {
            std::error_code ec;
            fs::remove_all(path_, ec);
        }
    }

    const fs::path& path() const { return path_; }

private:
    std::vector<char> buffer_;
    fs::path path_;
};

fs::path read_self_executable() {
    std::vector<char> buffer(4096);
    const ssize_t length = ::readlink("/proc/self/exe", buffer.data(), buffer.size() - 1);
    if (length < 0) {
        throw std::runtime_error("readlink(/proc/self/exe) failed");
    }
    if (length >= static_cast<ssize_t>(buffer.size() - 1)) {
        throw std::runtime_error("readlink(/proc/self/exe) path truncated");
    }
    buffer[static_cast<std::size_t>(length)] = '\0';
    return fs::path(buffer.data());
}

void write_text_file(const fs::path& path, const std::string& text) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    if (ec) {
        throw std::runtime_error("could not create directories for " + path.string());
    }
    std::ofstream out(path);
    if (!out) {
        throw std::runtime_error("could not write " + path.string());
    }
    out << text;
}

std::string read_file(const fs::path& path) {
    std::ifstream in(path);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

std::string format_roll_output(const dice::Outcome& outcome) {
    std::ostringstream formatted;
    formatted << "dice";
    for (int face : outcome.dice) {
        formatted << ' ' << face;
    }
    formatted << '\n' << "total " << outcome.total << '\n';
    return formatted.str();
}

std::string library_seeded_roll_int(std::uint64_t seed, const std::string& expr) {
    std::mt19937_64 rng(seed);
    return format_roll_output(dice::bigint::parse(expr).roll(rng));
}

std::string library_seeded_roll_float(std::uint64_t seed, const std::string& expr) {
    std::mt19937_64 rng(seed);
    return format_roll_output(dice::long_double::parse(expr).roll(rng));
}

std::string json_expression(const std::string& json) {
    const std::string key = "\"expression\": \"";
    const auto start = json.find(key);
    if (start == std::string::npos) {
        return {};
    }
    const auto from = start + key.size();
    const auto end = json.find('"', from);
    if (end == std::string::npos) {
        return {};
    }
    return json.substr(from, end - from);
}

int run_dice_env(const std::string& env, const std::string& args, std::string& out,
                 std::string& err) {
    if (g_config.empty()) {
        err = "cli test config directory is not set";
        return -1;
    }
    const fs::path out_path = g_config / "stdout.txt";
    const fs::path err_path = g_config / "stderr.txt";
    const std::string command = env + " \"" + g_dice + "\" " + args + " >\"" + out_path.string() +
                                "\" 2>\"" + err_path.string() + "\"";
    const int status = std::system(command.c_str());
    out = read_file(out_path);
    err = read_file(err_path);
    if (status == -1) {
        return -1;
    }
    return WEXITSTATUS(status);
}

int run_dice(const std::string& args, std::string& out, std::string& err) {
    return run_dice_env("XDG_CONFIG_HOME=\"" + g_config.string() + "\"", args, out, err);
}

bool concurrent_full_invocations_isolated(const fs::path& self_exe, const std::string& dice) {
    try {
        ScopedTempDir sentinel_home("dice-cli-sentinel-home-");
        ScopedTempDir child_a_xdg("dice-cli-conc-a-xdg-");
        ScopedTempDir child_b_xdg("dice-cli-conc-b-xdg-");
        const fs::path sentinel_mode = sentinel_home.path() / ".config" / "dice" / "mode";
        const std::string sentinel_text = "unchanged-external-config-sentinel\n";
        write_text_file(sentinel_mode, sentinel_text);

        const auto spawn = [&](const ScopedTempDir& xdg) -> pid_t {
            const pid_t child = fork();
            if (child != 0) {
                return child;
            }
            if (setenv("HOME", sentinel_home.path().c_str(), 1) != 0) {
                _exit(126);
            }
            if (setenv("XDG_CONFIG_HOME", xdg.path().c_str(), 1) != 0) {
                _exit(126);
            }
            if (setenv("DICE_CLI_TEST_NO_CONCURRENT", "1", 1) != 0) {
                _exit(126);
            }
            execl(self_exe.c_str(), self_exe.filename().c_str(), dice.c_str(),
                  static_cast<char*>(nullptr));
            _exit(127);
        };

        const pid_t first = spawn(child_a_xdg);
        const pid_t second = spawn(child_b_xdg);
        if (first < 0 || second < 0) {
            return false;
        }

        bool ok = true;
        for (const pid_t child : {first, second}) {
            int status = 0;
            if (waitpid(child, &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
                ok = false;
            }
        }

        if (!fs::exists(sentinel_mode) || read_file(sentinel_mode) != sentinel_text) {
            ok = false;
        }
        return ok;
    } catch (const std::exception&) {
        return false;
    }
}

std::string extreme_analyze_sd() {
    const long double half_max = std::numeric_limits<long double>::max() / 2.0L;
    std::ostringstream out;
    out << std::defaultfloat << std::setprecision(std::numeric_limits<long double>::max_digits10)
        << half_max;
    return out.str();
}

bool odds_percents_are_finite(const std::string& json) {
    const std::string key = "\"percent\": ";
    for (std::size_t pos = json.find(key); pos != std::string::npos; pos = json.find(key, pos + 1)) {
        const std::size_t start = pos + key.size();
        const std::size_t end = json.find_first_of(",}\n", start);
        if (end == std::string::npos) {
            return false;
        }
        const std::string token = json.substr(start, end - start);
        if (token.find("nan") != std::string::npos || token.find("inf") != std::string::npos) {
            return false;
        }
        char* parsed_end = nullptr;
        const double value = std::strtod(token.c_str(), &parsed_end);
        if (parsed_end == token.c_str() || !std::isfinite(value)) {
            return false;
        }
    }
    return true;
}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: dice_cli_test <dice-binary>\n";
        return 1;
    }
    g_dice = argv[1];
    try {
        ScopedTempDir config_dir("dice-cli-test-");
        g_config = config_dir.path();

        std::string out;
        std::string err;

        if (std::getenv("DICE_CLI_TEST_NO_CONCURRENT") == nullptr) {
            const fs::path self_exe = read_self_executable();
            expect(concurrent_full_invocations_isolated(self_exe, g_dice),
                   "two concurrent dice_cli_test runs stay isolated");
        }

    expect(run_dice("--version", out, err) == 0 && out == "0.1.2\n", "--version prints 0.1.2");
    expect(run_dice("mode", out, err) == 0 && out == "int\n", "default mode is int");
    expect(run_dice("mode float", out, err) == 0 && out == "float\n", "set float mode");
    expect(run_dice("mode", out, err) == 0 && out == "float\n", "float mode persists");
    expect(run_dice("mode int", out, err) == 0 && out == "int\n", "set int mode");

    expect(run_dice("roll 2d6", out, err) == 0, "roll 2d6 succeeds");
    expect(out.rfind("dice ", 0) == 0, "roll prints dice line");
    expect(out.find("\ntotal ") != std::string::npos, "roll prints total line");

    expect(run_dice("odds 2d6", out, err) == 0, "odds 2d6 succeeds");
    expect(out.find("\"mode\": \"int\"") != std::string::npos, "odds json reports int mode");
    expect(out.find("\"expression\": \"2d6\"") != std::string::npos, "odds json reports expression");
    expect(out.find("\"value\": 2, \"weight\": 1, \"percent\": 2.778") != std::string::npos,
           "2d6 int weight and percent for 2");
    expect(out.find("\"value\": 7, \"weight\": 6, \"percent\": 16.67") != std::string::npos,
           "2d6 int weight and percent for 7");
    expect(out.find("\"total\": 36") != std::string::npos, "2d6 int total mass");
    expect(out.find("\"weight\": \"") == std::string::npos, "int weights are JSON numbers");

    expect(run_dice("mode float", out, err) == 0, "switch to float for odds");
    expect(run_dice("odds 1d6", out, err) == 0, "float odds 1d6 succeeds");
    expect(out.find("\"mode\": \"float\"") != std::string::npos, "odds json reports float mode");
    expect(out.find("\"total\": 100") != std::string::npos, "float odds total is 100");
    expect(out.find("\"value\": 1, \"percent\": 16.67") != std::string::npos,
           "1d6 float percent uses 4 significant figures");
    expect(out.find("\"weight\"") == std::string::npos, "float odds omit raw weights");

    expect(run_dice("mode int", out, err) == 0, "restore int mode for analyze");
    expect(run_dice("analyze 2d6", out, err) == 0, "analyze 2d6 succeeds");
    expect(out.find("\"mode\": \"int\"") != std::string::npos, "analyze json reports int mode");
    expect(out.find("\"expression\": \"2d6\"") != std::string::npos,
           "analyze json reports expression");
    expect(out.find("\"mean\": 7") != std::string::npos, "2d6 analyze mean is 7");
    expect(out.find("\"median\": 7") != std::string::npos, "2d6 analyze median is 7");
    expect(out.find("\"stddev\": 2.415") != std::string::npos, "2d6 analyze stddev uses 4 sig figs");
    expect(out.find("{\"sd\": 1, \"low\": 4.585, \"high\": 9.415, \"percent\": 66.67}") !=
               std::string::npos,
           "analyze 2d6 prints the default 1sd band");
    expect(out.find("\"sd\": 2") == std::string::npos, "default analyze omits extra bands");

    expect(run_dice("analyze 2d6 1 2", out, err) == 0, "analyze 2d6 1 2 succeeds");
    expect(out.find("{\"sd\": 1, \"low\": 4.585, \"high\": 9.415, \"percent\": 66.67}") !=
               std::string::npos,
           "analyze 2d6 1 2 includes 1sd");
    expect(out.find("{\"sd\": 2, \"low\": 2.17, \"high\": 11.83, \"percent\": 94.44}") !=
               std::string::npos,
           "analyze 2d6 1 2 includes 2sd");

    expect(run_dice("analyze 2d6 2", out, err) == 0, "analyze 2d6 2 succeeds");
    expect(out.find("{\"sd\": 1, \"low\": 4.585, \"high\": 9.415, \"percent\": 66.67}") !=
               std::string::npos,
           "analyze 2d6 2 keeps the default 1sd band");
    expect(out.find("{\"sd\": 2, \"low\": 2.17, \"high\": 11.83, \"percent\": 94.44}") !=
               std::string::npos,
           "analyze 2d6 2 adds the 2sd band");
    expect(out.find("\"sd\": 1") < out.find("\"sd\": 2"), "analyze 2d6 2 prints 1sd before 2sd");

    expect(run_dice("analyze 2d6 2 3", out, err) == 0, "analyze 2d6 2 3 succeeds");
    expect(out.find("{\"sd\": 1, \"low\": 4.585, \"high\": 9.415, \"percent\": 66.67}") !=
               std::string::npos,
           "analyze 2d6 2 3 keeps the default 1sd band");
    expect(out.find("{\"sd\": 2, \"low\": 2.17, \"high\": 11.83, \"percent\": 94.44}") !=
               std::string::npos,
           "analyze 2d6 2 3 includes 2sd");
    expect(out.find("{\"sd\": 3, \"low\": -0.2457, \"high\": 14.25, \"percent\": 100}") !=
               std::string::npos,
           "analyze 2d6 2 3 includes 3sd");
    expect(out.find("\"sd\": 1") < out.find("\"sd\": 2") &&
               out.find("\"sd\": 2") < out.find("\"sd\": 3"),
           "analyze 2d6 2 3 prints 1sd, 2sd, then 3sd");

    expect(run_dice("analyze 1d6", out, err) == 0, "analyze 1d6 succeeds");
    expect(out.find("\"median\": 3") != std::string::npos, "1d6 median uses the cumulative 50% rule");

    expect(run_dice("mode float", out, err) == 0, "switch to float for analyze");
    expect(run_dice("analyze 2d6", out, err) == 0, "float analyze 2d6 succeeds");
    expect(out.find("\"mode\": \"float\"") != std::string::npos, "analyze json reports float mode");
    expect(out.find("\"mean\": 7") != std::string::npos, "float 2d6 analyze mean is 7");
    expect(out.find("\"percent\": 66.67") != std::string::npos, "float 2d6 1sd percent");
    expect(run_dice("mode int", out, err) == 0, "restore int mode after analyze");

    expect(run_dice("analyze 2d6 0", out, err) == 1, "zero sd exits 1");
    expect(!err.empty(), "zero sd writes stderr");
    expect(run_dice("analyze 2d6 -1", out, err) == 1, "negative sd exits 1");
    expect(!err.empty(), "negative sd writes stderr");
    expect(run_dice("analyze 2d6 1 nope", out, err) == 1, "non-numeric sd exits 1");
    expect(!err.empty(), "non-numeric sd writes stderr");
    expect(run_dice("analyze 2 d6 3", out, err) == 1, "issue #46 split expression exits 1");
    expect(out.empty(), "issue #46 split expression writes no stdout");
    expect(!err.empty(), "issue #46 split expression writes stderr");
    expect(run_dice("analyze '2d6' 1 2 3", out, err) == 0,
           "issue #46 quoted expression with sd bands succeeds");
    expect(out.find("\"expression\": \"2d6\"") != std::string::npos,
           "issue #46 quoted expression reports 2d6");
    expect(out.find("{\"sd\": 3, \"low\": -0.2457, \"high\": 14.25, \"percent\": 100}") !=
               std::string::npos,
           "issue #46 quoted expression includes 3sd band");
    expect(out.find("\"sd\": 1") < out.find("\"sd\": 2") &&
               out.find("\"sd\": 2") < out.find("\"sd\": 3"),
           "issue #46 quoted expression prints 1sd, 2sd, then 3sd");
    expect(run_dice("analyze", out, err) == 1, "analyze without expression exits 1");
    expect(!err.empty(), "analyze without expression writes stderr");
    expect(run_dice("analyze nope", out, err) == 1, "invalid analyze expression exits 1");
    expect(!err.empty(), "invalid analyze expression writes stderr");

    // Issue #47: extreme sd bands must fail before any JSON is printed.
    {
        const std::string extreme_sd = extreme_analyze_sd();
        expect(run_dice("analyze 2d6 " + extreme_sd, out, err) == 1,
               "issue #47 extreme sd int exits 1");
        expect(out.empty(), "issue #47 extreme sd int writes no stdout");
        expect(!err.empty(), "issue #47 extreme sd int writes stderr");
        expect(out.find("bands") == std::string::npos,
               "issue #47 extreme sd int emits no partial json");
        expect(run_dice("mode float", out, err) == 0, "switch to float for issue #47");
        expect(run_dice("analyze 2d6 " + extreme_sd, out, err) == 1,
               "issue #47 extreme sd float exits 1");
        expect(out.empty(), "issue #47 extreme sd float writes no stdout");
        expect(!err.empty(), "issue #47 extreme sd float writes stderr");
        expect(run_dice("mode int", out, err) == 0, "restore int mode after issue #47");
    }

    expect(run_dice("odds nope", out, err) != 0, "invalid expression fails");
    expect(!err.empty(), "invalid expression writes stderr");
    expect(run_dice("odds '1d6>=9999999999'", out, err) == 1, "overflowing integer exits 1");
    expect(!err.empty(), "overflowing integer writes stderr");
    expect(run_dice("odds '1d1!>=1'", out, err) == 1, "always-true explode odds exits 1");
    expect(!err.empty(), "always-true explode odds writes stderr");
    expect(run_dice("roll '1d1!>=1'", out, err) == 1, "always-true explode roll exits 1");
    expect(!err.empty(), "always-true explode roll writes stderr");
    expect(run_dice("odds '(1d6!==6)!<=1000'", out, err) == 0,
           "issue #45 nested unlimited explode odds succeeds");
    expect(out.find("\"complete\": false") != std::string::npos,
           "issue #45 nested explode odds reports incomplete");
    expect(run_dice("analyze '(1d6!==6)!<=1000'", out, err) == 0,
           "issue #45 nested explode analyze succeeds");
    expect(out.find("\"complete\": false") != std::string::npos,
           "issue #45 nested explode analyze reports incomplete");
    expect(run_dice("odds 2d6", out, err) == 0 && out.find("\"complete\": true") != std::string::npos,
           "odds json reports complete for finite tables");
    expect(run_dice("odds '1d1!3>=1'", out, err) == 0, "finite always-true explode odds succeeds");
    expect(out.find("\"value\": 4") != std::string::npos, "finite always-true explode totals 4");

    expect(run_dice("odds 2d6", out, err) == 0, "tabletop odds 2d6 succeeds");
    expect(run_dice("odds 4d6kh3", out, err) == 0, "tabletop odds 4d6kh3 succeeds");
    expect(run_dice("odds 2d20kh1", out, err) == 0, "tabletop odds 2d20kh1 succeeds");
    expect(run_dice("odds '1d6!>=6'", out, err) == 0, "tabletop odds 1d6!>=6 succeeds");
    expect(run_dice("odds '(1d6)!==6'", out, err) == 0, "unlimited explode on equals succeeds");
    expect(out.find("\"expression\": \"1d6!==6\"") != std::string::npos,
           "odds json reports unlimited explode on equals");
    expect(out.find("\"value\": 6,") == std::string::npos, "unlimited explode on 6 replaces 6");
    expect(run_dice("odds '1d6!==6'", out, err) == 0, "unparenthesized unlimited explode on equals succeeds");
    expect(out.find("\"expression\": \"1d6!==6\"") != std::string::npos,
           "unparenthesized unlimited explode on equals keeps the same save form");
    expect(run_dice("odds '(1d6)!3==6'", out, err) == 0, "bounded explode on equals succeeds");
    expect(out.find("\"expression\": \"1d6!3==6\"") != std::string::npos,
           "odds json reports bounded explode on equals");
    expect(run_dice("odds '1d6!=6'", out, err) == 0, "odds 1d6!=6 succeeds");
    expect(out.find("\"expression\": \"1d6!=6\"") != std::string::npos,
           "odds json reports not-equal condition");
    expect(out.find("\"value\": 0, \"weight\": 1") != std::string::npos,
           "1d6!=6 counts the equal miss");
    expect(out.find("\"value\": 1, \"weight\": 5") != std::string::npos,
           "1d6!=6 counts the not-equal hits");
    expect(out.find("\"value\": 2,") == std::string::npos, "1d6!=6 is a 0/1 check");

    expect(run_dice("mode int", out, err) == 0, "restore int mode for multiply odds");
    expect(run_dice("odds '2d6*3'", out, err) == 0, "odds 2d6*3 succeeds");
    expect(out.find("\"expression\": \"2d6*3\"") != std::string::npos, "odds json reports 2d6*3");
    expect(out.find("\"value\": 6, \"weight\": 1") != std::string::npos, "2d6*3 includes 6");
    expect(out.find("\"value\": 36, \"weight\": 1") != std::string::npos, "2d6*3 includes 36");
    expect(out.find("\"value\": 7,") == std::string::npos, "2d6*3 omits unscaled 7");
    expect(run_dice("odds '(1d6+1d8)*2'", out, err) == 0, "odds grouped multiply succeeds");
    expect(out.find("\"expression\": \"(1d6+1d8)*2\"") != std::string::npos,
           "odds json reports grouped multiply");
    expect(run_dice("odds '2d6*3+1'", out, err) == 0, "odds 2d6*3+1 succeeds");
    expect(out.find("\"expression\": \"2d6*3+1\"") != std::string::npos, "odds json reports 2d6*3+1");
    expect(out.find("\"value\": 7, \"weight\": 1") != std::string::npos, "2d6*3+1 includes 7");
    expect(run_dice("odds '2d6*3>=20'", out, err) == 0, "odds 2d6*3>=20 succeeds");
    expect(out.find("\"expression\": \"(2d6*3)>=20\"") != std::string::npos,
           "odds json reports multiplied condition");
    expect(out.find("\"value\": 0, \"weight\": 15") != std::string::npos,
           "2d6*3>=20 counts scaled misses");
    expect(out.find("\"value\": 1, \"weight\": 21") != std::string::npos,
           "2d6*3>=20 counts scaled hits");
    expect(run_dice("odds '3d6>=10'", out, err) == 0, "odds 3d6>=10 still succeeds");
    expect(out.find("\"value\": 0,") != std::string::npos, "3d6>=10 still conditions the sum");
    expect(run_dice("odds '1d20+5>=13'", out, err) == 0, "odds 1d20+5>=13 succeeds");
    expect(out.find("\"expression\": \"(1d20+5)>=13\"") != std::string::npos,
           "odds json reports additive condition");
    expect(out.find("\"value\": 0, \"weight\": 7") != std::string::npos,
           "1d20+5>=13 counts misses of the sum");
    expect(out.find("\"value\": 1, \"weight\": 13") != std::string::npos,
           "1d20+5>=13 counts hits of the sum");
    expect(out.find("\"value\": 6,") == std::string::npos, "1d20+5>=13 is a 0/1 check");
    expect(run_dice("odds '(1d20+5)>=13'", out, err) == 0, "odds parenthesized additive condition succeeds");
    expect(out.find("\"expression\": \"(1d20+5)>=13\"") != std::string::npos,
           "parenthesized additive condition keeps the same save form");
    expect(run_dice("odds '2d6-1>=10'", out, err) == 0, "odds 2d6-1>=10 succeeds");
    expect(out.find("\"expression\": \"(2d6-1)>=10\"") != std::string::npos,
           "odds json reports subtracted condition");
    expect(out.find("\"value\": 0, \"weight\": 33") != std::string::npos,
           "2d6-1>=10 counts misses of the subtracted total");
    expect(out.find("\"value\": 1, \"weight\": 3") != std::string::npos,
           "2d6-1>=10 counts hits of the subtracted total");
    expect(run_dice("odds '1d6+2-1>=6'", out, err) == 0, "odds mixed add-subtract condition succeeds");
    expect(out.find("\"expression\": \"((1d6+2)-1)>=6\"") != std::string::npos,
           "odds json reports mixed additive condition");
    expect(out.find("\"value\": 0, \"weight\": 4") != std::string::npos,
           "1d6+2-1>=6 counts misses of the mixed total");
    expect(out.find("\"value\": 1, \"weight\": 2") != std::string::npos,
           "1d6+2-1>=6 counts hits of the mixed total");
    expect(run_dice("odds '(1d6>=4)+1'", out, err) == 0, "odds conditioned summand plus one succeeds");
    expect(json_expression(out) == "(1d6>=4)+1", "odds json reports parenthesized conditioned summand");
    expect(out.find("\"value\": 1, \"weight\": 1") != std::string::npos,
           "(1d6>=4)+1 includes 1");
    expect(out.find("\"value\": 2, \"weight\": 1") != std::string::npos,
           "(1d6>=4)+1 includes 2");
    expect(run_dice("odds '" + json_expression(out) + "'", out, err) == 0 &&
               json_expression(out) == "(1d6>=4)+1",
           "saved (1d6>=4)+1 re-parses as itself");
    expect(run_dice("odds '1d6+(1d6>=4)'", out, err) == 0, "odds die plus conditioned summand succeeds");
    expect(json_expression(out) == "1d6+(1d6>=4)",
           "odds json reports die plus parenthesized condition");
    expect(out.find("\"value\": 1, \"weight\": 1") != std::string::npos,
           "1d6+(1d6>=4) includes 1");
    expect(out.find("\"value\": 7, \"weight\": 1") != std::string::npos,
           "1d6+(1d6>=4) includes 7");
    expect(out.find("\"value\": 0,") == std::string::npos, "1d6+(1d6>=4) keeps the 1..7 distribution");
    expect(run_dice("odds '" + json_expression(out) + "'", out, err) == 0 &&
               json_expression(out) == "1d6+(1d6>=4)" &&
               out.find("\"value\": 1, \"weight\": 1") != std::string::npos &&
               out.find("\"value\": 7, \"weight\": 1") != std::string::npos &&
               out.find("\"value\": 0,") == std::string::npos,
           "saved 1d6+(1d6>=4) re-parses as itself with the 1..7 distribution");
    expect(run_dice("odds '1d6>=4+1'", out, err) == 1, "unparenthesized comparison then add exits 1");
    expect(!err.empty(), "unparenthesized comparison then add writes stderr");
    expect(run_dice("odds '1d6[3,5]'", out, err) == 0, "odds 1d6[3,5] succeeds");
    expect(out.find("\"expression\": \"1d6[3,5]\"") != std::string::npos,
           "odds json reports range condition");
    expect(out.find("\"value\": 0, \"weight\": 3") != std::string::npos,
           "1d6[3,5] counts misses");
    expect(out.find("\"value\": 1, \"weight\": 3") != std::string::npos,
           "1d6[3,5] counts hits");
    expect(out.find("\"value\": 2,") == std::string::npos, "1d6[3,5] is a 0/1 check");
    expect(run_dice("odds '2d6[8,10]'", out, err) == 0, "odds 2d6[8,10] succeeds");
    expect(out.find("\"expression\": \"2d6[8,10]\"") != std::string::npos,
           "odds json reports summed range condition");
    expect(run_dice("odds '3(1d6[4,6])'", out, err) == 0, "odds 3(1d6[4,6]) succeeds");
    expect(out.find("\"expression\": \"3(1d6[4,6])\"") != std::string::npos,
           "odds json reports range success count");
    expect(run_dice("odds '1d20+5[13,18]'", out, err) == 0, "odds additive range succeeds");
    expect(out.find("\"expression\": \"(1d20+5)[13,18]\"") != std::string::npos,
           "odds json reports additive range");
    expect(run_dice("odds '1d6[5,3]'", out, err) == 1, "reversed range condition exits 1");
    expect(!err.empty(), "reversed range condition writes stderr");
    expect(run_dice("odds '4d6k2-4'", out, err) == 0, "odds 4d6k2-4 succeeds");
    expect(out.find("\"expression\": \"4d6k2,3,4\"") != std::string::npos,
           "odds json reports keep rank span as a list");
    expect(out.find("\"value\": 3,") != std::string::npos, "4d6k2-4 includes 3");
    expect(out.find("\"value\": -3,") == std::string::npos, "4d6k2-4 is not keep then subtract");
    expect(run_dice("odds '4d6k2,3,4'", out, err) == 0, "odds 4d6k2,3,4 succeeds");
    expect(out.find("\"expression\": \"4d6k2,3,4\"") != std::string::npos,
           "keep rank list still saves as a list");
    expect(run_dice("odds '4d6kh2-4'", out, err) == 0, "odds 4d6kh2-4 succeeds");
    expect(out.find("\"expression\": \"4d6k2,3,4\"") != std::string::npos,
           "4d6kh2-4 saves as the high rank list");
    expect(run_dice("odds '4d6kl2-4'", out, err) == 0, "odds 4d6kl2-4 succeeds");
    expect(out.find("\"expression\": \"4d6kl2,3,4\"") != std::string::npos,
           "4d6kl2-4 saves as the low rank list");
    expect(run_dice("odds '(4d6k2)-4'", out, err) == 0, "odds (4d6k2)-4 succeeds");
    expect(out.find("\"expression\": \"(4d6k2)-4\"") != std::string::npos,
           "keep then subtract saves with parentheses");
    expect(out.find("\"value\": -3,") != std::string::npos, "(4d6k2)-4 still subtracts");
    expect(run_dice("odds '4d6k4-2'", out, err) == 1, "reversed keep rank span exits 1");
    expect(!err.empty(), "reversed keep rank span writes stderr");
    expect(run_dice("odds '1d6+1d6>=4'", out, err) == 0, "odds sum then comparison succeeds");
    expect(out.find("\"expression\": \"(1d6+1d6)>=4\"") != std::string::npos,
           "odds json reports sum then comparison");
    expect(out.find("\"value\": 0, \"weight\": 3") != std::string::npos,
           "1d6+1d6>=4 counts misses of the sum");
    expect(out.find("\"value\": 1, \"weight\": 33") != std::string::npos,
           "1d6+1d6>=4 counts hits of the sum");
    expect(out.find("\"value\": 2,") == std::string::npos, "1d6+1d6>=4 is a 0/1 check");
    expect(run_dice("odds 'd6-2*3'", out, err) == 0, "odds d6-2*3 succeeds");
    expect(out.find("\"expression\": \"1d6-2*3\"") != std::string::npos,
           "d6-2*3 binds multiply before subtraction");
    expect(run_dice("odds '(d6>=4)*2'", out, err) == 0, "odds conditioned scale succeeds");
    expect(out.find("\"expression\": \"(1d6>=4)*2\"") != std::string::npos,
           "conditioned scale saves with parentheses");
    expect(run_dice("odds '(1d6>=4)*2'", out, err) == 0 && json_expression(out) == "(1d6>=4)*2",
           "conditioned scale re-parses from saved form");
    expect(run_dice("odds 'd6*(0)'", out, err) == 0, "d6*(0) succeeds");
    expect(out.find("\"total\": 6") != std::string::npos, "d6*(0) keeps full die mass");
    expect(run_dice("odds '0*d6'", out, err) == 0, "0*d6 succeeds");
    expect(out.find("\"total\": 6") != std::string::npos, "0*d6 keeps full die mass");
    expect(run_dice("odds '1d6*0'", out, err) == 0 && out.find("\"total\": 6") != std::string::npos,
           "scaled d6*0 matches expression zero weight");
    expect(run_dice("odds '" + json_expression(out) + "'", out, err) == 0 &&
               out.find("\"total\": 6") != std::string::npos,
           "saved d6*0 re-parses with full zero weight");
    expect(run_dice("odds '2147483647*(d2*(0))'", out, err) == 0,
           "grouped zero product odds succeeds");
    expect(run_dice("odds '0*(2147483647*d2)'", out, err) == 1,
           "zero times overflowing inner product exits 1");
    expect(run_dice("odds '2147483647*(d2*(0))'", out, err) == 0,
           "grouped zero product saves with grouping");
    expect(json_expression(out) == "2147483647*(1d2*0)",
           "grouped zero product expression");
    expect(run_dice("odds '" + json_expression(out) + "'", out, err) == 0 &&
               json_expression(out) == "2147483647*(1d2*0)",
           "grouped zero product re-parses from saved form");
    expect(run_dice("odds '2d6*3!>=20'", out, err) == 0, "odds explode after scale succeeds");
    expect(out.find("\"expression\": \"(2d6*3)!>=20\"") != std::string::npos,
           "explode after scale keeps parentheses");
    expect(run_dice("odds '1d46*1d46'", out, err) == 0, "d46 product odds succeeds");
    expect(out.find("\"total\": 2116") != std::string::npos, "d46*d46 total weight is 2116");
    expect(run_dice("odds '1d100*1d100'", out, err) == 1, "oversized distinct product exits 1");
    expect(!err.empty(), "oversized distinct product writes stderr");
    expect(run_dice("odds '-1-1073741824*-2'", out, err) == 0,
           "widened constant subtraction succeeds");
    expect(out.find("\"value\": 2147483647, \"weight\": 1") != std::string::npos,
           "widened subtraction reaches INT_MAX");
    expect(run_dice("odds '0-1073741824*-2'", out, err) == 1, "overflowing subtraction exits 1");
    expect(run_dice("odds '0--2147483648'", out, err) == 1, "INT_MIN subtrahend overflow exits 1");
    expect(run_dice("odds 'd{-1:1}--2147483648'", out, err) == 0,
           "die minus INT_MIN succeeds");
    expect(out.find("\"value\": 2147483647, \"weight\": 1") != std::string::npos,
           "d{-1:1}--2147483648 reaches INT_MAX");
    expect(run_dice("odds 'd{2147483647:1}--1'", out, err) == 1,
           "overflowing die subtraction exits 1");
    expect(run_dice("roll 'd{2147483647:1}--1'", out, err) == 1,
           "overflowing die subtraction roll exits 1");
    expect(run_dice("odds '2147483646+1'", out, err) == 0,
           "in-range sum at INT_MAX succeeds");
    expect(out.find("\"value\": 2147483647, \"weight\": 1") != std::string::npos,
           "2147483646+1 reaches INT_MAX");
    expect(run_dice("odds '2147483647+1'", out, err) == 1, "overflowing sum odds exits 1");
    expect(!err.empty(), "overflowing sum odds writes stderr");
    expect(run_dice("roll '2147483647+1'", out, err) == 1, "overflowing sum roll exits 1");
    expect(!err.empty(), "overflowing sum roll writes stderr");
    expect(run_dice("odds '-2147483648+-1'", out, err) == 1,
           "INT_MIN addition underflow odds exits 1");
    expect(run_dice("odds '2d{2147483647:1}'", out, err) == 1,
           "repeat sum overflow odds exits 1");
    expect(run_dice("roll '2d{2147483647:1}'", out, err) == 1,
           "repeat sum overflow roll exits 1");
    expect(run_dice("odds '(d6>=4)-d2'", out, err) == 0 && json_expression(out) == "(1d6>=4)-1d2",
           "condition minus die saves grouped");
    expect(run_dice("odds 'd6+(d4-d2)'", out, err) == 0 &&
               json_expression(out) == "1d6+(1d4-1d2)",
           "subtract summand saves grouped");
    expect(run_dice("odds '1d6+((4d6k2)-4)'", out, err) == 0 &&
               json_expression(out) == "1d6+((4d6k2)-4)",
           "keep subtract summand saves grouped");
    expect(run_dice("odds '(d6+4d6k2)-d4'", out, err) == 0 &&
               json_expression(out) == "(1d6+4d6k2)-1d4",
           "sum minus die after keep disambiguation");
    expect(run_dice("odds '(d6-4d6k2)-d4'", out, err) == 0 &&
               json_expression(out) == "(1d6-(4d6k2))-1d4",
           "subtract with trailing keep on right saves grouped");
    expect(run_dice("odds '" + json_expression(out) + "'", out, err) == 0,
           "trailing-right keep subtract re-parses");
    expect(run_dice("odds '4d6k2+-4'", out, err) == 0 && json_expression(out) == "(4d6k2)+-4",
           "keep plus negative constant saves explicitly");
    expect(run_dice("odds '" + json_expression(out) + "'", out, err) == 0,
           "keep plus negative constant re-parses");
    expect(run_dice("odds 'd6-d4'", out, err) == 0, "odds d6-d4 succeeds");
    expect(out.find("\"expression\": \"1d6-1d4\"") != std::string::npos,
           "odds json reports expression subtract");
    expect(out.find("\"total\": 24") != std::string::npos, "d6-d4 total weight is 24");
    expect(out.find("\"value\": 0, \"weight\": 4") != std::string::npos, "d6-d4 weight at 0 is 4");
    expect(out.find("\"value\": -3, \"weight\": 1") != std::string::npos, "d6-d4 weight at -3 is 1");
    expect(out.find("\"value\": 5, \"weight\": 1") != std::string::npos, "d6-d4 weight at 5 is 1");
    expect(run_dice("odds 'd6-(d4-d2)'", out, err) == 0,
           "odds grouped subtraction succeeds");
    expect(out.find("\"expression\": \"1d6-(1d4-1d2)\"") != std::string::npos,
           "odds json reports grouped subtraction");
    expect(run_dice("odds '" + json_expression(out) + "'", out, err) == 0 &&
               json_expression(out) == "1d6-(1d4-1d2)",
           "grouped subtraction re-parses from saved form");
    expect(run_dice("odds '(4d6k2)-d4'", out, err) == 0, "odds keep then subtract die succeeds");
    expect(out.find("\"expression\": \"(4d6k2)-1d4\"") != std::string::npos,
           "keep then subtract die saves with parentheses");
    expect(run_dice("odds 'd6-2*d4'", out, err) == 0, "odds d6-2*d4 succeeds");
    expect(out.find("\"expression\": \"1d6-2*1d4\"") != std::string::npos,
           "d6-2*d4 binds multiply before subtraction");
    expect(run_dice("analyze 'd6-d4'", out, err) == 0, "analyze d6-d4 succeeds");
    expect(out.find("\"expression\": \"1d6-1d4\"") != std::string::npos,
           "analyze json reports expression subtract");
    expect(out.find("\"mean\": 1,") != std::string::npos, "d6-d4 analyze mean is 1");
    expect(run_dice("roll 'd6-d4'", out, err) == 0, "roll d6-d4 succeeds");
    expect(out.rfind("dice ", 0) == 0, "expression subtract roll prints faces");
    expect(out.find("\ntotal ") != std::string::npos, "expression subtract roll prints total");
    expect(run_dice("odds 'd6*d4'", out, err) == 0, "odds d6*d4 succeeds");
    expect(out.find("\"expression\": \"1d6*1d4\"") != std::string::npos,
           "odds json reports expression multiply");
    expect(out.find("\"total\": 24") != std::string::npos, "d6*d4 total weight is 24");
    expect(out.find("\"value\": 6, \"weight\": 3") != std::string::npos, "d6*d4 weight at 6 is 3");
    expect(out.find("\"value\": 24, \"weight\": 1") != std::string::npos, "d6*d4 weight at 24 is 1");
    expect(run_dice("odds '(2d12+3)*d4'", out, err) == 0, "odds grouped expression multiply succeeds");
    expect(out.find("\"expression\": \"(2d12+3)*1d4\"") != std::string::npos,
           "odds json reports grouped expression multiply");
    expect(run_dice("analyze 'd6*d4'", out, err) == 0, "analyze d6*d4 succeeds");
    expect(out.find("\"expression\": \"1d6*1d4\"") != std::string::npos,
           "analyze json reports expression multiply");
    expect(out.find("\"mean\": 8.75") != std::string::npos, "d6*d4 analyze mean is 8.75");
    expect(run_dice("roll 'd6*d4'", out, err) == 0, "roll d6*d4 succeeds");
    expect(out.rfind("dice ", 0) == 0, "expression multiply roll prints faces");
    expect(out.find("\ntotal ") != std::string::npos, "expression multiply roll prints total");
    expect(run_dice("roll '2d6*3'", out, err) == 0, "roll 2d6*3 succeeds");
    expect(out.rfind("dice ", 0) == 0, "multiplied roll prints original faces");
    expect(out.find("\ntotal ") != std::string::npos, "multiplied roll prints total");
    expect(run_dice("odds 'd6/d4'", out, err) == 0, "odds d6/d4 succeeds");
    expect(out.find("\"expression\": \"1d6/1d4\"") != std::string::npos,
           "odds json reports expression divide");
    expect(out.find("\"total\": 24") != std::string::npos, "d6/d4 total weight is 24");
    expect(out.find("\"value\": 0, \"weight\": 6") != std::string::npos, "d6/d4 weight at 0 is 6");
    expect(run_dice("odds '-5/2'", out, err) == 0, "odds -5/2 floor succeeds");
    expect(out.find("\"value\": -3, \"weight\": 1") != std::string::npos, "-5/2 floors to -3");
    expect(run_dice("odds '-5/^2'", out, err) == 0, "odds -5/^2 ceiling succeeds");
    expect(out.find("\"value\": -2, \"weight\": 1") != std::string::npos, "-5/^2 ceilings to -2");
    expect(run_dice("odds '5/~2'", out, err) == 0, "odds 5/~2 nearest succeeds");
    expect(out.find("\"value\": 3, \"weight\": 1") != std::string::npos, "5/~2 rounds to 3");
    expect(run_dice("odds '12/5*2'", out, err) == 0, "odds 12/5*2 succeeds");
    expect(out.find("\"value\": 4, \"weight\": 1") != std::string::npos, "12/5*2 is 4");
    expect(run_dice("odds '(2d12+3)/d4'", out, err) == 0, "odds grouped expression divide succeeds");
    expect(out.find("\"expression\": \"(2d12+3)/1d4\"") != std::string::npos,
           "odds json reports grouped expression divide");
    expect(run_dice("odds 'd6-d4/d8'", out, err) == 0, "odds d6-d4/d8 succeeds");
    expect(out.find("\"expression\": \"1d6-1d4/1d8\"") != std::string::npos,
           "d6-d4/d8 binds division before subtraction");
    expect(run_dice("odds '2d6*3/2!>=20'", out, err) == 0, "odds divide after scale explode succeeds");
    expect(out.find("\"expression\": \"((2d6*3)/2)!>=20\"") != std::string::npos,
           "divide after scaled explode keeps parentheses");
    expect(run_dice("odds 'd6/0'", out, err) == 1, "divide by zero exits 1");
    expect(!err.empty(), "divide by zero writes stderr");
    expect(run_dice("odds 'd6/(d4-1)'", out, err) == 1, "possible zero divisor exits 1");
    expect(run_dice("roll 'd6/(d4-1)'", out, err) == 1, "possible zero divisor roll exits 1");
    expect(run_dice("odds 'd6/(d6>=4)'", out, err) == 1, "condition divisor with zero exits 1");
    expect(run_dice("roll 'd6/(d6>=4)'", out, err) == 1, "condition divisor roll exits before rng");
    expect(run_dice("odds 'd6/(d6/d4)'", out, err) == 1, "nested division divisor with zero exits 1");
    expect(run_dice("odds 'd6/(d6+-6)'", out, err) == 1, "summed divisor with zero exits 1");
    expect(run_dice("odds 'd6/(d1000!==1000-1001)'", out, err) == 1,
           "truncated explode divisor exits 1");
    expect(run_dice("odds 'd6/(d1000!==1000-3001)'", out, err) == 1,
           "truncated explode divisor exits 1");
    expect(!err.empty(), "truncated explode divisor writes stderr");
    expect(run_dice("odds 'd6/(d4+1)'", out, err) == 0, "nonzero composed divisor succeeds");
    expect(run_dice("odds 'd6/(d4>=1)'", out, err) == 0, "always-true condition divisor succeeds");
    expect(run_dice("odds 'd6/(d6!==6)'", out, err) == 0, "positive unlimited explode divisor succeeds");
    expect(run_dice("odds 'd6/(d4-4)'", out, err) == 1, "composed divisor with literal zero exits 1");
    expect(run_dice("odds '1d{1:1,2147483647:1}!==2147483647'", out, err) == 1,
           "weighted explode overflow exits 1");
    expect(!err.empty(), "weighted explode overflow writes stderr");
    expect(run_dice("odds 'd6/(d4-3)'", out, err) == 1, "subtracted divisor that can be zero exits 1");
    expect(run_dice("mode float", out, err) == 0, "switch float mode for divisor validation");
    expect(run_dice("odds 'd6/(d1000!==1000-3001)'", out, err) == 1,
           "float mode also rejects unvalidated explode divisor");
    expect(run_dice("mode int", out, err) == 0, "restore int mode after float divisor test");
    expect(run_dice("analyze 'd6/d4'", out, err) == 0, "analyze d6/d4 succeeds");
    expect(out.find("\"expression\": \"1d6/1d4\"") != std::string::npos,
           "analyze json reports expression divide");
    expect(run_dice("roll 'd6/d4'", out, err) == 0, "roll d6/d4 succeeds");
    expect(out.rfind("dice ", 0) == 0, "expression divide roll prints faces");
    expect(out.find("\ntotal ") != std::string::npos, "expression divide roll prints total");
    expect(run_dice("odds 'd{1:1,6:2}'", out, err) == 0, "odds weighted die succeeds");
    expect(out.find("\"expression\": \"1d{1:1,6:2}\"") != std::string::npos,
           "odds json reports weighted die");
    expect(out.find("\"value\": 1, \"weight\": 1") != std::string::npos, "weighted die weight for 1");
    expect(out.find("\"value\": 6, \"weight\": 2") != std::string::npos, "weighted die weight for 6");
    expect(out.find("\"total\": 3") != std::string::npos, "weighted die total mass");
    expect(run_dice("odds '3d{1:1,6:2}'", out, err) == 0, "odds 3 weighted dice succeeds");
    expect(out.find("\"expression\": \"3d{1:1,6:2}\"") != std::string::npos,
           "odds json reports 3 weighted dice");
    expect(out.find("\"value\": 3, \"weight\": 1") != std::string::npos, "3 weighted dice include 3");
    expect(out.find("\"value\": 18, \"weight\": 8") != std::string::npos,
           "3 weighted dice include 18");
    expect(out.find("\"total\": 27") != std::string::npos, "3 weighted dice total mass");
    expect(run_dice("odds 'd{1:1,6:2}>=6'", out, err) == 0, "odds weighted condition succeeds");
    expect(out.find("\"value\": 1, \"weight\": 2") != std::string::npos,
           "weighted condition counts hits");
    expect(run_dice("odds '2d{1:1,6:2}kh1'", out, err) == 0, "odds weighted keep succeeds");
    expect(run_dice("roll 'd{1:1,6:2}'", out, err) == 0, "roll weighted die succeeds");
    expect(out.rfind("dice ", 0) == 0, "weighted roll prints dice line");
    expect(out.find("\ntotal ") != std::string::npos, "weighted roll prints total");
    expect(run_dice("odds 'd{1:0}'", out, err) == 1, "zero weight exits 1");
    expect(!err.empty(), "zero weight writes stderr");
    expect(run_dice("odds 'd{}'", out, err) == 1, "empty weighted die exits 1");
    expect(!err.empty(), "empty weighted die writes stderr");

    expect(run_dice("odds '2d6*2147483648'", out, err) == 1, "overflowing multiplier exits 1");
    expect(!err.empty(), "overflowing multiplier writes stderr");
    expect(run_dice("odds '2000000000*2'", out, err) == 1, "scaled total overflow exits 1");
    expect(!err.empty(), "scaled total overflow writes stderr");

    expect(run_dice("odds d2147483647", out, err) == 1, "INT_MAX sides odds exits 1");
    expect(!err.empty(), "INT_MAX sides writes stderr");
    expect(run_dice("odds d100000", out, err) == 1, "huge sides odds exits 1");
    expect(!err.empty(), "huge sides writes stderr");
    expect(run_dice("odds 11d6kh1", out, err) == 1, "keep times above limit exits 1");
    expect(!err.empty(), "keep times above limit writes stderr");
    expect(run_dice("odds '1d6!500>=6'", out, err) == 1, "explode max 500 exits 1");
    expect(!err.empty(), "explode max 500 writes stderr");
    expect(run_dice("mode maybe", out, err) != 0, "invalid mode fails");

    expect(run_dice_env("env -u HOME -u XDG_CONFIG_HOME", "odds 1d6", out, err) == 0,
           "odds without HOME succeeds");
    expect(out.find("\"mode\": \"int\"") != std::string::npos, "odds without HOME uses int mode");
    expect(run_dice_env("env -u HOME -u XDG_CONFIG_HOME", "roll 1d6", out, err) == 0,
           "roll without HOME succeeds");
    expect(out.rfind("dice ", 0) == 0, "roll without HOME prints dice line");

    // Issue #44 repro: analyze '100(4d6>=14)' printed -nan mean/stddev.
    expect(run_dice("analyze '100(4d6>=14)'", out, err) == 0, "issue #44 huge pool analyze succeeds");
    expect(out.find("-nan") == std::string::npos && out.find("\"mean\": nan") == std::string::npos,
           "issue #44 huge pool analyze mean is finite");
    expect(out.find("\"stddev\": -nan") == std::string::npos,
           "issue #44 huge pool analyze stddev is finite");
    expect(out.find("\"median\": 56") != std::string::npos,
           "issue #44 huge pool analyze median uses exact mass");

    // Issue #44 repro: skewed near-tie median was 0 instead of 1.
    expect(run_dice("analyze '((4d{0:2147483647,1:1}==4)+d2)>=2'", out, err) == 0,
           "issue #44 skewed near-tie analyze succeeds");
    expect(out.find("\"median\": 1") != std::string::npos,
           "issue #44 skewed near-tie analyze median is 1");

    expect(run_dice("odds '100(4d6>=14)'", out, err) == 0, "issue #44 huge pool odds succeeds");
    expect(odds_percents_are_finite(out), "huge pool odds percents are finite decimals");

    // Issue #51: per-command --mode overrides saved mode without writing config.
    {
        const fs::path mode_path = g_config / "dice" / "mode";
        write_text_file(mode_path, "float\n");
        expect(read_file(mode_path) == "float\n", "issue #51 setup saved float mode");

        expect(run_dice("odds --mode int 2d6", out, err) == 0,
               "issue #51 --mode int overrides saved float");
        expect(out.find("\"mode\": \"int\"") != std::string::npos,
               "issue #51 overridden odds json reports int");
        expect(out.find("\"total\": 36") != std::string::npos, "issue #51 int odds total mass");
        expect(read_file(mode_path) == "float\n", "issue #51 success leaves saved float mode");

        expect(run_dice("odds --mode float 1d6", out, err) == 0,
               "issue #51 explicit float with saved float");
        expect(out.find("\"mode\": \"float\"") != std::string::npos,
               "issue #51 odds json reports explicit float");
        expect(read_file(mode_path) == "float\n",
               "issue #51 explicit float leaves saved mode unchanged");

        write_text_file(mode_path, "maybe\n");
        expect(run_dice("odds --mode int 1d6", out, err) == 0,
               "issue #51 --mode int bypasses invalid saved config");
        expect(out.find("\"mode\": \"int\"") != std::string::npos,
               "issue #51 invalid saved config still honors override");
        expect(read_file(mode_path) == "maybe\n",
               "issue #51 override does not repair invalid saved config");

        expect(run_dice("odds --mode int --mode float 1d6", out, err) == 1,
               "issue #51 duplicate --mode exits 1");
        expect(!err.empty(), "issue #51 duplicate --mode writes stderr");
        expect(read_file(mode_path) == "maybe\n",
               "issue #51 duplicate --mode leaves saved config unchanged");

        expect(run_dice("odds --mode", out, err) == 1, "issue #51 bare --mode exits 1");
        expect(!err.empty(), "issue #51 bare --mode writes stderr");
        expect(read_file(mode_path) == "maybe\n",
               "issue #51 bare --mode leaves saved config unchanged");

        expect(run_dice("odds --mode bogus 1d6", out, err) == 1,
               "issue #51 invalid --mode value exits 1");
        expect(!err.empty(), "issue #51 invalid --mode value writes stderr");
        expect(read_file(mode_path) == "maybe\n",
               "issue #51 invalid --mode leaves saved config unchanged");

        expect(run_dice("odds 1d6 --mode int", out, err) == 1,
               "issue #51 trailing --mode exits 1");
        expect(!err.empty(), "issue #51 trailing --mode writes stderr");
        expect(read_file(mode_path) == "maybe\n",
               "issue #51 trailing --mode leaves saved config unchanged");

        expect(run_dice("odds --mode int 2 d6", out, err) == 0,
               "issue #51 spaced expression after --mode succeeds");
        expect(out.find("\"expression\": \"2 d6\"") != std::string::npos ||
                   out.find("\"expression\": \"2d6\"") != std::string::npos,
               "issue #51 spaced expression is preserved in json");
        expect(run_dice("odds --mode int '4d6k2+-4'", out, err) == 0,
               "issue #51 negative literal with --mode succeeds");
        expect(out.find("\"expression\": \"(4d6k2)+-4\"") != std::string::npos,
               "issue #51 negative literal expression preserved");

        expect(run_dice("roll --mode int 1d6", out, err) == 0,
               "issue #51 roll --mode int succeeds");
        expect(read_file(mode_path) == "maybe\n", "issue #51 roll leaves saved config unchanged");

        expect(run_dice("analyze --mode int '2d6' 2", out, err) == 0,
               "issue #51 analyze --mode quoted expression succeeds");
        expect(out.find("\"mode\": \"int\"") != std::string::npos,
               "issue #51 analyze override reports int mode");
        expect(out.find("{\"sd\": 2,") != std::string::npos,
               "issue #51 analyze --mode still accepts sd bands");
        expect(read_file(mode_path) == "maybe\n",
               "issue #51 analyze leaves saved config unchanged");

        expect(run_dice("analyze --mode int 2 d6 3", out, err) == 1,
               "issue #51 analyze split expression after --mode exits 1");
        expect(out.empty(), "issue #51 analyze split expression writes no stdout");
        expect(!err.empty(), "issue #51 analyze split expression writes stderr");

        expect(run_dice("analyze 2d6 --mode int", out, err) == 1,
               "issue #51 analyze trailing --mode exits 1");
        expect(!err.empty(), "issue #51 analyze trailing --mode writes stderr");

        write_text_file(mode_path, "int\n");
        expect(run_dice("odds d6 --1", out, err) == 0,
               "issue #51 spaced d6 minus negative one succeeds");
        expect(out.find("\"expression\": \"1d6--1\"") != std::string::npos,
               "issue #51 d6 --1 saves as die minus negative one");
        expect(out.find("\"value\": 2, \"weight\": 1") != std::string::npos,
               "issue #51 d6--1 includes totals starting at 2");
        expect(run_dice("odds d6 -- 1", out, err) == 0,
               "issue #51 spaced d6 -- 1 succeeds");
        expect(out.find("\"expression\": \"1d6--1\"") != std::string::npos,
               "issue #51 d6 -- 1 joins to die minus negative one");

        write_text_file(mode_path, "int\n");
    }

    // Issue #52: optional --seed on roll for reproducible output.
    {
        const fs::path mode_path = g_config / "dice" / "mode";
        write_text_file(mode_path, "float\n");
        expect(read_file(mode_path) == "float\n", "issue #52 setup saved float mode");

        expect(run_dice("roll --seed 42 2d6", out, err) == 0, "issue #52 seeded roll succeeds");
        expect(out == library_seeded_roll_float(42, "2d6"),
               "issue #52 seed 42 2d6 matches float backend library roll");
        const std::string seed42_replay = out;
        expect(run_dice("roll --seed 42 2d6", out, err) == 0, "issue #52 seeded roll replays");
        expect(out == seed42_replay, "issue #52 same seed reproduces output");

        expect(run_dice("roll --mode int --seed 42 2d6", out, err) == 0,
               "issue #52 --mode before --seed succeeds");
        expect(out == library_seeded_roll_int(42, "2d6"),
               "issue #52 mode then seed matches int backend library roll");
        expect(run_dice("roll --seed 42 --mode int 2d6", out, err) == 0,
               "issue #52 --seed before --mode succeeds");
        expect(out == library_seeded_roll_int(42, "2d6"),
               "issue #52 seed then mode matches int backend library roll");

        expect(run_dice("roll --seed 0 1d6", out, err) == 0, "issue #52 seed zero succeeds");
        expect(out == library_seeded_roll_float(0, "1d6"),
               "issue #52 seed zero matches float backend library roll");
        expect(run_dice("roll --seed 18446744073709551615 1d6", out, err) == 0,
               "issue #52 max uint64 seed succeeds");
        expect(out == library_seeded_roll_float(18446744073709551615ULL, "1d6"),
               "issue #52 max seed matches float backend library roll");

        expect(run_dice("roll 1d6", out, err) == 0, "issue #52 unseeded roll still succeeds");
        expect(out.rfind("dice ", 0) == 0, "issue #52 unseeded roll prints dice line");
        expect(read_file(mode_path) == "float\n", "issue #52 roll leaves saved mode unchanged");

        expect(run_dice("roll --seed", out, err) == 1, "issue #52 bare --seed exits 1");
        expect(!err.empty(), "issue #52 bare --seed writes stderr");
        expect(run_dice("roll --seed -1 1d6", out, err) == 1,
               "issue #52 negative seed exits 1");
        expect(!err.empty(), "issue #52 negative seed writes stderr");
        expect(run_dice("roll --seed foo 1d6", out, err) == 1,
               "issue #52 malformed seed exits 1");
        expect(!err.empty(), "issue #52 malformed seed writes stderr");
        expect(run_dice("roll --seed 18446744073709551616 1d6", out, err) == 1,
               "issue #52 out-of-range seed exits 1");
        expect(!err.empty(), "issue #52 out-of-range seed writes stderr");
        expect(run_dice("roll --seed 0 --seed 1 1d6", out, err) == 1,
               "issue #52 duplicate --seed exits 1");
        expect(!err.empty(), "issue #52 duplicate --seed writes stderr");

        expect(run_dice("roll 1d6 --seed 0", out, err) == 1,
               "issue #52 trailing --seed exits 1");
        expect(!err.empty(), "issue #52 trailing --seed writes stderr");
        expect(run_dice("odds --seed 0 1d6", out, err) == 1,
               "issue #52 odds rejects --seed");
        expect(!err.empty(), "issue #52 odds --seed writes stderr");
        expect(run_dice("analyze --seed 0 '1d6'", out, err) == 1,
               "issue #52 analyze rejects --seed");
        expect(!err.empty(), "issue #52 analyze --seed writes stderr");

        expect(run_dice("roll --seed 7 'd6 --1'", out, err) == 0,
               "issue #52 seeded roll d6 --1 succeeds");
        expect(out == library_seeded_roll_float(7, "d6 --1"),
               "issue #52 roll d6 --1 matches float backend library roll");
        expect(run_dice("odds d6 --1", out, err) == 0,
               "issue #52 odds d6 --1 still succeeds with seed feature");
        expect(out.find("\"expression\": \"1d6--1\"") != std::string::npos,
               "issue #52 odds d6 --1 expression unchanged");

        write_text_file(mode_path, "int\n");
    }

        return finish_tests("dice_cli_test");
    } catch (const fs::filesystem_error& ex) {
        std::cerr << "dice_cli_test setup failed: " << ex.what() << '\n';
        return 1;
    } catch (const std::exception& ex) {
        std::cerr << "dice_cli_test setup failed: " << ex.what() << '\n';
        return 1;
    }
}
