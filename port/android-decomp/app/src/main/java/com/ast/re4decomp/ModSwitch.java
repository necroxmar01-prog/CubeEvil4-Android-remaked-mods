package com.ast.re4decomp;

import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;

/**
 * Mods switched on and off in the menu (wish of the project owner, 09.11.2026: several skins of one character kept,
 * one used). A pack holding the file {@value #OFF} is switched off; the core leaves it out
 * (port/whole/runtime/dvd.cpp applyMods). Only one pack replaces a file: switching one on switches off the others
 * that replace any of its files. Plain java.io, so the tests run without Android (tests/ModSwitchTests.java).
 *
 * Weapons one by one (DevJunior, 11.12.2026: "instalar armas de forma individual y que pueda tener varias
 * activadas"): a weapon's file (em/wepNN.*) of a pack can be switched off on its own: the pack's hidden file
 * {@value #OFF_FILES} lists them (the core leaves them out, dvd.cpp modFolder). Switching a weapon on switches off only
 * that weapon in the other packs; a pack switched on that shares nothing but weapons with others leaves them on and
 * takes just those weapons from them.
 *
 * A model for another weapon (DevJunior, 23.12.2026: "que al hacer click te lleve a otro menú para escoger qué arma va a
 * reemplazar el modelo ... de acuerdo al tipo de arma"): the pack's weapon file is one of its models (models()); assign()
 * puts it on a weapon of its kind or on none. On another weapon than the one it was made for, that weapon's own archive
 * with this model in it (StudioBridge.weaponTake; Maker) lies in the pack's folder "as &lt;model&gt;/em/", one of the
 * folders a pack may hold variants in (dvd.cpp modFolder).
 */
final class ModSwitch {
  static final String OFF = ".off";
  static final String OFF_FILES = ".off-files";
  static final String AS = "as ";

  /** Makes `out`: the disc's weapon `key` ("wep33.drs") with the model of `source`. */
  interface Maker {
    void make(File source, String key, File out) throws IOException;
  }

  /** A weapon file assign() made, not one of the pack's own models. */
  static boolean isMade(String rel) { return rel.toLowerCase(Locale.ROOT).startsWith(AS); }

  private static String madeFolder(String model) {
    String m = model.toLowerCase(Locale.ROOT);
    return AS + m.substring(0, m.lastIndexOf('.')).replace('/', '_') + "/";
  }

  /** The model's file for weapon `key`: its own, or the one assign() makes. */
  static String fileFor(String model, String key) {
    return weaponKey(model).equals(key) ? model.toLowerCase(Locale.ROOT) : madeFolder(model) + "em/" + key;
  }

  /** A pack's weapon models: {path, the weapon it replaces now ("wep33.drs") or ""}, by the weapon each was made for. */
  static List<String[]> models(File pack) {
    List<String[]> out = new ArrayList<>();
    List<String> all = weapons(pack);
    for (String rel : all) {
      if (isMade(rel)) continue;
      String now = fileOn(pack, rel) ? weaponKey(rel) : "";
      for (String made : all) if (made.startsWith(madeFolder(rel)) && fileOn(pack, made)) now = weaponKey(made);
      out.add(new String[] {rel, now});
    }
    java.util.Collections.sort(out, (a, b) -> weaponKey(a[0]).compareTo(weaponKey(b[0])));
    return out;
  }

  /** The pack holds nothing but weapons. */
  static boolean onlyWeapons(File pack) {
    for (String f : files(pack)) if (!isWeapon(f)) return false;
    return true;
  }

  /** The real path of a pack's file named in lower case. */
  static File real(File pack, String rel) throws IOException {
    File at = new File(pack, "files").isDirectory() ? new File(pack, "files") : pack;
    for (String part : rel.split("/")) {
      File next = new File(at, part);
      File[] all = next.exists() ? null : at.listFiles();
      if (all != null) for (File f : all) if (f.getName().equalsIgnoreCase(part)) next = f;
      at = next;
    }
    if (!at.isFile()) throw new IOException("no file " + rel);
    return at;
  }

  /** The model `rel` of a pack replaces the weapon `key` from now on ("" none): what was switched off elsewhere. */
  static List<String> assign(File mods, String name, String rel, String key, Maker maker) throws IOException {
    File pack = pack(mods, name);
    if (!pack.isDirectory()) throw new IOException("no mod " + name);
    rel = rel.toLowerCase(Locale.ROOT);
    String want = key.isEmpty() ? "" : fileFor(rel, key);
    if (!want.isEmpty() && !want.equals(rel)) {
      File base = new File(pack, "files").isDirectory() ? new File(pack, "files") : pack;
      File out = new File(base, want), source = real(pack, rel);
      if (!out.isFile() || out.lastModified() < source.lastModified()) {
        File dir = out.getParentFile(), part = new File(dir, ".part");
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("cannot write " + dir);
        try {
          maker.make(source, key, part);
          if (out.exists() && !out.delete() || !part.renameTo(out)) throw new IOException("cannot write " + out);
        } finally {
          part.delete();
        }
      }
    }
    Set<String> off = offFiles(pack);
    for (String f : weapons(pack)) if (!f.equals(want) && (f.equals(rel) || f.startsWith(madeFolder(rel)))) off.add(f);
    writeOffFiles(pack, off);
    return want.isEmpty() ? new ArrayList<>() : setFile(mods, name, want, true);
  }

  private ModSwitch() {}

  /** The packs from the app's shop (ModShop: in the app's internal folder, enciphered), beside game/mods; null none. Phone
   *  to phone, the other player and the Studio read game/mods alone, so nothing of the shop's leaves by them. */
  static volatile File shop;
  /** game/mods as last asked for (ModStore.dir). */
  static volatile File game;

  /** Every folder of game/mods and of the shop's, whichever of the two `mods` is (null when neither can be read). */
  static File[] all(File mods) {
    File other = shop == null ? null : mods.equals(shop) ? game : shop;
    File[] own = mods.listFiles(), more = other == null ? null : other.listFiles();
    if (own == null || more == null) return own == null ? more : own;
    File[] out = Arrays.copyOf(own, own.length + more.length);
    System.arraycopy(more, 0, out, own.length, more.length);
    // in the packs' name order, whichever folder they are in (as the core takes them)
    Arrays.sort(out, (a, b) -> a.getName().compareTo(b.getName()));
    return out;
  }

  /** The pack `name`, in the shop's folder or in `mods`. */
  static File pack(File mods, String name) {
    File f = shop == null ? null : new File(shop, name);
    if (f != null && f.isDirectory()) return f;
    return new File(shop != null && mods.equals(shop) && game != null ? game : mods, name);
  }

  static boolean fromShop(File pack) { return shop != null && shop.equals(pack.getParentFile()); }

  static boolean isOn(File pack) { return !new File(pack, OFF).exists(); }

  /** The disc paths a pack replaces, lower case ("em/pl08.das"); a pack may hold them in files/. */
  static Set<String> files(File pack) {
    File files = new File(pack, "files");
    Set<String> out = new HashSet<>();
    collect(files.isDirectory() ? files : pack, "", out, 0);
    return out;
  }

  /** Whether a pack that is on holds this file ("melee/fists.dat"), wherever in its folder. */
  static boolean anyHolds(File mods, String rel) {
    File[] all = all(mods);
    if (all == null) return false;
    for (File pack : all) {
      if (!pack.isDirectory() || pack.getName().startsWith(".") || !isOn(pack)) continue;
      for (String f : files(pack)) if (f.equals(rel) || f.endsWith("/" + rel)) return true;
    }
    return false;
  }

  private static void collect(File dir, String rel, Set<String> out, int depth) {
    File[] all = dir.listFiles();
    if (all == null || depth > 16) return;
    for (File f : all) {
      if (f.getName().startsWith(".") || rel.isEmpty() && (ModPack.isInfo(f.getName()) || ModPack.isPicture(f.getName()))) continue;
      String name = rel + f.getName().toLowerCase(Locale.ROOT);
      if (f.isDirectory()) collect(f, name + "/", out, depth + 1);
      else out.add(name);
    }
  }

  /** A weapon's file: em/wepNN.* (a pack's own folder before it allowed). */
  static boolean isWeapon(String rel) {
    String base = rel.substring(rel.lastIndexOf('/') + 1).toLowerCase(Locale.ROOT);
    return base.length() > 6 && base.startsWith("wep") && Character.isLetterOrDigit(base.charAt(3))
        && Character.isLetterOrDigit(base.charAt(4)) && base.charAt(5) == '.';
  }

  /** The disc file a weapon replaces, whatever folders the pack put it in: its file name ("wep04.drs"). */
  static String weaponKey(String rel) { return rel.substring(rel.lastIndexOf('/') + 1).toLowerCase(Locale.ROOT); }

  /** A pack's files switched off one by one (lower case paths as files() gives them). */
  static Set<String> offFiles(File pack) {
    Set<String> out = new HashSet<>();
    File f = new File(pack, OFF_FILES);
    if (!f.isFile()) return out;
    try (java.io.BufferedReader r = new java.io.BufferedReader(new java.io.InputStreamReader(
        new java.io.FileInputStream(f), java.nio.charset.StandardCharsets.UTF_8))) {
      for (String line; (line = r.readLine()) != null;) {
        line = line.trim().toLowerCase(Locale.ROOT);
        if (!line.isEmpty()) out.add(line);
      }
    } catch (IOException ignored) {
      // unreadable: nothing off
    }
    return out;
  }

  private static void writeOffFiles(File pack, Set<String> off) throws IOException {
    File f = new File(pack, OFF_FILES);
    if (off.isEmpty()) {
      if (f.exists() && !f.delete()) throw new IOException("cannot write " + f);
      return;
    }
    List<String> sorted = new ArrayList<>(off);
    java.util.Collections.sort(sorted);
    try (java.io.Writer w = new java.io.OutputStreamWriter(new java.io.FileOutputStream(f),
        java.nio.charset.StandardCharsets.UTF_8)) {
      for (String line : sorted) w.write(line + "\n");
    }
  }

  /** A pack's weapons (their paths, name order). */
  static List<String> weapons(File pack) {
    List<String> out = new ArrayList<>();
    for (String rel : files(pack)) if (isWeapon(rel)) out.add(rel);
    java.util.Collections.sort(out);
    return out;
  }

  /** A pack's file in use: the pack on and the file not switched off. */
  static boolean fileOn(File pack, String rel) { return isOn(pack) && !offFiles(pack).contains(rel.toLowerCase(Locale.ROOT)); }

  /** The files a pack puts in the game now (on, less those switched off). */
  static Set<String> inUse(File pack) {
    Set<String> out = files(pack);
    out.removeAll(offFiles(pack));
    return out;
  }

  private static int depth(String rel) { return rel.length() - rel.replace("/", "").length(); }

  /** Every weapon file of the packs in `mods` (the switched off ones' too): {its name "wep04.drs", pack, path, "1" in
   *  use or "0"}, by weapon, then by pack. Of several in use the game takes one: only that one is "1" (dvd.cpp modFolder:
   *  a pack's own em/ before a folder's, of those the last pack; of folders the first). */
  static List<String[]> weaponSkins(File mods) {
    List<String[]> out = new ArrayList<>();
    File[] all = all(mods);
    if (all == null) return out;
    Arrays.sort(all, (a, b) -> a.getName().compareTo(b.getName()));
    java.util.Map<String, String[]> used = new java.util.HashMap<>();
    for (File pack : all) {
      if (!pack.isDirectory() || pack.getName().startsWith(".")) continue;
      Set<String> off = offFiles(pack);
      for (String rel : weapons(pack)) {
        String[] row = {weaponKey(rel), pack.getName(), rel, "0"};
        out.add(row);
        if (!isOn(pack) || off.contains(rel)) continue;
        String[] was = used.get(row[0]);
        if (was == null || depth(rel) <= 1) used.put(row[0], row);
      }
    }
    for (String[] row : used.values()) row[3] = "1";
    java.util.Collections.sort(out, (a, b) -> a[0].compareTo(b[0]));  // (stable: the packs' order stays)
    return out;
  }

  /** The weapon `key` ("wep04.drs") as on the disc: off in every pack. */
  static void original(File mods, String key) throws IOException {
    for (String[] row : weaponSkins(mods)) if (row[0].equals(key)) setFile(mods, row[1], row[2], false);
  }

  /**
   * One weapon of the pack `name` on or off. On also switches the pack on (as set does) and switches that weapon off
   * in every other pack using it. Returns what was switched off ("pack" or "pack · wepNN.drs").
   */
  static List<String> setFile(File mods, String name, String rel, boolean on) throws IOException {
    File pack = pack(mods, name);
    if (!pack.isDirectory()) throw new IOException("no mod " + name);
    rel = rel.toLowerCase(Locale.ROOT);
    Set<String> off = offFiles(pack);
    List<String> changed = new ArrayList<>();
    String key = weaponKey(rel);
    if (!on) {
      off.add(rel);
      writeOffFiles(pack, off);
      return changed;
    }
    // (DevJunior, 22.12.2026: "escojo dos diferentes y no sale la que yo elegí") a pack that was off comes on with this
    // file alone: until then all its other weapons came on too and took those weapons from the packs chosen before
    File marker = new File(pack, OFF);
    if (marker.exists()) {
      off.addAll(files(pack));
      if (!marker.delete()) throw new IOException("cannot switch on " + name);
    }
    // and its other variants of the same weapon (a collection in folders) go off: the game takes one
    for (String f : files(pack)) if (isWeapon(f) && weaponKey(f).equals(key)) off.add(f);
    off.remove(rel);
    writeOffFiles(pack, off);
    File[] all = all(mods);
    if (all == null) return changed;
    Arrays.sort(all, (a, b) -> a.getName().compareTo(b.getName()));
    for (File other : all) {
      if (!other.isDirectory() || other.getName().startsWith(".") || other.getName().equals(name) || !isOn(other)) {
        continue;
      }
      Set<String> theirsOff = offFiles(other);
      boolean any = false;
      for (String f : files(other)) {
        if (isWeapon(f) && weaponKey(f).equals(key) && theirsOff.add(f)) any = true;
      }
      if (any) {
        writeOffFiles(other, theirsOff);
        changed.add(other.getName() + " · " + key);
      }
    }
    return changed;
  }

  /**
   * Switches the pack `name` in `mods` on or off; on also switches off every other pack that is on and replaces one
   * of its files. Returns those, in name order.
   */
  static List<String> set(File mods, String name, boolean on) throws IOException {
    File pack = pack(mods, name), marker = new File(pack, OFF);
    List<String> off = new ArrayList<>();
    if (!pack.isDirectory()) throw new IOException("no mod " + name);
    if (!on) {
      if (!marker.exists() && !marker.createNewFile()) throw new IOException("cannot switch off " + name);
      return off;
    }
    // the whole pack: its other files again too (setFile leaves them out), one variant of each weapon, and every weapon
    // when none was on
    Set<String> own = offFiles(pack);
    for (String f : offFiles(pack)) if (!isWeapon(f)) own.remove(f);
    List<String> weapons = weapons(pack);
    if (own.containsAll(weapons)) {  // each model for the weapon it was made for
      own.clear();
      for (String f : weapons) if (isMade(f)) own.add(f);
    }
    java.util.Collections.sort(weapons, (a, b) -> depth(a) != depth(b) ? depth(a) - depth(b) : a.compareTo(b));
    Set<String> taken = new HashSet<>();
    for (String f : weapons) if (!own.contains(f) && !taken.add(weaponKey(f))) own.add(f);
    writeOffFiles(pack, own);
    if (marker.exists() && !marker.delete()) throw new IOException("cannot switch on " + name);
    Set<String> mine = inUse(pack);
    Set<String> myWeapons = new HashSet<>();
    for (String f : mine) if (isWeapon(f)) myWeapons.add(weaponKey(f));
    File[] all = all(mods);
    if (all == null) return off;
    Arrays.sort(all, (a, b) -> a.getName().compareTo(b.getName()));
    for (File other : all) {
      if (!other.isDirectory() || other.getName().startsWith(".") || other.getName().equals(name) || !isOn(other)) {
        continue;
      }
      Set<String> theirs = inUse(other);
      // their weapons that are mine too: only those go off (the rest of their pack stays)
      Set<String> weaponsOff = new HashSet<>();
      for (String f : theirs) if (isWeapon(f) && myWeapons.contains(weaponKey(f))) weaponsOff.add(f);
      theirs.removeAll(weaponsOff);
      theirs.retainAll(mine);
      if (!theirs.isEmpty()) {
        if (!new File(other, OFF).createNewFile()) throw new IOException("cannot switch off " + other.getName());
        off.add(other.getName());
      } else if (!weaponsOff.isEmpty()) {
        Set<String> theirsOff = offFiles(other);
        theirsOff.addAll(weaponsOff);
        writeOffFiles(other, theirsOff);
        List<String> keys = new ArrayList<>();
        for (String f : weaponsOff) keys.add(weaponKey(f));
        java.util.Collections.sort(keys);
        off.add(other.getName() + " · " + String.join(", ", keys));
      }
    }
    return off;
  }

  // CubeEvil4 Studio's tuning of a pack (StudioDataProvider: melee/combat.cfg, ganado.cfg, fists.cfg, camera.cfg)
  static final String[] TUNING = {"combat.cfg", "ganado.cfg", "fists.cfg", "camera.cfg"};

  /**
   * The Studio's tuning of the pack `old` that a new copy replaces, carried into `incoming` where it brings none of its
   * own (DevJunior's report 04.12.2026: the combo changed in the Studio, the pack installed again, "nada cambia").
   */
  static void keepTuning(File old, File incoming) {
    for (String name : TUNING) {
      File from = new File(old, "melee/" + name), to = new File(incoming, "melee/" + name);
      if (!from.isFile() || to.exists()) continue;
      File dir = to.getParentFile();
      if (dir != null && !dir.isDirectory() && !dir.mkdirs()) continue;
      try (java.io.InputStream in = new java.io.FileInputStream(from); java.io.OutputStream out = new java.io.FileOutputStream(to)) {
        byte[] buf = new byte[1 << 14];
        for (int n; (n = in.read(buf)) > 0;) out.write(buf, 0, n);
      } catch (IOException e) {
        System.err.println("RE4Mods: keep " + from + ": " + e);
      }
    }
  }

  static boolean delete(File f) {
    File[] all = f.listFiles();
    if (all != null) for (File c : all) delete(c);
    return !f.exists() || f.delete();
  }
}
