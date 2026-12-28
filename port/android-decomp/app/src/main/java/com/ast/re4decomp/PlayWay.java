package com.ast.re4decomp;

import android.content.Context;
import android.content.SharedPreferences;
import java.util.Map;

/**
 * The menu's "Way to play": Original or Improved (DevJunior, 27.12.2026: "la forma en la que estoy jugando la ponemos como
 * opción ... Forma de juego: Original / Mejorada ... 2 botones que activarían lo necesario"). Improved is what his report of
 * that day held, without his aim speed (a matter of the hand) and "Steady aim" (a cheat: it pauses the achievements).
 * Original switches all of it off. Whoever goes to Original and back finds his own choices again.
 */
final class PlayWay {
  static final int MIXED = 0, ORIGINAL = 1, IMPROVED = 2;
  private static final String PREFS = "play_way", KEPT = "kept";

  /** On in Improved, off in Original. */
  private static final String[] SWITCHES = {CoreActivity.FREE_MOVE, CoreActivity.AIM_MOVE, CoreActivity.QUICK_SLOTS, CoreActivity.PARRY,
      CoreActivity.REMAKE_CAMERA, CoreActivity.REMAKE_MOVE, CoreActivity.REMAKE_REACT, CoreActivity.FISTS, CoreActivity.FINISHERS,
      CoreActivity.MELEE_MODS, CoreActivity.MELEE_RANDOM, CoreActivity.BOX_STRIKE, CoreActivity.ASHLEY_GUN, CoreActivity.BACK_WEAPON,
      CoreActivity.AUTO_AIM};
  /** What tells the two apart: the rest is anybody's taste. */
  private static final String[] SIGNS = {CoreActivity.FREE_MOVE, CoreActivity.AIM_MOVE, CoreActivity.REMAKE_CAMERA, CoreActivity.REMAKE_MOVE,
      CoreActivity.FISTS, CoreActivity.FINISHERS};
  private static final int FIELD_OF_VIEW = 15;

  private PlayWay() { }

  /** Which one the settings are now; `fists`: they are on (unset, a pack decides: CoreInput.fistsOn). */
  static int now(SharedPreferences input, boolean fists) {
    int on = 0;
    for (String key : SIGNS) {
      boolean unset = !key.equals(CoreActivity.FREE_MOVE) && !key.equals(CoreActivity.AIM_MOVE);
      if (key.equals(CoreActivity.FISTS) ? input.getBoolean(key, fists) : input.getBoolean(key, unset)) on++;
    }
    // (the fists come with the animations' pack: still on its way, it is Improved all the same)
    boolean waits = !input.contains(CoreActivity.FISTS) && !fists;
    return on == 0 ? ORIGINAL : on == SIGNS.length || waits && on == SIGNS.length - 1 ? IMPROVED : MIXED;
  }

  /** Writes the settings; CoreActivity.playWayChanged tells the running game. */
  static void choose(Context c, boolean improved, boolean fists) {
    SharedPreferences input = c.getSharedPreferences(CoreActivity.INPUT_PREFS, Context.MODE_PRIVATE);
    SharedPreferences game = c.getSharedPreferences(CoreActivity.GAME_PREFS, Context.MODE_PRIVATE);
    SharedPreferences kept = c.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
    int was = now(input, fists);
    if (improved ? was == IMPROVED : was == ORIGINAL) return;
    if (!improved) keep(input, game, kept.edit().clear().putBoolean(KEPT, true));
    SharedPreferences.Editor e = input.edit();
    if (improved && kept.getBoolean(KEPT, false)) {
      restore(kept, e, game);
      kept.edit().clear().apply();
      return;
    }
    for (String key : SWITCHES) {
      if (improved && key.equals(CoreActivity.FISTS)) e.remove(key);  // (on with the pack that brings them)
      else e.putBoolean(key, improved);
    }
    e.putInt(CoreActivity.FOV_OFFSET, improved ? FIELD_OF_VIEW : 0);
    String map = improved ? ActionMap.remake(ActionMap.KIND_CONTROLLER).encode() : null;
    if (map == null) e.remove(CoreActivity.BINDINGS_CONTROLLER); else e.putString(CoreActivity.BINDINGS_CONTROLLER, map);
    e.apply();
    game.edit().putInt(CoreActivity.CHALLENGE, improved ? 1 : 0).apply();
  }

  private static void keep(SharedPreferences input, SharedPreferences game, SharedPreferences.Editor to) {
    Map<String, ?> all = input.getAll();
    for (String key : SWITCHES) if (all.get(key) instanceof Boolean) to.putBoolean(key, (Boolean) all.get(key));
    if (all.get(CoreActivity.FOV_OFFSET) instanceof Integer) to.putInt(CoreActivity.FOV_OFFSET, (Integer) all.get(CoreActivity.FOV_OFFSET));
    if (all.get(CoreActivity.BINDINGS_CONTROLLER) instanceof String) to.putString(CoreActivity.BINDINGS_CONTROLLER, (String) all.get(CoreActivity.BINDINGS_CONTROLLER));
    to.putInt(CoreActivity.CHALLENGE, CoreActivity.challenge(game)).apply();
  }

  private static void restore(SharedPreferences kept, SharedPreferences.Editor e, SharedPreferences game) {
    for (String key : SWITCHES) if (kept.contains(key)) e.putBoolean(key, kept.getBoolean(key, false)); else e.remove(key);
    if (kept.contains(CoreActivity.FOV_OFFSET)) e.putInt(CoreActivity.FOV_OFFSET, kept.getInt(CoreActivity.FOV_OFFSET, 0)); else e.remove(CoreActivity.FOV_OFFSET);
    String map = kept.getString(CoreActivity.BINDINGS_CONTROLLER, null);
    if (map == null) e.remove(CoreActivity.BINDINGS_CONTROLLER); else e.putString(CoreActivity.BINDINGS_CONTROLLER, map);
    e.apply();
    game.edit().putInt(CoreActivity.CHALLENGE, kept.getInt(CoreActivity.CHALLENGE, 1)).apply();
  }
}
