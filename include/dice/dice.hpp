#pragma once

/// Combined include for both mass backends.
///
/// `d()` and `weighted()` live on each backend namespace:
///
/// ```cpp
/// #include <dice/dice.hpp>
/// auto exact = 2 * dice::bigint::d(6) + 2;
/// auto loaded = dice::bigint::weighted({{1, 1}, {6, 2}});
/// auto approx = 2 * dice::long_double::d(6) + 2;
/// ```

#include "dice/bigint.hpp"
#include "dice/long_double.hpp"
