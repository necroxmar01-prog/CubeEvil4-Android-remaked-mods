package com.ast.re4decomp;

import java.io.BufferedInputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.math.BigInteger;
import java.security.DigestInputStream;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayList;
import java.util.Enumeration;
import java.util.List;
import java.util.Locale;
import java.util.TreeMap;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;
import java.util.zip.ZipInputStream;
import java.util.zip.ZipOutputStream;

/**
 * The shop's packs between the network and the disk: a download goes straight into the enciphered files (ShopFile), never
 * plain onto the storage; and the owner's .zip (one pack or a collection) is parted into the packs to publish. Plain
 * java.io, so the tests run without Android (tests/ShopTests.java).
 */
final class ShopPacks {
  private static final long MAX_BYTES = 5L << 30;

  interface Progress { /** Bytes so far; false: stop. */ boolean at(long bytes); }

  private ShopPacks() {}

  static MessageDigest sha256() {
    try { return MessageDigest.getInstance("SHA-256"); }
    catch (NoSuchAlgorithmException e) { throw new IllegalStateException(e); }
  }

  /** SEQUENCE { INTEGER r, INTEGER s } as the two numbers side by side. */
  static String rs(byte[] der) {
    int at = (der[1] & 128) != 0 ? 2 + (der[1] & 127) : 2;
    StringBuilder out = new StringBuilder();
    for (int i = 0; i < 2; i++) {
      int n = der[at + 1] & 255;
      String h = new BigInteger(1, java.util.Arrays.copyOfRange(der, at + 2, at + 2 + n)).toString(16);
      for (int k = h.length(); k < 64; k++) out.append('0');
      out.append(h);
      at += 2 + n;
    }
    return out.toString();
  }

  /** "a/b" safe below a folder, null for what is left out (hidden files, ".."). */
  private static String safe(String entry) {
    StringBuilder rel = new StringBuilder();
    for (String part : entry.replace('\\', '/').split("/")) {
      if (part.isEmpty() || part.equals(".")) continue;
      if (part.startsWith(".") || part.equals("__MACOSX")) return null;
      for (char c : part.toCharArray()) if (c < 0x20 || ":*?\"<>|".indexOf(c) >= 0) return null;
      if (rel.length() > 0) rel.append('/');
      rel.append(part);
    }
    return rel.length() == 0 ? null : rel.toString();
  }

  /** Every file of the packs in `shop` that is still plain is enciphered in place (music and radio portraits were plain until
   *  26.12.2026); not the .cubemod and the app's own hidden notes. How many. */
  static int shut(File shop, byte[] key) throws IOException {
    int n = 0;
    File[] packs = shop.listFiles(File::isDirectory);
    if (packs != null) for (File p : packs) if (!p.getName().startsWith(".")) n += shut(p, true, key);
    return n;
  }
  private static int shut(File dir, boolean top, byte[] key) throws IOException {
    int n = 0;
    File[] all = dir.listFiles();
    if (all != null) for (File f : all) {
      if (f.getName().startsWith(".")) continue;
      if (f.isDirectory()) { n += shut(f, false, key); continue; }
      if (top && ModPack.isInfo(f.getName()) || ShopFile.is(f)) continue;
      File part = new File(dir, "." + f.getName() + ".part");
      ShopFile.encipher(f, part, key);
      if (!part.renameTo(f)) { part.delete(); throw new IOException("cannot replace " + f.getName()); }
      n++;
    }
    return n;
  }

  /** The .cubemod alone: name and number for the menu. */
  private static boolean plain(String rel) {
    String in = rel.substring(rel.indexOf('/') + 1).toLowerCase(Locale.ROOT);
    return !in.contains("/") && ModPack.isInfo(in);
  }

  /** `gentle` as ModPack.install takes it (several at once): a new one comes on only where it takes nothing from another.
   *  The pack in the .zip `raw` (one folder with its .cubemod) into the shop's folder; the zip must be the one named. */
  static ModPack.Done install(InputStream raw, String sha, long size, File shop, byte[] key, boolean gentle, Progress progress) throws IOException {
    return install(raw, sha, size, shop, key, gentle, progress, null);
  }

  // ---- which of the installed packs is which mod of the shop ----

  /**
   * The installed packs that are a version of the card's mod (DevJunior, 27.12.2026: "no detecta mis mods instalados
   * actualmente para actualizar"): those with its id, and those that came by hand before packs had an id, or under another
   * one, by their name ("Remake_Hierbas_v2" is "Remake Hierbas"). One that carries the id of another card is that one's.
   */
  static List<File> versions(ShopCards.Card c, List<ShopCards.Card> cards, File[] packs) {
    List<File> out = new ArrayList<>();
    if (packs == null) return out;
    String name = id(c.name);
    for (File f : packs) {
      if (!f.isDirectory() || f.getName().startsWith(".")) continue;
      ModPack p = ModPack.read(f);
      if (p != null && p.id.equals(c.id)) { out.add(f); continue; }
      boolean others = false;
      if (p != null) for (ShopCards.Card o : cards) others |= o.id.equals(p.id);
      if (others) continue;
      String folder = f.getName().equals("Z9JKLY5RU0JKH0ZKRIJIB7VRJ FBX") ? "ashley-remake" : id(title(f.getName()));  // (Ashley Remake v1 to v3 came so)
      String own = p == null ? folder : id(title(p.name));
      if (folder.equals(name) || folder.equals(c.id) || own.equals(name) || own.equals(c.id)) out.add(f);
    }
    return out;
  }

  /** A pack's version: what it says, else the number at its folder's end ("..._v67"), else 0. */
  static int version(File pack) {
    ModPack p = ModPack.read(pack);
    if (p != null && p.version > 0) return p.version;
    java.util.regex.Matcher m = java.util.regex.Pattern.compile("(?i)[ _-]v(\\d{1,6})$").matcher(pack.getName());
    return m.find() ? Integer.parseInt(m.group(1)) : 0;
  }

  /** The cards that are installed: the id to the newest version here, 0 one that says none. */
  static java.util.Map<String, Integer> have(List<ShopCards.Card> cards, File[] packs) {
    java.util.Map<String, Integer> out = new java.util.HashMap<>();
    for (ShopCards.Card c : cards) for (File f : versions(c, cards, packs)) out.merge(c.id, version(f), Math::max);
    return out;
  }

  /** `also` as ModPack.install takes it. */
  static ModPack.Done install(InputStream raw, String sha, long size, File shop, byte[] key, boolean gentle, Progress progress, List<File> also)
      throws IOException {
    if (!shop.isDirectory() && !shop.mkdirs()) throw new IOException("cannot create " + shop);
    File staging = new File(shop, ".incoming");
    ModSwitch.delete(staging);
    if (!staging.mkdirs()) throw new IOException("cannot create " + staging);
    try {
      DigestInputStream in = new DigestInputStream(new BufferedInputStream(raw, 1 << 16), sha256());
      long[] read = {0};
      InputStream counted = new java.io.FilterInputStream(in) {
        private long told;
        private void more(long n) throws IOException {
          if (n > 0) read[0] += n;
          if (read[0] > size) throw new IOException("damaged download");
          if (read[0] - told < 1 << 18) return;
          told = read[0];
          if (progress != null && !progress.at(told)) throw new java.io.InterruptedIOException("stopped");
        }
        @Override public int read() throws IOException { int v = super.read(); if (v >= 0) more(1); return v; }
        @Override public int read(byte[] b, int off, int n) throws IOException { int g = super.read(b, off, n); more(g); return g; }
        @Override public long skip(long n) throws IOException { byte[] b = new byte[(int) Math.min(n, 1 << 14)]; return Math.max(0, read(b, 0, b.length)); }
      };
      ZipInputStream zip = new ZipInputStream(counted);
      long bytes = 0;
      byte[] buf = new byte[1 << 16];
      for (ZipEntry e; (e = zip.getNextEntry()) != null;) {
        String rel = e.isDirectory() ? null : safe(e.getName());
        if (rel == null) continue;
        File out = new File(staging, rel), dir = out.getParentFile();
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("cannot create " + dir);
        try (OutputStream file = new FileOutputStream(out)) {
          OutputStream o = plain(rel) ? file : ShopFile.writing(file, key);
          for (int n; (n = zip.read(buf)) > 0;) {
            if ((bytes += n) > MAX_BYTES) throw new IOException("the mod is larger than 5 GB");
            o.write(buf, 0, n);
          }
          o.flush();
        }
      }
      while (counted.read(buf) > 0) { /* the zip's table at the end counts for the sum */ }
      if (read[0] != size || !ShopFile.hex(in.getMessageDigest().digest()).equals(sha)) throw new IOException("damaged download");
      File[] top = staging.listFiles();
      if (top == null || top.length != 1 || !top[0].isDirectory() || ModPack.read(top[0]) == null) throw new IOException("no mod pack in it");
      return ModPack.install(shop, top[0], top[0].getName(), gentle, also);
    } finally {
      ModSwitch.delete(staging);
    }
  }

  /** One pack of the owner's .zip, ready to go up. */
  static final class Ready {
    final String id, name;
    final int version;
    final File zip;
    final String sha;
    Ready(String id, String name, int version, File zip, String sha) {
      this.id = id; this.name = name; this.version = version; this.zip = zip; this.sha = sha;
    }
  }

  /** The files of a .zip, or of a pack's folder on this phone; the names as safe() makes them. */
  private static final class Files implements java.io.Closeable {
    private final ZipFile zip;
    final TreeMap<String, Object> all = new TreeMap<>();
    long bytes;
    Files(File f) throws IOException {
      zip = f.isDirectory() ? null : new ZipFile(f);
      if (zip == null) { walk(f, ""); return; }
      for (Enumeration<? extends ZipEntry> es = zip.entries(); es.hasMoreElements();) {
        ZipEntry e = es.nextElement();
        String rel = e.isDirectory() ? null : safe(e.getName());
        if (rel != null) { all.put(rel, e); bytes += Math.max(0, e.getSize()); }
      }
    }
    private void walk(File dir, String below) {
      File[] files = dir.listFiles();
      if (files != null) for (File f : files) {
        String rel = safe(below + f.getName());
        // (hidden: the app's own notes; "as <model>": made here for another weapon, ModSwitch.assign)
        if (rel == null || f.isDirectory() && below.isEmpty() && f.getName().startsWith("as ")) continue;
        if (f.isDirectory()) walk(f, rel + "/"); else { all.put(rel, f); bytes += f.length(); }
      }
    }
    InputStream open(String rel) throws IOException {
      Object o = all.get(rel);
      return zip == null ? new BufferedInputStream(new java.io.FileInputStream((File) o), 1 << 16) : zip.getInputStream((ZipEntry) o);
    }
    long time(String rel) { Object o = all.get(rel); return zip == null ? ((File) o).lastModified() : ((ZipEntry) o).getTime(); }
    @Override public void close() throws IOException { if (zip != null) zip.close(); }
  }

  /** A mod that is installed on this phone (a folder of game/mods), as one to publish; null: nothing of the game in it. */
  static Found of(File pack) throws IOException {
    ModPack p = ModPack.read(pack);
    boolean plain = p == null || p.version <= 0;
    String name = title(pack.getName());
    Found f = new Found(pack, "", plain ? name : pack.getName(), plain ? ModPack.of(id(name), name, 0) : p, plain);
    try (Files files = new Files(pack)) {
      boolean any = false;
      for (String rel : files.all.keySet()) any |= rel.contains("/");
      if (!any) return null;
      look(f, new ArrayList<>(files.all.keySet()));
      f.bytes = files.bytes;
    }
    return f;
  }

  /** A pack in a .zip of the owner's: the files below `root` ("" the whole .zip), called `folder` when it goes up. */
  static final class Found {
    /** The .zip, or the pack's folder on this phone. */
    final File zip;
    /** What it takes unpacked, 0 not known. */
    long bytes;
    final String root, folder;
    /** Its own file's word, or (`plain`: it has none) an id and a name made from the folder's, version 0. */
    final ModPack pack;
    final boolean plain;
    /** What it is by its files (ShopCards.kind), and the .zip's entry with its picture (null none). */
    String kind = "", picture;
    /** All its pictures, in the order of their names: the page's. */
    List<String> pictures = new ArrayList<>();
    Found(File zip, String root, String folder, ModPack pack, boolean plain) {
      this.zip = zip; this.root = root; this.folder = folder; this.pack = pack; this.plain = plain;
    }
    /** The same with another word on its id and name. */
    Found as(ModPack p) {
      Found f = new Found(zip, root, folder, p, plain);
      f.kind = kind; f.picture = picture; f.pictures = pictures; f.bytes = bytes;
      return f;
    }
  }

  // the folders of the disc and of the app's own additions: what lies above one of them is a mod
  private static boolean gameFolder(String part) {
    String l = part.toLowerCase(Locale.ROOT);
    return l.matches("st\\d|r\\d{3}|em|evd|event|etc|files|bio4|items|melee|mnt|movie|music|codec|snd|sound|ss|voice");
  }

  /** "Mi Mod_v3" is a version of "Mi Mod". */
  static String title(String folder) {
    String t = folder.replaceAll("(?i)[ _-]+v\\d+([._]\\d+)*$", "").replace('_', ' ').trim();
    return t.isEmpty() ? folder : t.length() > 60 ? t.substring(0, 60).trim() : t;
  }

  /** The shop's id for a name: a-z, 0-9 and "-"; a name in another script gets its sum. */
  static String id(String name) {
    String t = java.text.Normalizer.normalize(name, java.text.Normalizer.Form.NFD).replaceAll("\\p{M}+", "").toLowerCase(Locale.ROOT)
        .replaceAll("[^a-z0-9]+", "-").replaceAll("^-+|-+$", "");
    if (t.length() > 60) t = t.substring(0, 60).replaceAll("-+$", "");
    if (t.length() > 1) return t;
    return "mod-" + ShopFile.hex(sha256().digest(name.getBytes(java.nio.charset.StandardCharsets.UTF_8))).substring(0, 12);
  }

  /**
   * Every mod of `zip` (picked under the name `zipName`), by folder. A folder at the top with its .cubemod is one, with the
   * version it says. Any other mod needs no such file (DevJunior, 26.12.2026: "quiero subir mis mods que yo tengo"): the
   * folder that holds the game's own (em, Evd, ss ...), however deep, or the whole .zip when they lie at its top.
   */
  static List<Found> find(File zip, String zipName, File work) throws IOException {
    TreeMap<String, Found> out = new TreeMap<>();
    List<String> files = new ArrayList<>();
    try (ZipFile z = new ZipFile(zip)) {
      for (Enumeration<? extends ZipEntry> all = z.entries(); all.hasMoreElements();) {
        ZipEntry e = all.nextElement();
        String rel = e.isDirectory() ? null : safe(e.getName());
        if (rel == null) continue;
        files.add(rel);
        int cut = rel.indexOf('/');
        if (cut < 0 || rel.indexOf('/', cut + 1) >= 0 || !ModPack.isInfo(rel) || e.getSize() > 1 << 16) continue;
        File dir = new File(work, ".info");
        ModSwitch.delete(dir);
        if (!dir.mkdirs()) throw new IOException("cannot create " + dir);
        try (InputStream in = z.getInputStream(e); OutputStream o = new FileOutputStream(new File(dir, rel.substring(cut + 1)))) {
          ShopFile.copy(in, o);
        }
        ModPack p = ModPack.read(dir);
        ModSwitch.delete(dir);
        String folder = rel.substring(0, cut);
        if (p != null && p.version > 0) out.put(folder, new Found(zip, folder, folder, p, false));
      }
    }
    java.util.TreeSet<String> roots = new java.util.TreeSet<>();
    for (String rel : files) {
      int cut = rel.indexOf('/');
      if (cut < 0 || out.containsKey(rel.substring(0, cut))) continue;
      StringBuilder root = new StringBuilder();
      String[] parts = rel.split("/");
      for (int i = 0; i < parts.length - 1; i++) {
        if (gameFolder(parts[i])) { roots.add(root.toString()); break; }
        if (root.length() > 0) root.append('/');
        root.append(parts[i]);
      }
    }
    String whole = zipName.toLowerCase(Locale.ROOT).endsWith(".zip") ? zipName.substring(0, zipName.length() - 4) : zipName;
    if (safe(whole) == null || whole.contains("/")) whole = "Mod";
    for (String root : roots) {
      String folder = title(root.isEmpty() ? whole : root.substring(root.lastIndexOf('/') + 1));
      if (out.containsKey(folder)) folder = title(root.isEmpty() ? whole + " 2" : root.replace('/', ' '));
      if (!out.containsKey(folder)) out.put(folder, new Found(zip, root, folder, ModPack.of(id(folder), folder, 0), true));
    }
    for (Found f : out.values()) look(f, files);
    return new ArrayList<>(out.values());
  }

  /** Its pictures and its kind, from the names of all files. */
  private static void look(Found f, List<String> files) {
    String below = f.root.isEmpty() ? "" : f.root + "/";
    List<String> mine = new ArrayList<>();
    for (String rel : files) {
      if (!rel.startsWith(below)) continue;
      String in = rel.substring(below.length());
      if (!ModPack.isPicture(in)) { mine.add(in); continue; }
      f.pictures.add(rel);
      if (f.picture == null || in.toLowerCase(Locale.ROOT).startsWith(f.pack.id + ".")) f.picture = rel;
    }
    java.util.Collections.sort(f.pictures);
    if (f.picture != null) { f.pictures.remove(f.picture); f.pictures.add(0, f.picture); }  // (the card's first)
    f.kind = f.pack.kind.isEmpty() ? ShopCards.kind(mine) : f.pack.kind;
  }

  /** The picture's bytes, null without one or with one too large. */
  static byte[] picture(Found f, String picture) throws IOException {
    if (picture == null) return null;
    try (Files z = new Files(f.zip)) {
      if (!z.all.containsKey(picture)) return null;
      java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream();
      byte[] b = new byte[1 << 16];
      try (InputStream in = z.open(picture)) {
        for (int n; (n = in.read(b)) > 0;) { out.write(b, 0, n); if (out.size() > 24 << 20) return null; }
      }
      return out.toByteArray();
    }
  }

  /** The pack `f` as a .zip of its own in `work`, as `version`: the same files give the same .zip. */
  static Ready part(Found f, int version, File work) throws IOException {
    File out = new File(work, "publish.zip");
    MessageDigest sum = sha256();
    String below = f.root.isEmpty() ? "" : f.root + "/";
    ModPack p = f.plain ? ModPack.of(f.pack.id, f.pack.name, version) : f.pack;
    try (Files z = new Files(f.zip); ZipOutputStream o = new ZipOutputStream(new java.security.DigestOutputStream(
        new java.io.BufferedOutputStream(new FileOutputStream(out), 1 << 16), sum))) {
      TreeMap<String, String> mine = new TreeMap<>();
      for (String full : z.all.keySet()) {
        if (!full.startsWith(below)) continue;
        String rel = full.substring(below.length());
        if (ModPack.isPicture(rel)) continue;
        if (f.plain && !rel.contains("/") && ModPack.isInfo(rel)) continue;  // (one without a version: ours takes its place)
        mine.put(rel, full);
      }
      if (f.plain) {
        ZipEntry to = new ZipEntry(f.folder + "/" + p.id + ModPack.EXT);
        to.setTime(EPOCH);
        o.putNextEntry(to);
        o.write(p.text().getBytes(java.nio.charset.StandardCharsets.UTF_8));
        o.closeEntry();
      }
      for (java.util.Map.Entry<String, String> e : mine.entrySet()) {
        ZipEntry to = new ZipEntry(f.folder + "/" + e.getKey());
        to.setTime(f.plain ? EPOCH : z.time(e.getValue()));
        o.putNextEntry(to);
        try (InputStream in = z.open(e.getValue())) { ShopFile.copy(in, o); }
        o.closeEntry();
      }
    }
    return new Ready(p.id, p.name, p.version, out, ShopFile.hex(sum.digest()));
  }
  private static final long EPOCH = new java.util.GregorianCalendar(2026, 0, 1).getTimeInMillis();
}
