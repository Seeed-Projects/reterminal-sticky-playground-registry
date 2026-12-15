#pragma once

#include <cstdint>

namespace pip::pet {

// Placeholder expression set; the final sprite set comes from the art pass
// (docs/ARCHITECTURE_PLAN.md §3.11).
enum class Expression : uint8_t {
    Neutral,
    Happy,
    Blink,
    Curious,
    Sleepy,
    Focused,
    Proud,
};

const char *expression_name(Expression expression);

}  // namespace pip::pet
