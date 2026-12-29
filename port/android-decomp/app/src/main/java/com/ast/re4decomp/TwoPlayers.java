package com.ast.re4decomp;

/**
 * Two players over the same Wi-Fi or the internet, Wi-Fi or mobile data (DevJunior, 24.12.2026): the core's commands (CoreBridge.cheatAction, runtime/
 * netplay.cpp re4_net_command) and what its state means. Not kept: off at every start of the app.
 */
final class TwoPlayers {
  static final int OFF = 0, HOST = 1, JOIN = 2;
  private static final int COMMAND = 30, STATE = 33, FAR = 33;  // (FAR + HOST, FAR + JOIN)
  private static final int LOOKING = 1, TOGETHER = 2, SILENT = 3, VERSION = 4, NO_NETWORK = 5, NEED_CODE = 6, NO_WAY = 7, SAME_ROLE = 8;
  /** The connection's kind, kept (CoreActivity.GAME_PREFS): true the internet. */
  static final String INTERNET = "two_players_internet";

  /** Who is seen in Ashley's own part of the castle, with one player too (kept in GAME_PREFS): 0 Ashley, 1 Leon, 2 Ada,
   *  3 HUNK, 4 Krauser, 5 Wesker; the core's command 40 + that. */
  static final String ASHLEY_LOOK = "ashley_part_look";
  private static final int LOOK_COMMAND = 40;

  static int ashleyLook(android.content.SharedPreferences prefs) {
    int look = prefs.getInt(ASHLEY_LOOK, 0);
    return look < 0 || look > 5 ? 0 : look;
  }

  static void sendAshleyLook(android.content.SharedPreferences prefs) { CoreBridge.cheatAction(LOOK_COMMAND + ashleyLook(prefs)); }

  // ---- mods for the other player (the core's runtime/net_mods.cpp) ----

  /** The packs shared (GAME_PREFS): none until the player chooses some. */
  static final String SHARED = "two_players_shared";
  static final int MODS_ASK = 1, MODS_LOADING = 2, MODS_DONE = 3, MODS_FAILED = 4, MODS_NO_ROOM = 5;

  /** What the other one's packs are at. */
  static final class Mods {
    int phase;
    long done, total;
    final java.util.List<String> names = new java.util.ArrayList<>();
    final java.util.List<Long> sizes = new java.util.ArrayList<>();
  }

  /** The chosen packs that are still there. */
  static java.util.Set<String> shared(android.content.SharedPreferences prefs, String[] packs) {
    java.util.Set<String> out = new java.util.TreeSet<>(prefs.getStringSet(SHARED, new java.util.HashSet<>()));
    out.retainAll(java.util.Arrays.asList(packs));
    return out;
  }

  static void sendShared(android.content.SharedPreferences prefs, String[] packs) {
    StringBuilder b = new StringBuilder("mods:share");
    for (String name : shared(prefs, packs)) b.append('\n').append(name);
    CoreBridge.netCodes(b.toString());
  }

  static Mods mods() { return parseMods(own(CoreBridge.netCodes("mods:state"))); }

  static void answerMods(boolean yes) { CoreBridge.netCodes(yes ? "mods:yes" : "mods:no"); }

  static void seenMods() { CoreBridge.netCodes("mods:seen"); }

  static Mods parseMods(String text) {
    Mods m = new Mods();
    String[] lines = text.split("\n");
    String[] head = lines[0].split("\t");
    try {
      if (head.length == 3) {
        m.done = Long.parseLong(head[1]);
        m.total = Long.parseLong(head[2]);
        m.phase = Integer.parseInt(head[0]);
      }
      for (int i = 1; i < lines.length; i++) {
        int tab = lines[i].lastIndexOf('\t');
        if (tab <= 0) continue;
        long size = Long.parseLong(lines[i].substring(tab + 1));
        m.names.add(lines[i].substring(0, tab));
        m.sizes.add(size);
      }
    } catch (NumberFormatException e) {
      m.phase = 0;
    }
    return m;
  }

  static String megabytes(long bytes) { return String.format(java.util.Locale.getDefault(), "%.1f", bytes / 1048576.0); }

  private static int chosen = OFF;
  private static boolean internet;

  private TwoPlayers() { }

  static int chosen() { return chosen; }

  static void choose(int mode, boolean overInternet) {
    chosen = mode < OFF || mode > JOIN ? OFF : mode;
    internet = overInternet;
    CoreBridge.cheatAction((internet && chosen != OFF ? FAR : COMMAND) + chosen);
  }

  /** This device's code for the internet, "" while it is not known. */
  static String code() { return own(CoreBridge.netCodes("")); }

  /** This device's address on the local network, "" none: with it two players see whether they are on the same one. */
  static String here() { return own(CoreBridge.netCodes("net:here")); }

  /** On the same Wi-Fi, and still looking. */
  static boolean looksHere(int state) { return !internet && (state & 15) == LOOKING; }

  /** The other one's code, anywhere in a pasted message; false: none in it that can be used. */
  static boolean enter(String text) { return CoreBridge.netCodes(text == null ? "" : text).startsWith("+"); }

  static String own(String answer) { return answer == null || answer.length() < 2 ? "" : answer.substring(1); }

  /** Bits 0..3 the connection, 4 this device hosts, 5 both play in the same room, 6 a game runs here, 7 one on the other device, 8..15 the delay in ms. */
  /** The room before the game: ready with the latest save or a new game, not ready, off we go (netplay.cpp re4_net_command). */
  static final int READY_LAST = 36, READY_OFF = 37, START = 38, READY_NEW = 39, READY_BACK = 46;
  /** In state(): this game runs, the other one's does; who is ready; both are starting. */
  static final int HERE = 0x40, THERE = 0x80, READY = 1 << 28, HIS_READY = 1 << 29, STARTS = 1 << 30;
  /** The preference of what one begins with: the latest save, a new game, where the two were (instant/online.ce4save). */
  static final String BEGIN = "two_players_begin";
  static final int BEGIN_LAST = 0, BEGIN_NEW = 1, BEGIN_BACK = 2;
  static int ready(int begin) { return begin == BEGIN_NEW ? READY_NEW : begin == BEGIN_BACK ? READY_BACK : READY_LAST; }

  /** The game two had together last, to go back to it (DevJunior, 28.12.2026: "la forma de regresar a la partida online que
   *  estábamos sin necesidad de armar otra"): "role|internet|letters", "" none. */
  static final String BACK = "two_players_back";
  static String back(int role, boolean internet, String letters) { return role + "|" + (internet ? 1 : 0) + "|" + letters; }
  /** The three of them; null: nothing one could go back to. */
  static String[] back(String kept) {
    String[] p = (kept == null ? "" : kept).split("\\|", -1);
    if (p.length != 3 || !p[0].equals("1") && !p[0].equals("2")) return null;
    return p[1].equals("1") && p[2].isEmpty() ? null : p;
  }

  /** Where the two were, noted by the core while they play. */
  static java.io.File place(java.io.File gameRoot) { return new java.io.File(new java.io.File(gameRoot, "instant"), "online.ce4save"); }

  static int state() { return chosen == OFF ? 0 : CoreBridge.cheatAction(STATE); }

  static boolean together(int state) {
    int s = state & 15;
    return s == TOGETHER || s == SILENT;
  }

  /** Over the internet, and nobody to call yet. */
  static boolean needsCode(int state) { return (state & 15) == NEED_CODE || (state & 15) == 0; }

  /** The state's text, 0 when off. */
  static int label(int state) {
    switch (state & 15) {
      case LOOKING: return internet ? R.string.ingame_two_calling : (state & 16) != 0 ? R.string.ingame_two_waiting : R.string.ingame_two_looking;
      case TOGETHER: return (state & 32) != 0 ? R.string.ingame_two_together : (state & 64) == 0 ? R.string.ingame_two_start_here
          : (state & 128) == 0 ? R.string.ingame_two_start_there : R.string.ingame_two_apart;
      case SILENT: return R.string.ingame_two_silent;
      case VERSION: return R.string.ingame_two_version;
      case NO_NETWORK: return R.string.ingame_two_no_network;
      case NEED_CODE: return R.string.ingame_two_need_code;
      case NO_WAY: return R.string.ingame_two_no_way;
      case SAME_ROLE: return R.string.ingame_two_same_role;
      default: return 0;
    }
  }

  static String delay(int state) {
    int ms = state >> 8 & 255;
    return (state & 15) == TOGETHER && ms > 0 ? ms + " ms" : "";
  }
}
