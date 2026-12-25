// The device's heat takes work off the renderer (25.12.2026, DevJunior: "sigue habiendo problemas de temperaturas con los
// mapas"; both phones' reports of that day: 60 FPS doubles what the render thread and the GPU do, the real-time shadows are a
// quarter of the render thread's time). Until then the heat was only told (ThermalWatch, InfoHud), nothing followed it.
//
// Step 1: the real-time shadows off. Step 2: no in-between pictures (30 a second) either. Each comes and goes for the
// session only, the menu's settings stay. What counts:
// - the processor's hottest sensor, smoothed over kSmooth seconds (it jumps by 15 degrees within a second; one peak is no heat),
// - Android's own word: its status from moderate on or a headroom near 1 (the point where it slows the device down).
// A step up waits kHotter seconds after the last change (what was taken off has to show first), a step down needs kCooler seconds
// in a row well under the limit, so that it does not swing.
#pragma once

#include <algorithm>
#include <cmath>

namespace re4gx {

struct HeatGuard {
  static constexpr double kSmooth = 40.0, kHotter = 45.0, kCooler = 120.0;
  static constexpr float kWarm = 68.0f, kHot = 74.0f, kCool = 60.0f;  // degrees C of the processor's hottest sensor
  static constexpr int kHeadWarm = 85, kHeadHot = 95, kHeadCool = 75;     // Android's headroom x 100
  static constexpr int kModerate = 2;                                 // PowerManager.THERMAL_STATUS_MODERATE

  int step = 0;
  float mean = -1.0f;  // -1: no reading yet

  // t: seconds; cpu: degrees C, below 0 unknown; status, headroom (x 100): below 0 unknown. True: the step changed
  bool Note(double t, float cpu, int status, int headroom) {
    const double dt = last < 0.0 ? 0.0 : std::min(std::max(t - last, 0.0), 5.0);
    if (last < 0.0)
      changed = t;
    last = t;
    if (cpu < 0.0f)
      mean = -1.0f;
    else
      mean = mean < 0.0f ? std::min(cpu, kCool) : mean + (cpu - mean) * static_cast<float>(1.0 - std::exp(-dt / kSmooth));
    const int want = mean >= kHot || status > kModerate || headroom >= kHeadHot        ? 2
                     : mean >= kWarm || status == kModerate || headroom >= kHeadWarm ? 1
                                                                                     : 0;
    const bool cool = mean < kCool && status < kModerate && headroom < kHeadCool;
    calm = cool ? calm + dt : 0.0;
    if (want > step && t - changed >= kHotter) {
      step++;
    } else if (step > 0 && calm >= kCooler) {
      step--;
    } else {
      return false;
    }
    changed = t;
    calm = 0.0;
    return true;
  }

private:
  double last = -1.0, changed = 0.0, calm = 0.0;
};

} // namespace re4gx
