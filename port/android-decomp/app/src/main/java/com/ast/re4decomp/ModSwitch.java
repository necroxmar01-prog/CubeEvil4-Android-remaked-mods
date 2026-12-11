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
 */
final class ModSwitch {
  static final String OFF = ".off";
  static final String OFF_FILES = ".off-files";

  private ModSwitch() {}

  static boolean isOn(File pack) { return !new File(pack, OFF).exists(); }

  /** The disc paths a pack replaces, lower case ("em/pl08.das"); a pack may hold them in files/. */
  static Set<String> files(File pack) {
    File files = new File(pack, "files");
    Set<String> out = new HashSet<>();
    collect(files.isDirectory() ? files : pack, "", out, 0);
    return out;
  }

  private static void collect(File dir, String rel, Set<String> out, int depth) {
    File[] all = dir.listFiles();
    if (all == null || depth > 16) return;
    for (File f : all) {
      if (f.getName().startsWith(".")) continue;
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

  /**
   * One weapon of the pack `name` on or off. On also switches the pack on (as set does) and switches that weapon off
   * in every other pack using it. Returns what was switched off ("pack" or "pack · wepNN.drs").
   */
  static List<String> setFile(File mods, String name, String rel, boolean on) throws IOException {
    File pack = new File(mods, name);
    if (!pack.isDirectory()) throw new IOException("no mod " + name);
    rel = rel.toLowerCase(Locale.ROOT);
    Set<String> off = offFiles(pack);
    List<String> changed = new ArrayList<>();
    if (!on) {
      off.add(rel);
      writeOffFiles(pack, off);
      return changed;
    }
    off.remove(rel);
    writeOffFiles(pack, off);
    if (!isOn(pack)) changed.addAll(set(mods, name, true));
    String key = weaponKey(rel);
    File[] all = mods.listFiles();
    if (all == null) return changed;
    Arrays.sort(all);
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
    File pack = new File(mods, name), marker = new File(pack, OFF);
    List<String> off = new ArrayList<>();
    if (!pack.isDirectory()) throw new IOException("no mod " + name);
    if (!on) {
      if (!marker.exists() && !marker.createNewFile()) throw new IOException("cannot switch off " + name);
      return off;
    }
    if (marker.exists() && !marker.delete()) throw new IOException("cannot switch on " + name);
    Set<String> mine = inUse(pack);
    Set<String> myWeapons = new HashSet<>();
    for (String f : mine) if (isWeapon(f)) myWeapons.add(weaponKey(f));
    File[] all = mods.listFiles();
    if (all == null) return off;
    Arrays.sort(all);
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
}
