package com.ast.re4decomp;

import android.content.Context;
import android.content.SharedPreferences;
import android.util.Log;
import java.io.File;

/**
 * What a new installation starts with (DevJunior, 27.12.2026: "cuando lo descarguen al menos en cuestión de gameplay ya
 * debería ir configurado con la nueva forma de jugar, con los mods esenciales, que sería el de las animaciones pero no del
 * Hud o skins"): the mods' way to play switched on and the controller in the remake's layout. Nothing of the picture ("el
 * apartado gráfico es consideración del jugador"), of the HUD, and no taste of anybody's (aim speed, auto aim, field of view).
 * Fists, finishers, the remake's camera, movements and reactions are on by themselves (CoreActivity's defaults), the
 * challenge stands on normal. The animations' pack itself holds other makers' motions and so never lies in the APK or the
 * repository: ModShop.essentials fetches it.
 */
final class FirstSetup {
  private FirstSetup() {}

  private static final String TAG = "RE4Input", PREFS = "first_setup", LOOKED = "looked", PACK = "essentials";
  /** The packs every player should have, by their ids in the library (.cubemod's name). */
  static final String[] ESSENTIALS = {"combate-clasico"};
  /** What that pack brings, whoever installed it and however it is called. */
  private static final String SIGN = "melee/fists.dat";

  /** Once an installation, before anything reads the settings. One that was in use before keeps every choice. */
  static void apply(Context c) {
    SharedPreferences p = c.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
    if (p.getBoolean(LOOKED, false)) return;
    p.edit().putBoolean(LOOKED, true).apply();
    if (!CreditsNotice.never(c) || !c.getSharedPreferences(CoreActivity.INPUT_PREFS, Context.MODE_PRIVATE).getAll().isEmpty()) return;
    newWay(c);
    Log.i(TAG, "first setup: free movement, move while aiming, D-pad quick slots, knife parry, the remake's controller layout");
  }

  private static void newWay(Context c) {
    c.getSharedPreferences(CoreActivity.INPUT_PREFS, Context.MODE_PRIVATE).edit()
        .putBoolean(CoreActivity.FREE_MOVE, true).putBoolean(CoreActivity.AIM_MOVE, true)
        .putBoolean(CoreActivity.QUICK_SLOTS, true).putBoolean(CoreActivity.PARRY, true)
        .putString(CoreActivity.BINDINGS_CONTROLLER, ActionMap.remake(ActionMap.KIND_CONTROLLER).encode()).apply();
  }

  // ---- the essential packs: not looked yet, access asked for, here (or given), not wanted ----
  static final int NEW = 0, ASKED = 1, HERE = 2, WITHOUT = 3;

  static int state(Context c) { return c.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getInt(PACK, NEW); }
  static void state(Context c, int now) { c.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit().putInt(PACK, now).apply(); }

  /** Whether the packs are still to come; one that is installed, on or off, ends it. */
  static boolean due(Context c, File mods) {
    int now = state(c);
    if (now >= HERE) return false;
    File[] all = ModSwitch.all(mods);
    if (all != null) for (File pack : all) {
      if (!pack.isDirectory() || pack.getName().startsWith(".")) continue;
      for (String f : ModSwitch.files(pack)) if (f.equals(SIGN) || f.endsWith("/" + SIGN)) { state(c, HERE); return false; }
    }
    return true;
  }
}
