package com.ast.re4decomp;

import android.content.Context;
import com.ast.re4decomp.disc.GameCubeDisc;

/**
 * The disc import's words in the phone's language (DevJunior, 26.12.2026). The importer (package disc) is plain java with English
 * messages, which stay in the log; what a player can do something about is told here in his language, the rest behind "Import
 * failed" as it is.
 */
final class ImportText {
  private ImportText() {}

  static String release(Context c, String release) {
    return c.getString(release == null || GameCubeDisc.DEBUG.equals(release) ? R.string.ingame_import_rel_debug
        : GameCubeDisc.EUROPEAN.equals(release) ? R.string.ingame_import_rel_eu : GameCubeDisc.US.equals(release) ? R.string.ingame_import_rel_us
        : GameCubeDisc.JAPANESE.equals(release) ? R.string.ingame_import_rel_jp : R.string.ingame_import_rel_kr);
  }

  /** The importer's step ("Verify ...", "Disc 1: Extracting", "Complete import"). */
  static String step(Context c, int disc, String phase, int percent) {
    return c.getString(phase.startsWith("Verify") ? R.string.ingame_import_verifying : R.string.ingame_import_extracting, disc, percent);
  }

  static String failure(Context c, int disc, String said) {
    int id = kind(said);
    return id != 0 ? c.getString(id, disc) : c.getString(R.string.ingame_import_failed, said == null ? "?" : said);
  }

  /** The text for one of the importer's messages, 0 none. */
  static int kind(String m) {
    if (m == null) return 0;
    if (m.startsWith("Import canceled")) return R.string.ingame_import_canceled;
    if (m.startsWith("Not enough")) return R.string.ingame_import_space;
    if (m.startsWith("Please import Disc")) return R.string.ingame_import_wrong_disc;
    if (m.startsWith("Wrong disc ID") || m.startsWith("Unsupported disc")) return R.string.ingame_import_wrong_game;
    if (m.startsWith("Not a raw") || m.startsWith("File is not a supported") || m.startsWith("Disc file is too large")) return R.string.ingame_import_wrong_file;
    if (m.startsWith("The RVZ file is damaged")) return R.string.ingame_import_rvz_bad;
    if (m.startsWith("This device did not store")) return R.string.ingame_import_stored;
    return 0;
  }
}
