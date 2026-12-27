package com.ast.re4decomp;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.FilterInputStream;
import java.io.FilterOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.security.SecureRandom;
import java.util.Arrays;

/**
 * The files of the shop's mods on this device (DevJunior, 26.12.2026: "nadie tendría acceso a esos archivos dentro del
 * dispositivo"): enciphered (ChaCha20, RFC 8439) with a key made here (ShopKeys), so a copy says nothing on another device.
 * "CE4SHOP1", 12 bytes nonce, 12 bytes zero, the contents; the core reads them in place (port/whole/runtime/shop_file.cpp).
 * Plain java.io, so the tests run without Android (tests/ShopTests.java).
 */
final class ShopFile {
  private static final byte[] MAGIC = {'C', 'E', '4', 'S', 'H', 'O', 'P', '1'};
  static final int HEAD = 32;

  private ShopFile() {}

  /** The stream of ChaCha20 from its start on. */
  static final class Cipher {
    private final int[] in = new int[16], x = new int[16];
    private final byte[] block = new byte[64];
    private int at = 64;

    Cipher(byte[] key, byte[] nonce) {
      if (key.length != 32 || nonce.length != 12) throw new IllegalArgumentException("key");
      in[0] = 0x61707865; in[1] = 0x3320646e; in[2] = 0x79622d32; in[3] = 0x6b206574;
      for (int i = 0; i < 8; i++) in[4 + i] = le(key, i * 4);
      for (int i = 0; i < 3; i++) in[13 + i] = le(nonce, i * 4);
    }

    private static int le(byte[] b, int i) {
      return b[i] & 255 | (b[i + 1] & 255) << 8 | (b[i + 2] & 255) << 16 | b[i + 3] << 24;
    }

    private void quarter(int a, int b, int c, int d) {
      x[a] += x[b]; x[d] = Integer.rotateLeft(x[d] ^ x[a], 16);
      x[c] += x[d]; x[b] = Integer.rotateLeft(x[b] ^ x[c], 12);
      x[a] += x[b]; x[d] = Integer.rotateLeft(x[d] ^ x[a], 8);
      x[c] += x[d]; x[b] = Integer.rotateLeft(x[b] ^ x[c], 7);
    }

    private void next() {
      System.arraycopy(in, 0, x, 0, 16);
      for (int i = 0; i < 10; i++) {
        quarter(0, 4, 8, 12); quarter(1, 5, 9, 13); quarter(2, 6, 10, 14); quarter(3, 7, 11, 15);
        quarter(0, 5, 10, 15); quarter(1, 6, 11, 12); quarter(2, 7, 8, 13); quarter(3, 4, 9, 14);
      }
      for (int i = 0; i < 16; i++) {
        int v = x[i] + in[i];
        block[i * 4] = (byte) v; block[i * 4 + 1] = (byte) (v >> 8);
        block[i * 4 + 2] = (byte) (v >> 16); block[i * 4 + 3] = (byte) (v >> 24);
      }
      in[12]++;
      at = 0;
    }

    void apply(byte[] b, int off, int n) {
      for (int i = off; i < off + n; i++) {
        if (at == 64) next();
        b[i] ^= block[at++];
      }
    }
  }

  /** What is written comes to `out` enciphered. */
  static OutputStream writing(OutputStream out, byte[] key) throws IOException {
    byte[] head = new byte[HEAD], nonce = new byte[12];
    new SecureRandom().nextBytes(nonce);
    System.arraycopy(MAGIC, 0, head, 0, 8);
    System.arraycopy(nonce, 0, head, 8, 12);
    out.write(head);
    final Cipher c = new Cipher(key, nonce);
    return new FilterOutputStream(out) {
      private final byte[] one = new byte[1];
      @Override public void write(int b) throws IOException { one[0] = (byte) b; write(one, 0, 1); }
      @Override public void write(byte[] b, int off, int n) throws IOException {
        byte[] copy = Arrays.copyOfRange(b, off, off + n);
        c.apply(copy, 0, n);
        out.write(copy, 0, n);
      }
    };
  }

  static boolean is(File f) {
    byte[] head = new byte[8];
    try (InputStream in = new FileInputStream(f)) {
      return in.read(head) == 8 && Arrays.equals(head, MAGIC);
    } catch (IOException e) {
      return false;
    }
  }

  /** The plain contents of one of these files. */
  static InputStream reading(File f, byte[] key) throws IOException {
    InputStream raw = new FileInputStream(f);
    byte[] head = new byte[HEAD];
    int n = 0;
    for (int k; n < HEAD && (k = raw.read(head, n, HEAD - n)) > 0;) n += k;
    if (n < HEAD || !Arrays.equals(Arrays.copyOf(head, 8), MAGIC)) {
      raw.close();
      throw new IOException("not a file of the shop");
    }
    final Cipher c = new Cipher(key, Arrays.copyOfRange(head, 8, 20));
    return new FilterInputStream(raw) {
      private final byte[] one = new byte[1];
      @Override public int read() throws IOException { return read(one, 0, 1) < 1 ? -1 : one[0] & 255; }
      @Override public int read(byte[] b, int off, int len) throws IOException {
        int got = in.read(b, off, len);
        if (got > 0) c.apply(b, off, got);
        return got;
      }
      @Override public long skip(long want) throws IOException {
        byte[] b = new byte[(int) Math.min(want, 1 << 14)];
        return Math.max(0, read(b, 0, b.length));
      }
      @Override public boolean markSupported() { return false; }
    };
  }

  /** This device's key once ShopKeys has it: for the readers that have no Context. */
  static volatile byte[] key;

  /** The contents of a mod's file, enciphered or not. */
  static InputStream open(File f) throws IOException {
    if (!is(f)) return new FileInputStream(f);
    byte[] k = key;
    if (k == null) throw new IOException("no key for " + f.getName());
    return reading(f, k);
  }

  static void copy(InputStream in, OutputStream out) throws IOException {
    byte[] b = new byte[1 << 16];
    for (int n; (n = in.read(b)) > 0;) out.write(b, 0, n);
  }

  static void decipher(File from, File to, byte[] key) throws IOException {
    try (InputStream in = reading(from, key); OutputStream out = new FileOutputStream(to)) { copy(in, out); }
  }

  static void encipher(File from, File to, byte[] key) throws IOException {
    try (InputStream in = new FileInputStream(from); OutputStream file = new FileOutputStream(to)) {
      OutputStream out = writing(file, key);
      copy(in, out);
      out.flush();
    }
  }

  static String hex(byte[] b) {
    StringBuilder s = new StringBuilder(b.length * 2);
    for (byte v : b) s.append(Character.forDigit(v >> 4 & 15, 16)).append(Character.forDigit(v & 15, 16));
    return s.toString();
  }

  static byte[] unhex(String s) {
    byte[] b = new byte[s.length() / 2];
    for (int i = 0; i < b.length; i++) b[i] = (byte) Integer.parseInt(s.substring(i * 2, i * 2 + 2), 16);
    return b;
  }
}
