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
  /** A music pack's own list, "&lt;place&gt;\t&lt;file&gt;" a line, beside its music folder (mod_music.cpp re4_mod_music_pack_file). */
  static final String PLACES = ".music-places";
  static final long MAX_BYTES = 256L * 1024 * 1024;

  private MusicStore() {}

  /** The packs' folders, the shop's among them; null when there are none. */
  private static File[] folders(File mods) {
    File[] all = ModSwitch.all(mods);
    return all == null ? null : java.util.Arrays.stream(all).filter(File::isDirectory).toArray(File[]::new);
  }

  private static File pack(File mods) { return new File(mods, PACK); }

  private static String stem(String file) {
    int dot = file.lastIndexOf('.');
    return (dot < 0 ? file : file.substring(0, dot)).toLowerCase(Locale.ROOT);
  }

  /** Every song in the packs switched on, place to what to show for it: the player's own by its name, another's by its
   *  file and pack. */
  static Map<String, String> songs(File mods) {
    Map<String, String> out = new LinkedHashMap<>();
    File[] packs = folders(mods);
    if (packs != null) {
      for (File p : packs) {
        if (p.getName().equals(PACK) || !ModSwitch.isOn(p)) continue;
        for (File m : new File[] {new File(p, "music"), new File(p, "files/music")}) {
          String[] files = m.list();
          if (files == null || new File(m.getParentFile(), PLACES).isFile()) continue;
          for (String f : files) if (!f.startsWith(".")) out.put(stem(f), f + " · " + p.getName());
        }
      }
    }
    if (ModSwitch.isOn(pack(mods))) out.putAll(own(mods));
    if (packs != null) {  // the places picked for a pack's songs win
      for (File p : packs) {
        if (p.getName().equals(PACK) || !ModSwitch.isOn(p) || !listed(p)) continue;
        for (Map.Entry<String, String> e : places(p).entrySet()) out.put(e.getKey(), e.getValue() + " · " + p.getName());
      }
    }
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
    try {
      copy(in, part);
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
    unlist(mods, place, "");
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

  /** The pack's music folder, null without one. */
  private static File music(File pack) {
    for (File m : new File[] {new File(pack, "music"), new File(pack, "files/music")}) if (m.isDirectory()) return m;
    return null;
  }

  private static boolean listed(File pack) {
    File m = music(pack);
    return m != null && new File(m.getParentFile(), PLACES).isFile();
  }

  /** Whether the file is a sound the phone or the core plays, by its first bytes: a downloader's names lie (an AAC file
   *  called .mp3, a song put aside as .bak). */
  static boolean isSong(File f) {
    if (f.getName().startsWith(".") || !f.isFile()) return false;
    byte[] b = new byte[12];
    try (InputStream in = new java.io.FileInputStream(f)) {
      if (in.read(b) < 12) return false;
    } catch (IOException e) {
      return false;
    }
    String s = new String(b, StandardCharsets.ISO_8859_1);
    return s.startsWith("ID3") || s.startsWith("OggS") || s.startsWith("fLaC") || s.startsWith("#!AMR")
        || (s.startsWith("RIFF") && s.endsWith("WAVE")) || s.startsWith("ftyp", 4)
        || ((b[0] & 0xff) == 0xff && (b[1] & 0xe0) == 0xe0)
        || ((b[0] & 0xff) == 0x1a && (b[1] & 0xff) == 0x45 && (b[2] & 0xff) == 0xdf);
  }

  /** The songs of a music pack, by name. */
  static java.util.List<String> tracks(File pack) {
    java.util.List<String> out = new java.util.ArrayList<>();
    File m = music(pack);
    File[] files = m == null ? null : m.listFiles();
    if (files != null) for (File f : files) if (isSong(f)) out.add(f.getName());
    java.util.Collections.sort(out);
    return out;
  }

  static File track(File pack, String file) { return new File(music(pack), file); }

  /** A name music.cpp asks for. */
  static boolean isPlace(String name) {
    return name.matches("battle|explore|interior|title|gameover|merchant|salvador|boss(_[a-z0-9]+)?"
        + "|r[0-9a-f]{3}(_battle|_explore)?|(village|castle|island|mercenaries)(_[a-z]+)?_(battle|explore|interior)");
  }

  /** Where a pack's songs play: place to file; its list, else what the files' names say. */
  static Map<String, String> places(File pack) {
    Map<String, String> out = new java.util.TreeMap<>();
    java.util.List<String> all = tracks(pack);
    if (!listed(pack)) {
      for (String f : all) if (isPlace(stem(f))) out.put(stem(f), f);
      return out;
    }
    try (java.io.BufferedReader r = new java.io.BufferedReader(new java.io.InputStreamReader(
        new java.io.FileInputStream(new File(music(pack).getParentFile(), PLACES)), StandardCharsets.UTF_8))) {
      for (String line; (line = r.readLine()) != null;) {
        int tab = line.indexOf('\t');
        if (tab > 0 && all.contains(line.substring(tab + 1))) out.put(line.substring(0, tab), line.substring(tab + 1));
      }
    } catch (IOException ignored) {
      // nowhere then
    }
    return out;
  }

  /** A pack's song plays at `place` from now on (`on`), or no longer. The last pick counts: the place goes from the
   *  player's own songs and from the other packs' lists. */
  static void assign(File mods, String name, String file, String place, boolean on) throws IOException {
    if (!isPlace(place)) throw new IOException("place " + place);
    File pack = ModSwitch.pack(mods, name);
    if (!tracks(pack).contains(file)) throw new IOException(file);
    Map<String, String> now = places(pack);
    if (on) now.put(place, file); else now.remove(place, file);
    writePlaces(pack, now);
    if (!on) return;
    remove(mods, place);
    unlist(mods, place, name);
  }

  /** Copies a song of the phone into a music pack (DevJunior, 23.12.2026: "que con el mod de música pudieras buscarla en tu
   *  dispositivo"); the name it got there. It plays nowhere until a place is picked: the pack's songs keep theirs. */
  static String add(File mods, String name, String called, InputStream in) throws IOException {
    File pack = ModSwitch.pack(mods, name), dir = music(pack);
    if (dir == null) throw new IOException(name);
    File part = new File(dir, ".part");
    try {
      copy(in, part);
      File probe = new File(dir, "part");
      if (!part.renameTo(probe)) throw new IOException(probe.getPath());
      part = probe;
      // a name every file system and the list take: no separators, no control characters, not hidden
      String file = (called == null ? "" : called).replaceAll("[\\x00-\\x1f/\\\\:*?\"<>|]", "_").trim().replaceAll("^\\.+", "");
      if (!isSong(part)) throw new IOException(file + ": not a song");
      int dot = file.lastIndexOf('.');
      String stem = dot < 0 ? file : file.substring(0, dot), type = dot < 0 ? "" : file.substring(dot);
      if (type.length() > 6) type = "";
      if (stem.length() > 80) stem = stem.substring(0, 80);
      if (stem.isEmpty()) stem = "song";
      file = stem + type;
      File to = new File(dir, file);
      for (int i = 2; to.exists(); i++) to = new File(dir, stem + " (" + i + ")" + type);
      if (!listed(pack)) {
        Map<String, String> now = places(pack);
        now.values().remove("part");
        writePlaces(pack, now);
      }
      if (!part.renameTo(to)) throw new IOException(to.getPath());
      return to.getName();
    } finally {
      part.delete();  // left over from a failure
    }
  }

  private static void copy(InputStream in, File to) throws IOException {
    long total = 0;
    try (OutputStream out = new FileOutputStream(to)) {
      byte[] b = new byte[1 << 16];
      for (int n; (n = in.read(b)) > 0;) {
        total += n;
        if (total > MAX_BYTES) throw new IOException("> " + (MAX_BYTES >> 20) + " MB");
        out.write(b, 0, n);
      }
    }
    if (total == 0) throw new IOException("0 B");
  }

  /** `place` taken out of the packs' lists, but for `except`. */
  private static void unlist(File mods, String place, String except) throws IOException {
    File[] packs = folders(mods);
    if (packs == null) return;
    for (File p : packs) {
      if (p.getName().equals(except) || p.getName().equals(PACK) || !listed(p)) continue;
      Map<String, String> m = places(p);
      if (m.remove(place) != null) writePlaces(p, m);
    }
  }

  private static void writePlaces(File pack, Map<String, String> places) throws IOException {
    StringBuilder s = new StringBuilder();
    for (Map.Entry<String, String> e : places.entrySet()) s.append(e.getKey()).append('\t').append(e.getValue()).append('\n');
    try (OutputStream out = new FileOutputStream(new File(music(pack).getParentFile(), PLACES))) {
      out.write(s.toString().getBytes(StandardCharsets.UTF_8));
    }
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
