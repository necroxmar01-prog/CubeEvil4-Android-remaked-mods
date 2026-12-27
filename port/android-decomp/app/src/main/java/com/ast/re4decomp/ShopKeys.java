package com.ast.re4decomp;

import android.content.Context;
import android.content.SharedPreferences;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.Log;
import java.io.File;
import java.io.IOException;
import java.security.GeneralSecurityException;
import java.security.KeyPairGenerator;
import java.security.KeyStore;
import java.security.PrivateKey;
import java.security.SecureRandom;
import java.security.Signature;
import java.security.spec.ECGenParameterSpec;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

/**
 * This device's keys for the mod shop, in Android's Keystore, which gives none of them away: one signs every request (who
 * this phone is, port/shop/worker.js), one wraps the key of the shop's files on this device (ShopFile).
 */
final class ShopKeys {
  private static final String TAG = "RE4Shop", STORE = "AndroidKeyStore", SIGN = "ce4.shop.phone", WRAP = "ce4.shop.files";
  private static final String PREFS = "shop", FILE_KEY = "fileKey";
  private static byte[] fileKey;

  private ShopKeys() {}

  /** The shop's packs: in the app's internal folder, which no computer and no file manager gets to see. */
  static File folder(Context c) { return new File(c.getNoBackupFilesDir(), "shop"); }

  private static KeyStore store() throws GeneralSecurityException, IOException {
    KeyStore s = KeyStore.getInstance(STORE);
    s.load(null);
    return s;
  }

  /** The key of the shop's files; made at the first call. When Android lost the key around it (a reset of the screen lock
   *  on some devices), a new one: the packs so far are of no use any more and go, the shop offers them again. */
  static synchronized byte[] fileKey(Context c) throws IOException {
    if (fileKey != null) return fileKey;
    SharedPreferences p = c.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
    String kept = p.getString(FILE_KEY, "");
    try {
      KeyStore s = store();
      if (kept.length() == 24 + 96 && s.containsAlias(WRAP)) {
        try {
          byte[] b = ShopFile.unhex(kept);
          Cipher open = Cipher.getInstance("AES/GCM/NoPadding");
          open.init(Cipher.DECRYPT_MODE, (SecretKey) s.getKey(WRAP, null), new GCMParameterSpec(128, b, 0, 12));
          return fileKey = ShopFile.key = open.doFinal(b, 12, b.length - 12);
        } catch (GeneralSecurityException | RuntimeException e) {
          Log.w(TAG, "the shop's key is lost, its packs go: " + e);
        }
      }
      ModSwitch.delete(folder(c));
      KeyGenerator g = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, STORE);
      g.init(new KeyGenParameterSpec.Builder(WRAP, KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
          .setBlockModes(KeyProperties.BLOCK_MODE_GCM).setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
          .setKeySize(256).build());
      byte[] key = new byte[32];
      new SecureRandom().nextBytes(key);
      Cipher shut = Cipher.getInstance("AES/GCM/NoPadding");
      shut.init(Cipher.ENCRYPT_MODE, g.generateKey());
      if (shut.getIV().length != 12) throw new GeneralSecurityException("iv");
      String text = ShopFile.hex(shut.getIV()) + ShopFile.hex(shut.doFinal(key));
      if (!p.edit().putString(FILE_KEY, text).commit()) throw new IOException("the key cannot be kept");
      return fileKey = ShopFile.key = key;
    } catch (GeneralSecurityException | RuntimeException e) {
      throw new IOException("Android's Keystore: " + e, e);
    }
  }

  /** For the core's start: where the shop's packs lie and their key; "" when there are none. */
  static String coreSettings(Context c) {
    if (mark(c).exists()) {
      boolean gone = ModSwitch.delete(folder(c));
      Log.i(TAG, "no access any more: the shop's packs go" + (gone ? "" : " (not all)"));
      if (gone) mark(c).delete();
    }
    File[] packs = folder(c).listFiles();
    if (packs == null || packs.length == 0) return "";
    try {
      byte[] key = fileKey(c);
      Log.i(TAG, packs.length + " packs of the shop");
      int shut = ShopPacks.shut(folder(c), key);  // (what older versions left plain)
      if (shut > 0) Log.i(TAG, shut + " files of the shop's packs enciphered");
      return ";RE4_SHOP_DIR=" + folder(c).getAbsolutePath() + ";RE4_SHOP_KEY=" + ShopFile.hex(key);
    } catch (IOException e) {
      Log.w(TAG, "the shop's packs cannot be used: " + e.getMessage());
      return "";
    }
  }

  private static File mark(Context c) { return new File(c.getNoBackupFilesDir(), "shop-revoked"); }

  /** The owner took this phone's access away (`on`; only on the server's own word for it), or gave it back: the shop's packs go
   *  at the next start, before the core opens any of them (DevJunior, 26.12.2026). */
  static void revoked(Context c, boolean on) {
    if (!on) { mark(c).delete(); return; }
    if (!here(c)) return;
    try { if (mark(c).createNewFile()) Log.i(TAG, "no access any more: the shop's packs go at the next start"); }
    catch (IOException e) { Log.w(TAG, "the mark: " + e); }
  }

  /** Mods of the shop are on this device. */
  static boolean here(Context c) {
    File[] packs = folder(c).listFiles();
    return packs != null && packs.length > 0;
  }

  private static KeyStore.PrivateKeyEntry phone() throws IOException {
    try {
      KeyStore s = store();
      if (!s.containsAlias(SIGN)) {
        KeyPairGenerator g = KeyPairGenerator.getInstance(KeyProperties.KEY_ALGORITHM_EC, STORE);
        g.initialize(new KeyGenParameterSpec.Builder(SIGN, KeyProperties.PURPOSE_SIGN)
            .setAlgorithmParameterSpec(new ECGenParameterSpec("secp256r1")).setDigests(KeyProperties.DIGEST_SHA256).build());
        g.generateKeyPair();
      }
      return (KeyStore.PrivateKeyEntry) s.getEntry(SIGN, null);
    } catch (GeneralSecurityException | RuntimeException e) {
      throw new IOException("Android's Keystore: " + e, e);
    }
  }

  /** This phone's public key (SubjectPublicKeyInfo, hex). */
  static String publicKey() throws IOException { return ShopFile.hex(phone().getCertificate().getPublicKey().getEncoded()); }

  static String phoneId() throws IOException { return ShopFile.hex(ShopPacks.sha256().digest(ShopFile.unhex(publicKey()))); }

  /** r and s of the signature over `text`, 64 hex digits each. */
  static String sign(byte[] text) throws IOException {
    try {
      PrivateKey k = phone().getPrivateKey();
      Signature s = Signature.getInstance("SHA256withECDSA");
      s.initSign(k);
      s.update(text);
      return ShopPacks.rs(s.sign());
    } catch (GeneralSecurityException e) {
      throw new IOException("Android's Keystore: " + e, e);
    }
  }

  interface Work { void run(File from, File to) throws IOException; }

  /** `work` from `source` to `out`; a file of the shop is plain for that moment, in the app's internal folder, and what
   *  comes of it is enciphered again. */
  static void withPlain(Context c, File source, File out, Work work) throws IOException {
    if (!ShopFile.is(source)) { work.run(source, out); return; }
    File dir = new File(c.getNoBackupFilesDir(), "shop-work"), from = new File(dir, "from"), to = new File(dir, "to");
    ModSwitch.delete(dir);
    if (!dir.mkdirs()) throw new IOException("cannot create " + dir);
    try {
      ShopFile.decipher(source, from, fileKey(c));
      work.run(from, to);
      ShopFile.encipher(to, out, fileKey(c));
    } finally {
      ModSwitch.delete(dir);
    }
  }
}
