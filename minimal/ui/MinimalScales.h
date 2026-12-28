// PITCH3000's addition to the original knob scales: the buffer/window knob has
// five detents (10/20/30/40/60 ms) instead of TONE3000's four.
#pragma once

#include <cmath>

#include "core/KnobScale.h"

namespace p3k::ui::scales {

inline const t3k::ui::KnobScale& bufferMs() {
  static const t3k::ui::KnobScale s = [] {
    t3k::ui::KnobScale c;
    static constexpr int kMs[] = {10, 20, 30, 40, 60};
    const auto index = [](double n) { return juce::jlimit(0, 4, juce::roundToInt(n * 4)); };
    c.toDisplay = [index](double n) { return kMs[index(n)]; };
    // Typed values snap to the nearest detent.
    c.fromDisplay = [](double d) {
      return d < 15.0 ? 0.0 : d < 25.0 ? 0.25 : d < 35.0 ? 0.5 : d < 50.0 ? 0.75 : 1.0;
    };
    c.format = [index](double n) { return juce::String(kMs[index(n)]) + " ms"; };
    c.editText = [index](double n) { return juce::String(kMs[index(n)]); };
    return c;
  }();
  return s;
}

}  // namespace p3k::ui::scales
