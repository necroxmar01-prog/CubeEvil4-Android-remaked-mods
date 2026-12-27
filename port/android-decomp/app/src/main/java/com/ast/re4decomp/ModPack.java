package com.ast.re4decomp;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Locale;

/**
 * A mod pack that knows its version (DevJunior, 26.12.2026: "¿no será más fácil hacer ... un sistema de actualización de
 * mods en la app? ya me estoy empezando a confundir": more than a hundred .zip files, old versions beside the new ones).
 * Such a pack has a file "&lt;id&gt;.cubemod" beside its folders:
 *
 *   name=Ashley Remake
 *   version=5
 *   start=off                         (optional: a new pack of a collection comes switched off)
 *   author=DevParalax                 (optional, for the mod library's card: author, about, kind, details with \\n between lines; ShopCards)
 *   replaces=Old folder;Ashley_v*     (optional: folder names of versions from before; * at the end: any that begin so)
 *
 * install() puts it in place of every version of it: the same id, or a folder it names. The player's choices stay (on or
 * off, the weapons, the Studio's tuning). A .zip whose top folders all have such a file is a collection: what is new
 * comes, what is older is replaced, what is the same stays untouched. A pack without the file works as before.
 * Plain java.io, so the tests run without Android (tests/ModPackTests.java).
 */
final class ModPack {
  static final String EXT = ".cubemod";
  private static final String REPLACED = ".replaced";

  final String id, name;
  final int version;
  final boolean startOff;
  String author = "", about = "", kind = "", details = "";
  final List<String> replaces;

  private ModPack(String id, String name, int version, boolean startOff, List<String> replaces) {
    this.id = id; this.name = name; this.version = version; this.startOff = startOff; this.replaces = replaces;
  }

  /** A pack without the file, as the owner publishes it (ShopPacks): the id from its name, the version counted by the shop. */
  static ModPack of(String id, String name, int version) { return new ModPack(id, name, version, false, new ArrayList<>()); }

  /** What such a pack's file says. */
  String text() { return "name=" + name.replace('\n', ' ').replace('\r', ' ') + "\nversion=" + version + "\n"; }

  /** What install() did. */
  static final class Done {
    enum How { ADDED, UPDATED, SAME }
    final How how;
    final String name;
    final int version;
    final List<String> switchedOff, removed;
    Done(How how, String name, int version, List<String> switchedOff, List<String> removed) {
      this.how = how; this.name = name; this.version = version; this.switchedOff = switchedOff; this.removed = removed;
    }
    String label() { return name + (version > 0 ? " v" + version : ""); }
  }

  static boolean isInfo(String fileName) { return fileName.toLowerCase(Locale.ROOT).endsWith(EXT); }

  /** A picture beside the pack's folders (a mod's screenshot): for the card, not a file of the game. */
  static boolean isPicture(String rel) { return !rel.contains("/") && rel.toLowerCase(Locale.ROOT).matches(".*\\.(jpe?g|png|webp)"); }

  /** The pack's file, null when it has none (or no usable one). */
  static ModPack read(File pack) {
    File[] all = pack.listFiles();
    if (all == null) return null;
    Arrays.sort(all);
    for (File f : all) {
      String file = f.getName();
      if (!f.isFile() || !isInfo(file) || file.startsWith(".") || f.length() > 1 << 16) continue;
      String id = file.substring(0, file.length() - EXT.length()).toLowerCase(Locale.ROOT), name = "";
      int version = 0;
      boolean off = false;
      List<String> replaces = new ArrayList<>();
      String author = "", about = "", kind = "", details = "";
      try (BufferedReader r = new BufferedReader(new InputStreamReader(new FileInputStream(f), StandardCharsets.UTF_8))) {
        for (String line; (line = r.readLine()) != null;) {
          int eq = line.indexOf('=');
          if (eq < 1) continue;
          String key = line.substring(0, eq).trim().toLowerCase(Locale.ROOT), value = line.substring(eq + 1).trim();
          if (key.equals("name")) name = value;
          if (key.equals("author")) author = value;
          if (key.equals("about")) about = value;
          if (key.equals("details")) details = value.replace("\\n", "\n");
          if (key.equals("kind")) kind = value.toLowerCase(Locale.ROOT);
          if (key.equals("start")) off = value.equalsIgnoreCase("off");
          if (key.equals("version") && value.matches("\\d{1,6}")) version = Integer.parseInt(value);
          if (key.equals("replaces")) for (String s : value.split(";")) if (!s.trim().isEmpty()) replaces.add(s.trim());
        }
      } catch (IOException e) {
        continue;
      }
      if (id.isEmpty()) continue;
      ModPack p = new ModPack(id, name.isEmpty() ? pack.getName() : name, version, off, replaces);
      p.author = author; p.about = about; p.kind = kind; p.details = details;
      return p;
    }
    return null;
  }

  /** The packs of an unpacked .zip that is a collection: every folder at its top has the file, two or more. */
  static List<File> collection(File top) {
    List<File> out = new ArrayList<>();
    File[] all = top.listFiles();
    if (all == null) return out;
    Arrays.sort(all);
    for (File f : all) {
      if (f.isFile()) continue;  // (a note beside the folders)
      if (read(f) == null) return new ArrayList<>();
      out.add(f);
    }
    return out.size() > 1 ? out : new ArrayList<>();
  }

  private boolean replaces(String folder) {
    for (String r : replaces) {
      if (r.endsWith("*") ? r.length() > 4 && folder.regionMatches(true, 0, r, 0, r.length() - 1) : folder.equalsIgnoreCase(r)) {
        return true;
      }
    }
    return false;
  }

  /** The installed packs that are a version of this one, the newest first. */
  private List<File> installed(File mods, String folder) {
    List<File> out = new ArrayList<>();
    File[] all = ModSwitch.all(mods);
    if (all == null) return out;
    Arrays.sort(all);
    for (File f : all) {
      if (!f.isDirectory() || f.getName().startsWith(".")) continue;
      ModPack p = read(f);
      if (p != null ? p.id.equals(id) : f.getName().equalsIgnoreCase(folder) || replaces(f.getName())) out.add(f);
    }
    out.sort((a, b) -> version(b) - version(a));
    return out;
  }

  private static int version(File pack) { ModPack p = read(pack); return p == null ? 0 : p.version; }

  /**
   * The unpacked pack `in` (in a hidden folder of `mods`) becomes mods/&lt;folder&gt;, in place of its other versions.
   * `gentle` (a collection): the same or a newer version there stays, an update stays on or off as it was, and a new pack
   * comes on only where it takes no file from one that is on. Otherwise it is switched on.
   */
  static Done install(File mods, File in, String folder, boolean gentle) throws IOException { return install(mods, in, folder, gentle, null); }

  /** `also`: installed packs known to be versions of it as well (ShopPacks.versions); null none. */
  static Done install(File mods, File in, String folder, boolean gentle, List<File> also) throws IOException {
    ModPack p = read(in);
    if (p == null) throw new IOException("no " + EXT + " file");
    List<File> old = p.installed(mods, folder);
    if (also != null) for (File f : also) if (f.isDirectory() && !old.contains(f)) old.add(f);
    old.sort((a, b) -> version(b) - version(a));
    if (gentle && !old.isEmpty() && read(old.get(0)) != null && version(old.get(0)) >= p.version) {
      return new Done(Done.How.SAME, old.get(0).getName(), version(old.get(0)), new ArrayList<>(), new ArrayList<>());
    }
    boolean had = !old.isEmpty(), on = !gentle;
    if (gentle && had) for (File f : old) on |= ModSwitch.isOn(f);
    if (gentle && !had) on = !p.startOff && free(mods, in);
    // the player's choices: from the version in use, else from the newest
    File from = null;
    for (File f : old) if (from == null || !ModSwitch.isOn(from) && ModSwitch.isOn(f)) from = f;
    if (from != null) ShareLink.keep(from, in, 0);
    File off = new File(in, ModSwitch.OFF);
    if (off.exists() && !off.delete()) throw new IOException("cannot write " + off);
    if (!on && !off.createNewFile()) throw new IOException("cannot write " + off);
    // the old ones step aside, come back if the new one cannot take the place, and go when it has
    File aside = new File(mods, REPLACED), target = new File(mods, folder);
    ModSwitch.delete(aside);
    if (had && !aside.mkdirs()) throw new IOException("cannot create " + aside);
    List<String> removed = new ArrayList<>();
    IOException wrong = null;
    List<File> elsewhere = new ArrayList<>();  // (a version in the other folder, of a .zip or of the shop: it goes at the end)
    for (File f : old) {
      if (!mods.equals(f.getParentFile())) { elsewhere.add(f); continue; }
      if (!f.renameTo(new File(aside, f.getName()))) { wrong = new IOException("cannot replace " + f.getName()); break; }
      removed.add(f.getName());
    }
    if (wrong == null && !in.renameTo(target)) wrong = new IOException("cannot create " + target);
    if (wrong != null) {
      for (String n : removed) new File(aside, n).renameTo(new File(mods, n));
      ModSwitch.delete(aside);
      throw wrong;
    }
    ModSwitch.delete(aside);
    for (File f : elsewhere) { ModSwitch.delete(f); removed.add(f.getName()); }
    removed.remove(folder);
    return new Done(had ? Done.How.UPDATED : Done.How.ADDED, folder, p.version,
        on ? ModSwitch.set(mods, folder, true) : new ArrayList<>(), removed);
  }

  /** An update cut off between the two steps (the app closed): the old packs go back. */
  static void recover(File mods) {
    File aside = new File(mods, REPLACED);
    File[] all = aside.listFiles();
    if (all == null) return;
    for (File f : all) {
      ModPack p = read(f);
      boolean there = new File(mods, f.getName()).exists();
      if (!there && p != null) there = !p.installed(mods, f.getName()).isEmpty();
      if (!there) f.renameTo(new File(mods, f.getName()));
    }
    ModSwitch.delete(aside);
  }

  /** No pack that is on replaces a file of this one. */
  private static boolean free(File mods, File in) {
    java.util.Set<String> mine = ModSwitch.files(in);
    File[] all = ModSwitch.all(mods);
    if (all == null) return true;
    for (File f : all) {
      if (!f.isDirectory() || f.getName().startsWith(".") || !ModSwitch.isOn(f)) continue;
      for (String s : ModSwitch.inUse(f)) if (mine.contains(s)) return false;
    }
    return true;
  }
}
