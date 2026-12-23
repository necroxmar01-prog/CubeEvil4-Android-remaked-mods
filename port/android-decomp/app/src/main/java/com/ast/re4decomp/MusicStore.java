package com.ast.re4decomp;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.LinkedHashMap;
import java.util.Locale;
import java.util.Map;

/**
 * The player's own songs by place (DevJunior, 23.12.2026: "una mejora para el mod de música para que pueda editar las
 * canciones de más lugares y zonas"), picked in the menu (CoreMenu, "Songs by place"). They make a mod pack of their
 * own, game/mods/{@value #PACK}/music/&lt;place&gt;.&lt;type&gt;, which wins over the other packs' songs
 * (port/whole/runtime/mod_music.cpp); the places' names are music.cpp's (port/docs/music-mod.md). The pack's hidden file
 * {@value #NAMES} keeps what the picked files were called. Plain java.io, tested without Android
 * (tests/MusicStoreTests.java).
 */
final class MusicStore {
  static final String PACK = "My music";
  static final String NAMES = ".songs";
  static final long MAX_BYTES = 256L * 1024 * 1024;

  private MusicStore() {}

  private static File pack(File mods) { return new File(mods, PACK); }

  private static String stem(String file) {
    int dot = file.lastIndexOf('.');
    return (dot < 0 ? file : file.substring(0, dot)).toLowerCase(Locale.ROOT);
  }

  /** Every song in the packs switched on, place to what to show for it: the player's own by its name, another's by its
   *  file and pack. */
  static Map<String, String> songs(File mods) {
    Map<String, String> out = new LinkedHashMap<>();
    File[] packs = mods.listFiles(File::isDirectory);
    if (packs != null) {
      for (File p : packs) {
        if (p.getName().equals(PACK) || !ModSwitch.isOn(p)) continue;
        for (File m : new File[] {new File(p, "music"), new File(p, "files/music")}) {
          String[] files = m.list();
          if (files == null) continue;
          for (String f : files) if (!f.startsWith(".")) out.put(stem(f), f + " · " + p.getName());
        }
      }
    }
    if (ModSwitch.isOn(pack(mods))) out.putAll(own(mods));
    return out;
  }

  /** The player's own songs: place to the picked file's name. */
  static Map<String, String> own(File mods) {
    Map<String, String> names = readNames(mods), out = new LinkedHashMap<>();
    String[] files = new File(pack(mods), "music").list();
    if (files == null) return out;
    for (String f : files) {
      if (f.startsWith(".")) continue;
      String place = stem(f);
      out.put(place, names.containsKey(place) ? names.get(place) : f);
    }
    return out;
  }

  /** Copies `in` as the song of `place`; `name` is what the file is called (its type and what the menu shows). */
  static void set(File mods, String place, String name, InputStream in) throws IOException {
    if (!place.matches("[a-z0-9_]{1,60}")) throw new IOException("place " + place);
    File dir = new File(pack(mods), "music");
    if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException(dir.getPath());
    File part = new File(dir, ".part");
    long total = 0;
    try (OutputStream out = new FileOutputStream(part)) {
      byte[] b = new byte[1 << 16];
      for (int n; (n = in.read(b)) > 0;) {
        total += n;
        if (total > MAX_BYTES) throw new IOException("> " + (MAX_BYTES >> 20) + " MB");
        out.write(b, 0, n);
      }
      if (total == 0) throw new IOException("0 B");
    } catch (IOException e) {
      part.delete();
      throw e;
    }
    String type = name == null || name.lastIndexOf('.') < 0 ? "" : name.substring(name.lastIndexOf('.') + 1);
    type = type.toLowerCase(Locale.ROOT).replaceAll("[^a-z0-9]", "");
    deleteSong(dir, place);
    File to = new File(dir, place + "." + (type.isEmpty() || type.length() > 5 ? "audio" : type));
    if (!part.renameTo(to)) {
      part.delete();
      throw new IOException(to.getPath());
    }
    new File(pack(mods), ModSwitch.OFF).delete();  // picked: the pack counts again
    Map<String, String> names = readNames(mods);
    names.put(place, name == null || name.trim().isEmpty() ? to.getName() : name.replaceAll("[\\t\\r\\n]", " ").trim());
    writeNames(mods, names);
  }

  /** The player's song of `place` goes; false when there is none. */
  static boolean remove(File mods, String place) throws IOException {
    boolean gone = deleteSong(new File(pack(mods), "music"), place);
    Map<String, String> names = readNames(mods);
    if (names.remove(place) != null) writeNames(mods, names);
    return gone;
  }

  private static boolean deleteSong(File dir, String place) {
    boolean gone = false;
    File[] files = dir.listFiles();
    if (files == null) return false;
    for (File f : files) if (!f.getName().startsWith(".") && stem(f.getName()).equals(place)) gone |= f.delete();
    return gone;
  }

  private static Map<String, String> readNames(File mods) {
    Map<String, String> out = new LinkedHashMap<>();
    File f = new File(pack(mods), NAMES);
    if (!f.isFile()) return out;
    try (java.io.BufferedReader r = new java.io.BufferedReader(new java.io.InputStreamReader(
        new java.io.FileInputStream(f), StandardCharsets.UTF_8))) {
      for (String line; (line = r.readLine()) != null;) {
        int tab = line.indexOf('\t');
        if (tab > 0) out.put(line.substring(0, tab), line.substring(tab + 1));
      }
    } catch (IOException ignored) {
      // the files' own names then
    }
    return out;
  }

  private static void writeNames(File mods, Map<String, String> names) throws IOException {
    StringBuilder s = new StringBuilder();
    for (Map.Entry<String, String> e : names.entrySet()) s.append(e.getKey()).append('\t').append(e.getValue()).append('\n');
    try (OutputStream out = new FileOutputStream(new File(pack(mods), NAMES))) {
      out.write(s.toString().getBytes(StandardCharsets.UTF_8));
    }
  }
}
