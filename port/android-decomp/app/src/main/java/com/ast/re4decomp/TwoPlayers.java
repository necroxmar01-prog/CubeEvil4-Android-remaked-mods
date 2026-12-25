package com.ast.re4decomp;

/**
 * Two players over the same Wi-Fi (DevJunior, 24.12.2026): the core's commands (CoreBridge.cheatAction, runtime/
 * netplay.cpp re4_net_command) and what its state means. Not kept: off at every start of the app.
 */
final class TwoPlayers {
  static final int OFF = 0, HOST = 1, JOIN = 2;
  private static final int COMMAND = 30, STATE = 33;
  private static final int LOOKING = 1, TOGETHER = 2, SILENT = 3, VERSION = 4, NO_NETWORK = 5;

  private static int chosen = OFF;

  private TwoPlayers() { }

  static int chosen() { return chosen; }

  static void choose(int mode) {
    chosen = mode < OFF || mode > JOIN ? OFF : mode;
    CoreBridge.cheatAction(COMMAND + chosen);
  }

  /** Bits 0..3 the connection, 4 this device hosts, 5 both play in the same room, 8..15 the delay in ms. */
  static int state() { return chosen == OFF ? 0 : CoreBridge.cheatAction(STATE); }

  static boolean together(int state) {
    int s = state & 15;
    return s == TOGETHER || s == SILENT;
  }

  /** The state's text, 0 when off. */
  static int label(int state) {
    switch (state & 15) {
      case LOOKING: return (state & 16) != 0 ? R.string.ingame_two_waiting : R.string.ingame_two_looking;
      case TOGETHER: return (state & 32) != 0 ? R.string.ingame_two_together : R.string.ingame_two_apart;
      case SILENT: return R.string.ingame_two_silent;
      case VERSION: return R.string.ingame_two_version;
      case NO_NETWORK: return R.string.ingame_two_no_network;
      default: return 0;
    }
  }

  static String delay(int state) {
    int ms = state >> 8 & 255;
    return (state & 15) == TOGETHER && ms > 0 ? ms + " ms" : "";
  }
}
