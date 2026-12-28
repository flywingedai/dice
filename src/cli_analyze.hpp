#pragma once

#include "dice/dice.hpp"
#include "dice/error.hpp"

#include <cmath>
#include <iostream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace dice_cli {

enum class Mode { integer, floating };

inline const char* mode_name(Mode mode) {
    return mode == Mode::integer ? "int" : "float";
}

[[noreturn]] inline void fail(const std::string& message) { throw dice::Error(message); }

inline std::string json_escape(std::string_view text) {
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

inline void append_stat(std::ostringstream& out, long double value) {
    out << std::defaultfloat << std::setprecision(4) << value;
}

inline void require_finite(long double value, const char* what) {
    if (!std::isfinite(value)) {
        fail(std::string(what) + " is not representable");
    }
}

template <class Odds>
double band_percent(const Odds& dist, long double low, long double high) {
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
    return 100.0 * dice::detail::range_fraction_from_odds_table(dist, lo_i, hi_i);
}

struct AnalyzeBand {
    long double sd;
    long double low;
    long double high;
    double percent;
};

template <class Odds>
std::vector<AnalyzeBand> analyze_bands(const Odds& dist, long double mu, long double sigma,
                                       const std::vector<long double>& sds) {
    require_finite(mu, "analyze mean");
    require_finite(sigma, "analyze stddev");

    std::vector<AnalyzeBand> bands;
    bands.reserve(sds.size());
    for (const long double sd : sds) {
        require_finite(sd, "analyze sd");
        const long double low = mu - sd * sigma;
        const long double high = mu + sd * sigma;
        require_finite(low, "analyze band bound");
        require_finite(high, "analyze band bound");
        const double percent = band_percent(dist, low, high);
        if (!std::isfinite(percent)) {
            fail("analyze band percent is not representable");
        }
        bands.push_back({sd, low, high, percent});
    }
    return bands;
}

/// Production `dice analyze` JSON body; `Roll` needs `str()` and `odds_with_metadata()`.
template <class Roll>
std::string render_analyze_json(const Roll& roll, Mode mode, const std::vector<long double>& sds) {
    auto meta = roll.odds_with_metadata();
    const auto& dist = meta.dist;
    const long double mu = dice::detail::mean_from_odds_table(dist);
    const int mid = dice::detail::median_from_odds_table(dist);
    const long double sigma = dice::detail::stddev_from_odds_table(dist);
    const std::vector<AnalyzeBand> bands = analyze_bands(dist, mu, sigma, sds);

    std::ostringstream json;
    json << "{\n"
         << "  \"mode\": " << json_escape(mode_name(mode)) << ",\n"
         << "  \"expression\": " << json_escape(roll.str()) << ",\n"
         << "  \"complete\": " << (meta.complete ? "true" : "false") << ",\n"
         << "  \"mean\": ";
    append_stat(json, mu);
    json << ",\n  \"median\": " << mid << ",\n  \"stddev\": ";
    append_stat(json, sigma);
    json << ",\n  \"bands\": [";
    for (std::size_t i = 0; i < bands.size(); ++i) {
        const AnalyzeBand& band = bands[i];
        json << (i == 0 ? "\n" : ",\n") << "    {\"sd\": ";
        append_stat(json, band.sd);
        json << ", \"low\": ";
        append_stat(json, band.low);
        json << ", \"high\": ";
        append_stat(json, band.high);
        json << ", \"percent\": " << std::defaultfloat << std::setprecision(4) << band.percent << '}';
    }
    if (!bands.empty()) {
        json << '\n' << "  ";
    }
    json << "]\n}\n";
    return json.str();
}

template <class Roll>
void print_analyze(const Roll& roll, Mode mode, const std::vector<long double>& sds) {
    std::cout << render_analyze_json(roll, mode, sds);
}

}  // namespace dice_cli