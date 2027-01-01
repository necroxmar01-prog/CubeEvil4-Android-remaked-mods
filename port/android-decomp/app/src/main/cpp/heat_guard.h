// The device's heat takes work off the renderer (25.12.2026, DevJunior: "sigue habiendo problemas de temperaturas con los
// mapas"; again 28.12.2026: "se sigue calentando mucho mucho al jugar"). Until 27.12. two steps with limits (68 and 74
// degrees) that his Poco F7 never reached in ten minutes of play, while the phone was hot in the hand: the guard never acted.
//
// Step 1: half a level less resolution. Step 2: the real-time shadows and the figures' depth off too. Step 3: another half a
// level less and no blur of the distance. 60 pictures a second stay (DevJunior, 28.12.2026: "limita a 30 fps y se ven
// trabados"; until then step 3 dropped them): from 2.5x to 1.5x leaves 36 % of the pixels, more than half the pictures would save.
// Each comes and goes for the session only, the menu's settings stay. What counts:
// - the processor's hottest sensor, smoothed over kSmooth seconds (it jumps by 15 degrees within a second; one peak is no heat),
// - the battery's temperature: slow, but what the hand feels,
// - Android's own word: its status from moderate on or a headroom near 1 (the point where it slows the device down).
// A step up waits kHotter seconds after the last change (what was taken off has to show first), a step down needs kCooler seconds
// in a row well under the limit of the step it is on, so that it does not swing.
// What a step takes off is the player's to choose (HeatKeep below): each part may stay as the menu has it.
// The menu's "Heat care": automatic, always cool (step 3 from the start) or off.
#pragma once

#include <algorithm>
#include <cmath>

namespace re4gx {

// CoreBridge.setHeatKeep: what stays while the guard is on (bits), and in bits 4..5 how many halves of resolution it may take
// (kAllSteps: all of them)
struct HeatKeep {
  static constexpr int kShadows = 1, kFigure = 2, kBlur = 4, kFar = 8, kAllSteps = 2, kDefault = kAllSteps << 4;
  static constexpr int Most(int keep) { return (keep >> 4 & 3) >= kAllSteps ? 9 : keep >> 4 & 3; }
};

struct HeatGuard {
  enum Mode { kOff = 0, kAuto = 1, kAlways = 2 };
  static constexpr int kSteps = 3, kModerate = 2;  // (PowerManager.THERMAL_STATUS_MODERATE)
  static constexpr double kSmooth = 40.0, kHotter = 45.0, kCooler = 120.0;
  // the limits of steps 1, 2 and 3: degrees C of the processor's hottest sensor and of the battery, Android's headroom x 100
  // (the processor's: 56, 62, 68 for a day. The app's display of the temperature had kept the guard's own reading at its first
  // value, the one before the game ran. His film of 28.12.2026: 73 to 78 degrees in play with a battery of 32, nothing warm)
  // (the battery's: 37.5, 39.5, 41.5 until later that day. "También la temperatura estaba alta": 35.1 after 15 minutes from 26,
  // the processor at 50 to 71 and Android at 0.55: nothing had acted)
  static constexpr float kCpu[kSteps] = {80.0f, 86.0f, 92.0f}, kCpuLess = 5.0f;
  static constexpr float kBattery[kSteps] = {35.0f, 37.0f, 40.0f}, kBatteryLess = 1.0f;
  static constexpr int kHead[kSteps] = {70, 82, 92}, kHeadLess = 8;

  int step = 0;
  float mean = -1.0f;  // -1: no reading yet

  // t: seconds; cpu, battery: degrees C, below 0 unknown; status, headroom (x 100): below 0 unknown. True: the step changed
  bool Note(double t, float cpu, float battery, int status, int headroom, int mode = kAuto) {
    const double dt = last < 0.0 ? 0.0 : std::min(std::max(t - last, 0.0), 5.0);
    if (last < 0.0)
      changed = t;
    last = t;
    if (cpu < 0.0f)
      mean = -1.0f;
    else
      mean = mean < 0.0f ? std::min(cpu, kCpu[0] - kCpuLess)
                         : mean + (cpu - mean) * static_cast<float>(1.0 - std::exp(-dt / kSmooth));
    if (mode != kAuto) {
      const int to = mode == kAlways ? kSteps : 0;
      calm = 0.0;
      if (step == to)
        return false;
      step = to;
      changed = t;
      return true;
    }
    int want = status > kModerate ? 3 : status == kModerate ? 2 : 0;
    for (int i = want; i < kSteps; i++)
      if (mean >= kCpu[i] || battery >= kBattery[i] || headroom >= kHead[i])
        want = i + 1;
    const int at = step > 0 ? step - 1 : 0;
    const bool cool = want < step && mean < kCpu[at] - kCpuLess && battery < kBattery[at] - kBatteryLess &&
                      headroom < kHead[at] - kHeadLess;
    calm = cool ? calm + dt : 0.0;
    if (want > step && t - changed >= kHotter)
      step++;
    else if (step > 0 && calm >= kCooler)
      step--;
    else
      return false;
    changed = t;
    calm = 0.0;
    return true;
  }

  // The renderer's level (in halves, 2: 1x) for the one the menu or Dynamic wants: half a level less from step 1 on, counted
  // from what the screen shows (`shown`) where the wanted one is above it; not below 1.5x unless that was wanted
  // `spared`: step 2 has nothing else to take off here (a modest device draws no real-time shadows anyway: DevJunior,
  // 28.12.2026: "que vaya bien en dispositivos algo recortados"): half a level more, down to 1x
  // `most`: at most so many halves less (the player's "Resolution while cooling", DevJunior, 28.12.2026: "que a pesar del modo
  // siempre fresco se pueda configurar para darle más calidad"); 0: the wanted level, also above what the screen shows
  static int Level(int step, int wanted, int shown, bool spared = false, int most = 9) {
    if (step < 1 || most < 1)
      return wanted;
    const int less = std::min(most, 1 + (step >= 3 ? 1 : 0) + (spared ? 1 : 0));
    return std::min(wanted, std::max(spared ? 2 : 3, std::min(wanted, std::max(shown, 2)) - less));
  }

  // The level in the game's menus (title, saved games, options, case, files): at least the one the screen shows, 3x at most,
  // whatever the menu's resolution or the heat say (DevJunior, 31.12.2026, a picture of the saved games at 1.5x: "el menú es
  // inentendible con resoluciones bajas"). Nothing moves there and no in-between pictures are made: it costs little
  static constexpr int kMenuMost = 6;
  static int MenuLevel(int level, int shown) { return std::max(level, std::min(shown, kMenuMost)); }
  // the HUD's and the texts' level over a scene at `level` (GxRenderer::SetHudHalves); 0: as the scene, where less than
  // a whole step would be won. At heat step 2 and above 2.5x at most: its passes are the screen's size
  static int HudLevel(int level, int shown, int step) {
    const int want = std::min(shown, step >= 2 ? kMenuMost - 1 : kMenuMost);
    return want >= level + 2 ? want : 0;
  }

private:
  double last = -1.0, changed = 0.0, calm = 0.0;
};

// The system took the fast cores away (DevJunior's console, 28.12.2026 at 22:56 after 1 h 48 min: every thread on the three
// slowest cores from one second to the next and for good, 60 pictures a second down to 18, Android's thermal status "none").
// The renderer on the slowest kind of core without a break for kFor seconds AND too slow there: heat, whatever Android says.
// (A light scene may run there by itself: that is no loss.)
struct SlowCores {
  static constexpr double kFor = 5.0, kSlowMs = 15.0;
  // kind: re4cpu::Layout::Kind of the core a Run ended on (0: the slowest); ms: the Run's. True while it holds
  bool Note(double t, int kind, double ms) {
    if (kind != 0) {
      since = -1.0;
      return on = false;
    }
    if (since < 0.0)
      since = t, mean = ms;
    mean += (ms - mean) * 0.02;
    return on = t - since >= kFor && mean >= kSlowMs;
  }
  bool on = false;

private:
  double since = -1.0, mean = 0.0;
};

} // namespace re4gx
