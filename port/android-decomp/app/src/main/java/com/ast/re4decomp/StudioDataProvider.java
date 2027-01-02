package com.ast.re4decomp;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.Binder;
import android.os.ParcelFileDescriptor;
import android.os.Process;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.IOException;
import java.util.Arrays;
import java.util.List;

/**
 * The game's data for CubeEvil4 Studio (Mods, 19.11.2026; DevJunior: "the Studio as an APK of its own", the flavour
 * "studio"): the imported discs and the mod packs (the folder game/ of AppStorage), read only, for an app signed with
 * the same key and for nobody else (a caller of another signature gets nothing; no permission to declare, so the order
 * in which the two apps are installed does not matter). Android keeps another app's folder under Android/data closed
 * to the Studio; this hands it the files instead.
 *
 * content://AUTHORITY/list/REL  a folder: rows name, dir (0/1), size
 * content://AUTHORITY/file/REL  a file, opened read only; some kinds written too (a pack's weapons, mods/PACK/em/wepNN.drs, the Studio's Edit tab): a mod pack's combat tuning,
 *                               a pack's outfits, mods/PACK/em/NAME.drs or .das (the Studio's Edit › Model, DevJunior 12.12.2026:
 *                               the edited models saved into the pack itself), mods/PACK/melee/combat.cfg, its Ganados' tuning, mods/PACK/melee/ganado.cfg, its fists', fists.cfg, and its follow camera, camera.cfg
 *                               (mode "w" / "wt": the Studio's Combat tab saves them)
 * REL is a path below game/ ("disc1/files/em/pl00.drs"); "..", hidden names and anything outside are refused.
 */
public final class StudioDataProvider extends ContentProvider {
  static final String[] COLUMNS = {"name", "dir", "size"};

  @Override public boolean onCreate() { return true; }

  private void allow() throws SecurityException {
    int caller = Binder.getCallingUid();
    if (caller == Process.myUid()) return;
    PackageManager pm = getContext().getPackageManager();
    int result = pm.checkSignatures(Process.myUid(), caller);
    if (result != PackageManager.SIGNATURE_MATCH) {
      android.util.Log.w("RE4Studio", "data provider: caller uid " + caller + " refused (signature check " + result + ")");
      throw new SecurityException("CubeEvil4 Studio data: only for an app signed like this one (check " + result + ")");
    }
  }

  /** The file below game/ that `uri` names (after "list" or "file"), or null. */
  private File resolve(Uri uri, String kind) {
    List<String> segments = uri.getPathSegments();
    if (segments.isEmpty() || !segments.get(0).equals(kind)) return null;
    File root = new File(AppStorage.base(getContext()), "game");
    File f = root;
    for (String s : segments.subList(1, segments.size())) {
      if (s.isEmpty() || s.equals("..") || s.equals(".") || s.startsWith(".") || s.contains("/")) return null;
      f = new File(f, s);
    }
    try {
      String r = root.getCanonicalPath(), p = f.getCanonicalPath();
      if (!p.equals(r) && !p.startsWith(r + File.separator)) return null;
    } catch (IOException e) {
      return null;
    }
    return f;
  }

  @Override public Cursor query(Uri uri, String[] projection, String selection, String[] args, String order) {
    allow();
    try {
      return list(uri);
    } catch (RuntimeException e) {
      // the Studio shows why (an exception of another kind reaches it without its message)
      android.util.Log.w("RE4Studio", "data provider: " + uri, e);
      throw new IllegalStateException(e.toString());
    }
  }

  private Cursor list(Uri uri) {
    File dir = resolve(uri, "list");
    MatrixCursor out = new MatrixCursor(COLUMNS);
    File[] files = dir != null ? dir.listFiles() : null;
    if (files == null) return out;
    Arrays.sort(files);
    for (File f : files) {
      if (f.getName().startsWith(".")) continue;
      out.addRow(new Object[] {f.getName(), f.isDirectory() ? 1 : 0, f.isFile() ? f.length() : 0L});
    }
    return out;
  }

  @Override public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
    allow();
    if (mode != null && !mode.equals("r")) {
      // the files the Studio writes: mods/PACK/melee/combat.cfg, ganado.cfg, fists.cfg and camera.cfg (an existing pack's melee folder)
      List<String> s = uri.getPathSegments();
      boolean tuning = (mode.equals("w") || mode.equals("wt")) && s.size() == 5 && s.get(1).equals("mods")
          && s.get(3).equals("melee") && (s.get(4).equals("combat.cfg") || s.get(4).equals("ganado.cfg") || s.get(4).equals("fists.cfg") || s.get(4).equals("camera.cfg"));
      // a weapon of a pack, mods/PACK/em/wepNN.drs (the Studio's Edit tab, Weapons: its place in the hand; the em
      // folder made in an existing pack)
      boolean weapon = (mode.equals("w") || mode.equals("wt")) && s.size() == 5 && s.get(1).equals("mods")
          && s.get(3).equals("em") && (s.get(4).matches("wep[0-9][0-9]\\.drs")
              // an outfit of a pack (the Studio's Edit › Model: the edited model saved into the pack, DevJunior,
              // 12.12.2026: "los modelos modificados no se guardan en los archivos")
              || s.get(4).matches("[A-Za-z0-9_]{1,24}\\.(drs|das|DRS|DAS)"));
      if (weapon) {
        File pack = resolve(Uri.parse("content://x/file/mods/" + s.get(2)), "file");
        // a pack of the player's own, made in the Studio (DevJunior, 02.01.2027: "armar mis propios paquetes de skin"): an outfit only
        if (pack != null && !pack.exists() && !s.get(4).startsWith("wep") && s.get(2).matches("[\\p{L}\\p{N}][\\p{L}\\p{N} _.-]{0,47}")) pack.mkdir();
        if (pack != null && pack.isDirectory()) new File(pack, "em").mkdir();
      }
      File f = tuning || weapon ? resolve(uri, "file") : null;
      if (f == null || f.getParentFile() == null || !f.getParentFile().isDirectory()) {
        throw new FileNotFoundException("read only");
      }
      return ParcelFileDescriptor.open(f, ParcelFileDescriptor.MODE_WRITE_ONLY | ParcelFileDescriptor.MODE_CREATE
          | ParcelFileDescriptor.MODE_TRUNCATE);
    }
    File f = resolve(uri, "file");
    if (f == null || !f.isFile()) throw new FileNotFoundException(String.valueOf(uri));
    return ParcelFileDescriptor.open(f, ParcelFileDescriptor.MODE_READ_ONLY);
  }

  @Override public String getType(Uri uri) { return "application/octet-stream"; }

  @Override public Uri insert(Uri uri, ContentValues values) { throw new UnsupportedOperationException(); }

  @Override public int delete(Uri uri, String selection, String[] args) { throw new UnsupportedOperationException(); }

  @Override public int update(Uri uri, ContentValues values, String selection, String[] args) {
    throw new UnsupportedOperationException();
  }
}
