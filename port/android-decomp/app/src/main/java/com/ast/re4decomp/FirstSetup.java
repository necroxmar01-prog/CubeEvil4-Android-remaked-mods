package com.ast.re4decomp;

import android.content.Context;
import android.content.SharedPreferences;
import android.util.Log;
import java.io.File;

/**
 * What a new installation starts with (DevJunior, 27.12.2026: "cuando lo descarguen al menos en cuestión de gameplay ya
 * debería ir configurado con la nueva forma de jugar, con los mods esenciales, que sería el de las animaciones pero no del
 * Hud o skins"): the mods' way to play switched on and the controller in the remake's layout. Nothing of the picture ("el
 * apartado gráfico es consideración del jugador"), of the HUD. Which switches: PlayWay. The animations' pack itself holds other makers' motions and so never lies in the APK or the
 * repository: ModShop.essentials fetches it, once the game has started (his word of the same day), in the title.
 */
final class FirstSetup {
  private FirstSetup() {}

  private static final String TAG = "RE4Input", PREFS = "first_setup", LOOKED = "looked", PACK = "essentials";
  /** The packs every player should have, by their ids in the library (.cubemod's name). */
  private static final String ESSENTIAL = "combate-clasico", ESSENTIAL_NAME = "remakecombat";
  /** The animations' pack in the library: by its id, else by its name (published without a .cubemod it has another id). */
  static ShopCards.Card essential(java.util.List<ShopCards.Card> cards) {
    ShopCards.Card found = null;
    for (ShopCards.Card c : cards) {
      if (c.id.equals(ESSENTIAL)) return c;
      if (found == null && c.name.toLowerCase(java.util.Locale.ROOT).replaceAll("[^a-z0-9]", "").startsWith(ESSENTIAL_NAME)) found = c;
    }
    return found;
  }
  /** What that pack brings, whoever installed it and however it is called. */
  private static final String SIGN = "melee/fists.dat";

  /** Once an installation, before anything reads the settings. One that was in use before keeps every choice. */
  static void apply(Context c) {
    SharedPreferences p = c.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
    if (p.getBoolean(LOOKED, false)) return;
    p.edit().putBoolean(LOOKED, true).apply();
    if (!CreditsNotice.never(c) || !c.getSharedPreferences(CoreActivity.INPUT_PREFS, Context.MODE_PRIVATE).getAll().isEmpty()) return;
    PlayWay.choose(c, true, false);
    Log.i(TAG, "first setup: the improved way to play");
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
