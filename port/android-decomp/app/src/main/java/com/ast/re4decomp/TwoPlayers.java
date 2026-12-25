package com.ast.re4decomp;

/**
 * Two players over the same Wi-Fi or the internet, Wi-Fi or mobile data (DevJunior, 24.12.2026): the core's commands (CoreBridge.cheatAction, runtime/
 * netplay.cpp re4_net_command) and what its state means. Not kept: off at every start of the app.
 */
final class TwoPlayers {
  static final int OFF = 0, HOST = 1, JOIN = 2;
  private static final int COMMAND = 30, STATE = 33, FAR = 33;  // (FAR + HOST, FAR + JOIN)
  private static final int LOOKING = 1, TOGETHER = 2, SILENT = 3, VERSION = 4, NO_NETWORK = 5, NEED_CODE = 6, NO_WAY = 7;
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

  /** The other one's code, anywhere in a pasted message; false: none in it that can be used. */
  static boolean enter(String text) { return CoreBridge.netCodes(text == null ? "" : text).startsWith("+"); }

  static String own(String answer) { return answer == null || answer.length() < 2 ? "" : answer.substring(1); }

  /** Bits 0..3 the connection, 4 this device hosts, 5 both play in the same room, 8..15 the delay in ms. */
  static int state() { return chosen == OFF ? 0 : CoreBridge.cheatAction(STATE); }

  static boolean together(int state) {
    int s = state & 15;
    return s == TOGETHER || s == SILENT;
  }

  /** The state's text, 0 when off. */
  static int label(int state) {
    switch (state & 15) {
      case LOOKING: return internet ? R.string.ingame_two_calling : (state & 16) != 0 ? R.string.ingame_two_waiting : R.string.ingame_two_looking;
      case TOGETHER: return (state & 32) != 0 ? R.string.ingame_two_together : R.string.ingame_two_apart;
      case SILENT: return R.string.ingame_two_silent;
      case VERSION: return R.string.ingame_two_version;
      case NO_NETWORK: return R.string.ingame_two_no_network;
      case NEED_CODE: return R.string.ingame_two_need_code;
      case NO_WAY: return R.string.ingame_two_no_way;
      default: return 0;
    }
  }

  static String delay(int state) {
    int ms = state >> 8 & 255;
    return (state & 15) == TOGETHER && ms > 0 ? ms + " ms" : "";
  }
}
