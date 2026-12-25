package com.ast.re4decomp;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/**
 * The report's performance.txt (wish of DevJunior, 24.12.2026: "pon esos datos en el informe para enviar para que veas los
 * datos y ver cómo podemos optimizar más"): where the time of a picture and the heat go. Made from the core log's PERF lines of
 * this run and the one before (core_mode.cpp every 300 pictures, runtime/gx_decode.cpp every 600), one block for each
 * renderer, room and set of options played, so that a run with OpenGL ES and one with Vulkan stand side by side.
 */
final class PerfReport {
  /** What makes a block: figures with other values here are not mixed. */
  private static final String[] KEY = {"api", "room", "scale", "fps60", "shadows", "depth", "colour", "bloom", "dof", "light"};
  /** The render thread's parts, as core_mode.cpp names them, and what they are. */
  private static final String[][] PARTS = {{"vertices", "vertices handed over"}, {"draw", "draw calls"},
      {"uniform", "uniform blocks"}, {"bind", "binds"}, {"state", "render state"}, {"programs", "shader keys, programs"},
      {"textures", "textures in"}, {"copies", "copies, clears, effects"}, {"xf", "matrices"}, {"shadow", "real-time shadows"},
      {"effects", "mist, bloom, flares"}, {"blend", "60 FPS: draws noted, moved"}, {"rest", "the rest"}};
  /** Samples in the list at the end, of each run. */
  static final int TAIL = 60;

  private PerfReport() {}

  /** One PERF line: when, and its figures. */
  static final class Sample {
    String time = "";
    final Map<String, String> v = new HashMap<>();

    float get(String name) {
      try {
        return Float.parseFloat(v.get(name));
      } catch (RuntimeException e) {
        return Float.NaN;  // not there, or not a number
      }
    }
  }

  static final class Block {
    final List<Sample> pictures = new ArrayList<>(), core = new ArrayList<>();
  }

  static String make(File logs) {
    StringBuilder t = new StringBuilder("Where the time of a picture goes (ms; middle value, the worst in brackets).\n"
        + "The game makes 30 pictures a second: 33.3 ms each for the core and for the render thread, which work side by side.\n"
        + "With 60 FPS the render thread draws two pictures in that time.\n");
    run(t, "This run", new File(logs, CoreLog.CORE_LOG));
    run(t, "The run before", new File(new File(logs, "previous"), CoreLog.CORE_LOG));
    return t.toString();
  }

  private static void run(StringBuilder t, String title, File log) {
    t.append("\n==== ").append(title).append(" ====\n");
    try (BufferedReader in = new BufferedReader(new InputStreamReader(new FileInputStream(log), StandardCharsets.UTF_8))) {
      describe(t, in);
    } catch (IOException e) {
      t.append("(no log: ").append(e.getMessage()).append(")\n");
    }
  }

  /** The PERF line in a log line, null when it has none. */
  static Sample parse(String line, String kind) {
    int at = line.indexOf("PERF " + kind + " ");
    if (at < 0) return null;
    Sample s = new Sample();
    // "12-24 17:33:05.788 RE4Core: PERF ..."
    String[] head = line.substring(0, at).trim().split("\\s+");
    if (head.length > 1 && head[1].length() >= 8) s.time = head[1].substring(0, 8);
    for (String word : line.substring(at + 5 + kind.length()).trim().split("\\s+")) {
      int eq = word.indexOf('=');
      if (eq > 0) s.v.put(word.substring(0, eq), word.substring(eq + 1));
    }
    return s;
  }

  static void describe(StringBuilder t, BufferedReader in) throws IOException {
    Map<String, Block> blocks = new LinkedHashMap<>();
    List<Sample> all = new ArrayList<>();
    Block last = null;
    for (String line; (line = in.readLine()) != null; ) {
      Sample p = parse(line, "picture");
      if (p != null) {
        StringBuilder key = new StringBuilder();
        for (String k : KEY) key.append(key.length() > 0 ? " " : "").append(k).append('=').append(p.v.get(k));
        last = blocks.get(key.toString());
        if (last == null) blocks.put(key.toString(), last = new Block());
        last.pictures.add(p);
        all.add(p);
        continue;
      }
      Sample c = parse(line, "core");
      if (c != null && last != null) last.core.add(c);
    }
    if (all.isEmpty()) {
      t.append("(no figures: played for less than about 10 seconds, or the error log is off)\n");
      return;
    }
    for (Map.Entry<String, Block> e : blocks.entrySet()) block(t, e.getKey(), e.getValue());
    t.append("\nOne after the other (the last ").append(TAIL).append("): time, renderer, room, scale, pictures of the game / shown a "
        + "second, render thread, GPU, CPU and battery in C, charging\n");
    for (Sample s : all.subList(Math.max(0, all.size() - TAIL), all.size()))
      t.append("  ").append(s.time).append("  ").append(s.v.get("api")).append("  ").append(s.v.get("room")).append("  ")
          .append(s.v.get("scale")).append("x  ").append(s.v.get("game")).append(" / ").append(s.v.get("shown")).append("  ")
          .append(s.v.get("run")).append(" ms  ").append(known(s, "gpu")).append(" ms  ").append(known(s, "cpu_c")).append("  ")
          .append(known(s, "battery_c")).append("  ").append(s.get("charging") == 1f ? "yes" : "no").append('\n');
  }

  private static void block(StringBuilder t, String key, Block b) {
    t.append("\n").append(key).append("  (").append(b.pictures.size()).append(" samples)\n");
    t.append("  pictures a second: game ").append(figure(b.pictures, "game", true)).append(", shown ")
        .append(figure(b.pictures, "shown", true)).append('\n');
    t.append("  render thread: ").append(figure(b.pictures, "run", false)).append(", of it computing ")
        .append(figure(b.pictures, "run_cpu", false)).append("; GPU ").append(figure(b.pictures, "gpu", false))
        .append("; draws ").append(figure(b.pictures, "draws", false)).append('\n');
    // the largest parts first
    List<String[]> parts = new ArrayList<>();
    Collections.addAll(parts, PARTS);
    Collections.sort(parts, (x, y) -> Float.compare(middle(b.pictures, y[0]), middle(b.pictures, x[0])));
    for (String[] p : parts)
      if (middle(b.pictures, p[0]) >= 0.05f)
        t.append("    ").append(p[1]).append(' ').append(figure(b.pictures, p[0], false)).append('\n');
    if (middle(b.pictures, "buffers") > 0f)
      t.append("    host buffers made anew a picture ").append(figure(b.pictures, "buffers", false)).append('\n');
    if (b.core.isEmpty()) {
      t.append("  game core: no figures yet (every 20 seconds)\n");
    } else {
      t.append("  game core: computing ").append(figure(b.core, "core_cpu", false)).append(", waiting for the renderer ")
          .append(figure(b.core, "wait", false)).append(", idle ").append(figure(b.core, "idle", true)).append('\n');
      t.append("    vertices ").append(figure(b.core, "vertices", false)).append(", of them kept from the picture before ")
          .append(figure(b.core, "kept", true)).append(" (").append(figure(b.core, "kept_mb", false))
          .append(" MB); converting on all threads ").append(figure(b.core, "convert", false)).append('\n');
    }
    t.append("  heat: CPU ").append(figure(b.pictures, "cpu_c", false)).append(" C, battery ")
        .append(figure(b.pictures, "battery_c", false)).append(" C, headroom ").append(figure(b.pictures, "headroom", false));
    int charging = 0;
    for (Sample s : b.pictures) if (s.get("charging") == 1f) charging++;
    t.append(", charging in ").append(charging).append(" of ").append(b.pictures.size()).append('\n');
  }

  private static String known(Sample s, String name) {
    float f = s.get(name);
    return Float.isNaN(f) || f < 0f ? "?" : s.v.get(name);
  }

  /** The known values of a figure, in order (-1: not known). */
  private static List<Float> values(List<Sample> of, String name) {
    List<Float> v = new ArrayList<>();
    for (Sample s : of) {
      float f = s.get(name);
      if (!Float.isNaN(f) && f >= 0f) v.add(f);
    }
    Collections.sort(v);
    return v;
  }

  static float middle(List<Sample> of, String name) {
    List<Float> v = values(of, name);
    return v.isEmpty() ? 0f : v.get(v.size() / 2);
  }

  /** "12.1 (15.4)": the middle value and the worst, the lowest where more is better. */
  static String figure(List<Sample> of, String name, boolean moreIsBetter) {
    List<Float> v = values(of, name);
    if (v.isEmpty()) return "unknown";
    float mid = v.get(v.size() / 2), worst = moreIsBetter ? v.get(0) : v.get(v.size() - 1);
    String f = "headroom".equals(name) ? "%.2f (%.2f)" : mid >= 1000f ? "%.0f (%.0f)" : "%.1f (%.1f)";
    return String.format(Locale.ROOT, f, mid, worst);
  }
}
