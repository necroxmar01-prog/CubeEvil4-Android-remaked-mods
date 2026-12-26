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
  private static final long MAX_BYTES = 1L << 30;
  /** What the app's own players read (Android's decoders take no enciphered file): plain, in the app's internal folder. */
  private static final String[] PLAIN = {"music/", "codec/"};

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

  private static boolean plain(String rel) {
    String in = rel.substring(rel.indexOf('/') + 1).toLowerCase(Locale.ROOT);
    if (in.startsWith("files/")) in = in.substring(6);
    for (String p : PLAIN) if (in.startsWith(p)) return true;
    return !in.contains("/") && ModPack.isInfo(in);
  }

  /** `gentle` as ModPack.install takes it (several at once): a new one comes on only where it takes nothing from another.
   *  The pack in the .zip `raw` (one folder with its .cubemod) into the shop's folder; the zip must be the one named. */
  static ModPack.Done install(InputStream raw, String sha, long size, File shop, byte[] key, boolean gentle, Progress progress) throws IOException {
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
            if ((bytes += n) > MAX_BYTES) throw new IOException("the mod is larger than 1 GB");
            o.write(buf, 0, n);
          }
          o.flush();
        }
      }
      while (counted.read(buf) > 0) { /* the zip's table at the end counts for the sum */ }
      if (read[0] != size || !ShopFile.hex(in.getMessageDigest().digest()).equals(sha)) throw new IOException("damaged download");
      File[] top = staging.listFiles();
      if (top == null || top.length != 1 || !top[0].isDirectory() || ModPack.read(top[0]) == null) throw new IOException("no mod pack in it");
      return ModPack.install(shop, top[0], top[0].getName(), gentle);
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

  /** Every pack (a top folder with its .cubemod) of `zip`: folder to what its file says. */
  static TreeMap<String, ModPack> packs(File zip, File work) throws IOException {
    TreeMap<String, ModPack> out = new TreeMap<>();
    try (ZipFile z = new ZipFile(zip)) {
      for (Enumeration<? extends ZipEntry> all = z.entries(); all.hasMoreElements();) {
        ZipEntry e = all.nextElement();
        String rel = e.isDirectory() ? null : safe(e.getName());
        int cut = rel == null ? -1 : rel.indexOf('/');
        if (cut < 0 || rel.indexOf('/', cut + 1) >= 0 || !ModPack.isInfo(rel) || e.getSize() > 1 << 16) continue;
        File dir = new File(work, ".info");
        ModSwitch.delete(dir);
        if (!dir.mkdirs()) throw new IOException("cannot create " + dir);
        try (InputStream in = z.getInputStream(e); OutputStream o = new FileOutputStream(new File(dir, rel.substring(cut + 1)))) {
          ShopFile.copy(in, o);
        }
        ModPack p = ModPack.read(dir);
        ModSwitch.delete(dir);
        if (p != null && p.version > 0) out.put(rel.substring(0, cut), p);
      }
    }
    return out;
  }

  /** The folder `folder` of the owner's zip as a .zip of its own in `work`. */
  static Ready part(File zip, String folder, ModPack p, File work) throws IOException {
    File out = new File(work, "publish.zip");
    MessageDigest sum = sha256();
    try (ZipFile z = new ZipFile(zip); ZipOutputStream o = new ZipOutputStream(new java.security.DigestOutputStream(
        new java.io.BufferedOutputStream(new FileOutputStream(out), 1 << 16), sum))) {
      List<ZipEntry> mine = new ArrayList<>();
      for (Enumeration<? extends ZipEntry> all = z.entries(); all.hasMoreElements();) {
        ZipEntry e = all.nextElement();
        String rel = e.isDirectory() ? null : safe(e.getName());
        if (rel != null && rel.startsWith(folder + "/")) mine.add(e);
      }
      for (ZipEntry e : mine) {
        ZipEntry to = new ZipEntry(safe(e.getName()));
        to.setTime(e.getTime());
        o.putNextEntry(to);
        try (InputStream in = z.getInputStream(e)) { ShopFile.copy(in, o); }
        o.closeEntry();
      }
    }
    return new Ready(p.id, p.name, p.version, out, ShopFile.hex(sum.digest()));
  }
}
