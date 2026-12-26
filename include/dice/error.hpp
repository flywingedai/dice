#pragma once

#include <stdexcept>
#include <string>

namespace dice {

/// Thrown when a call is rejected. The failed call aborts.
class Error : public std::runtime_error {
public:
    explicit Error(const std::string& message) : std::runtime_error(message) {}
};

}  // namespace dice
