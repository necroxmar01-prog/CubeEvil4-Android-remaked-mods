package com.ast.re4decomp;

import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;
import java.security.MessageDigest;
import java.security.SecureRandom;
import java.util.*;
import java.util.concurrent.*;
import javax.crypto.Mac;
import javax.crypto.spec.SecretKeySpec;

/**
 * The app and the mod packs from phone to phone (DevJunior, 25.12.2026: "un sistema de actualizaciones pero sin hacer el
 * repositorio público y que los mods sean actualizables"; the second player's phone does not let him into the Android folder).
 * One phone gives, the other one takes, on the same Wi-Fi or one phone's hotspot; no server, nothing on the internet.
 *
 * The giving phone shows a code of 8 letters, which the other player types in. Nothing is given without it: both sides prove
 * that they know it (HMAC over two random numbers, the key stretched), and the list of what there is, with the SHA-256 of
 * every file, is signed with it. So nobody else on the Wi-Fi can fetch the app, put a file of his own in between, or learn
 * the code by listening. What comes in is checked again (names, sizes, hashes) and only then put in place. Android itself
 * checks the app's own signature when it installs it.
 *
 * Plain java.net and java.io, so the tests run without Android (tests/ShareLinkTests.java).
 */
final class ShareLink {
  static final int PORT = 27405;
  private static final int MAGIC = 0x43453453, FORMAT = 1;
  private static final String LETTERS = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";  // 32, none that looks like another
  static final int CODE = 8;
  private static final int ROUNDS = 30000;
  private static final int MOST_LIST = 8 << 20, MOST_PACKS = 64, MOST_FILES = 8000, MOST_WRONG = 20;
  static final long MOST_FILE = 1L << 30, MOST_PACK = 2L << 30;
  private static final long SPARE = 64L << 20;
  static final String TEMP = ".share", OLD = ".share-old";
  private static final SecureRandom RANDOM = new SecureRandom();

  private ShareLink() {}

  /** One file: its path in the pack, size and SHA-256. */
  static final class Item {
    String path;
    long size;
    byte[] hash;
  }

  static final class Pack {
    String name;
    boolean on;
    final List<Item> files = new ArrayList<>();
    /** The taking side: NEW, CHANGED or SAME (compare). */
    int state;
    long bytes() { long n = 0; for (Item f : files) n += f.size; return n; }
  }

  static final int NEW = 0, CHANGED = 1, SAME = 2;

  /** What one phone has to give. */
  static final class Offer {
    int build;
    String version = "";
    /** The app itself; null: not given. */
    Item app;
    final List<Pack> packs = new ArrayList<>();
  }

  interface Progress {
    /** Of so many bytes; false: stop. */
    boolean at(long done, long total);
  }

  static final class Stopped extends IOException { Stopped() { super("stopped"); } }

  /** No phone with this code. seen: phones that share, but not with this code. */
  static final class NotFound extends IOException {
    final boolean seen;
    NotFound(boolean seen) { super(seen ? "another code" : "no phone found"); this.seen = seen; }
  }

  static final class NoRoom extends IOException { NoRoom() { super("not enough free space"); } }

  // ---- the code ----

  static String newCode() {
    StringBuilder b = new StringBuilder();
    for (int i = 0; i < CODE; i++) b.append(LETTERS.charAt(RANDOM.nextInt(LETTERS.length())));
    return b.toString();
  }

  /** What was typed as a code (small letters, spaces and dashes do not matter); null: none. */
  static String cleanCode(String typed) {
    StringBuilder b = new StringBuilder();
    for (char c : typed.toUpperCase(Locale.ROOT).toCharArray()) {
      if (c == ' ' || c == '-' || c == '\n') continue;
      if (LETTERS.indexOf(c) < 0) return null;
      b.append(c);
    }
    return b.length() == CODE ? b.toString() : null;
  }

  static String showCode(String code) { return code.substring(0, 4) + "-" + code.substring(4); }

  private static byte[] mac(byte[] key, byte[]... parts) throws IOException {
    try {
      Mac m = Mac.getInstance("HmacSHA256");
      m.init(new SecretKeySpec(key, "HmacSHA256"));
      for (byte[] p : parts) m.update(p);
      return m.doFinal();
    } catch (GeneralSecurityException e) {
      throw new IOException(e);
    }
  }

  /** PBKDF2 with HMAC-SHA256, one block (Android has it by name only since 8.0). */
  static byte[] stretch(String code) throws IOException {
    try {
      Mac m = Mac.getInstance("HmacSHA256");
      m.init(new SecretKeySpec(code.getBytes(StandardCharsets.US_ASCII), "HmacSHA256"));
      m.update("CubeEvil4 phone to phone".getBytes(StandardCharsets.US_ASCII));
      byte[] u = m.doFinal(new byte[] {0, 0, 0, 1}), out = u.clone();
      for (int i = 1; i < ROUNDS; i++) {
        u = m.doFinal(u);
        for (int k = 0; k < out.length; k++) out[k] ^= u[k];
      }
      return out;
    } catch (GeneralSecurityException e) {
      throw new IOException(e);
    }
  }

  private static byte[] word(String s) { return s.getBytes(StandardCharsets.US_ASCII); }

  private static MessageDigest sha() throws IOException {
    try { return MessageDigest.getInstance("SHA-256"); } catch (GeneralSecurityException e) { throw new IOException(e); }
  }

  // ---- names from the other phone ----

  private static boolean goodName(String s) {
    if (s.isEmpty() || s.length() > 100 || s.startsWith(".") || s.startsWith(" ") || s.endsWith(" ") || s.endsWith(".")) return false;
    for (char c : s.toCharArray()) if (c < 0x20 || c == 0x7F || "/\\:*?\"<>|".indexOf(c) >= 0) return false;
    return true;
  }

  static boolean goodPath(String s) {
    if (s.equals(ModSwitch.OFF_FILES)) return true;
    if (s.length() > 240) return false;
    String[] steps = s.split("/", -1);
    if (steps.length > 12) return false;
    for (String step : steps) if (!goodName(step)) return false;
    return true;
  }

  // ---- what there is ----

  private static void collect(File dir, String rel, List<Item> out, int depth) throws IOException {
    File[] all = dir.listFiles();
    if (all == null) return;
    Arrays.sort(all);
    for (File f : all) {
      String path = rel + f.getName();
      if (!goodPath(path)) continue;  // (hidden ones too, but the choice of the weapons)
      if (f.isDirectory()) {
        if (depth < 11) collect(f, path + "/", out, depth + 1);
      } else if (f.isFile()) {
        if (f.length() > MOST_FILE || out.size() >= MOST_FILES) throw new IOException("too large: " + path);
        Item i = new Item();
        i.path = path;
        i.size = f.length();
        out.add(i);
      }
    }
  }

  private static byte[] hash(File f, long[] done, long total, Progress p) throws IOException {
    MessageDigest d = sha();
    try (InputStream in = new FileInputStream(f)) {
      byte[] b = new byte[1 << 17];
      for (int n; (n = in.read(b)) > 0;) {
        d.update(b, 0, n);
        done[0] += n;
        if (p != null && !p.at(done[0], total)) throw new Stopped();
      }
    }
    return d.digest();
  }

  /** The app (null: not given) and these packs of `mods`, every file read once for its hash. */
  static Offer offer(int build, String version, File app, File mods, Collection<String> names, Progress p) throws IOException {
    Offer o = new Offer();
    o.build = build;
    o.version = version;
    long total = 0;
    if (app != null) {
      o.app = new Item();
      o.app.path = "app";
      o.app.size = app.length();
      total += o.app.size;
    }
    for (String name : names) {
      File dir = new File(mods, name);
      if (!goodName(name) || !dir.isDirectory() || o.packs.size() >= MOST_PACKS) continue;
      Pack k = new Pack();
      k.name = name;
      k.on = ModSwitch.isOn(dir);
      collect(dir, "", k.files, 0);
      if (k.files.isEmpty()) continue;
      if (k.bytes() > MOST_PACK) throw new IOException("too large: " + name);
      total += k.bytes();
      o.packs.add(k);
    }
    long[] done = {0};
    if (app != null) o.app.hash = hash(app, done, total, p);
    for (Pack k : o.packs) for (Item f : k.files) f.hash = hash(new File(new File(mods, k.name), f.path), done, total, p);
    return o;
  }

  static byte[] write(Offer o) throws IOException {
    ByteArrayOutputStream b = new ByteArrayOutputStream();
    DataOutputStream d = new DataOutputStream(b);
    d.writeInt(o.build);
    d.writeUTF(o.version);
    d.writeBoolean(o.app != null);
    if (o.app != null) { d.writeLong(o.app.size); d.write(o.app.hash); }
    d.writeInt(o.packs.size());
    for (Pack k : o.packs) {
      d.writeUTF(k.name);
      d.writeBoolean(k.on);
      d.writeInt(k.files.size());
      for (Item f : k.files) { d.writeUTF(f.path); d.writeLong(f.size); d.write(f.hash); }
    }
    if (b.size() > MOST_LIST) throw new IOException("too many files");
    return b.toByteArray();
  }

  static Offer read(byte[] list) throws IOException {
    DataInputStream d = new DataInputStream(new ByteArrayInputStream(list));
    Offer o = new Offer();
    o.build = d.readInt();
    o.version = d.readUTF();
    if (o.version.length() > 60) throw new IOException("bad list");
    if (d.readBoolean()) o.app = item(d, "app");
    int packs = d.readInt();
    if (packs < 0 || packs > MOST_PACKS) throw new IOException("bad list");
    Set<String> names = new HashSet<>();
    for (int i = 0; i < packs; i++) {
      Pack k = new Pack();
      k.name = d.readUTF();
      k.on = d.readBoolean();
      int n = d.readInt();
      if (!goodName(k.name) || !names.add(k.name.toLowerCase(Locale.ROOT)) || n < 1 || n > MOST_FILES) throw new IOException("bad list");
      Set<String> paths = new HashSet<>();
      for (int f = 0; f < n; f++) {
        String path = d.readUTF();
        if (!goodPath(path) || !paths.add(path.toLowerCase(Locale.ROOT))) throw new IOException("bad list");
        k.files.add(item(d, path));
      }
      if (k.bytes() > MOST_PACK) throw new IOException("bad list");
      o.packs.add(k);
    }
    if (d.read() >= 0) throw new IOException("bad list");
    return o;
  }

  private static Item item(DataInputStream d, String path) throws IOException {
    Item f = new Item();
    f.path = path;
    f.size = d.readLong();
    f.hash = new byte[32];
    d.readFully(f.hash);
    if (f.size < 0 || f.size > MOST_FILE) throw new IOException("bad list");
    return f;
  }

  // ---- giving ----

  /** Gives the offer to whoever knows the code until it is closed. */
  static final class Giver implements Closeable {
    private final ServerSocket server;
    private final byte[] key, list;
    private final List<File> files = new ArrayList<>();
    private final List<Long> sizes = new ArrayList<>();
    private final Set<Socket> open = Collections.synchronizedSet(new HashSet<>());
    private volatile int wrong;
    /** For the screen: bytes given to the phone that is taking, phones done, phones taking now. */
    volatile long given;
    volatile int finished, taking;

    Giver(Offer o, File app, File mods, String code, int port) throws IOException {
      key = stretch(code);
      list = write(o);
      if (o.app != null) { files.add(app); sizes.add(o.app.size); }
      for (Pack k : o.packs) for (Item f : k.files) { files.add(new File(new File(mods, k.name), f.path)); sizes.add(f.size); }
      server = new ServerSocket();
      server.setReuseAddress(true);
      server.bind(new InetSocketAddress(port));
      Thread t = new Thread(this::run, "share");
      t.setDaemon(true);
      t.start();
    }

    int port() { return server.getLocalPort(); }
    /** Too many wrong codes: it gives nothing more. */
    boolean shut() { return wrong >= MOST_WRONG; }

    private void run() {
      while (!server.isClosed() && !shut()) {
        try {
          Socket s = server.accept();
          if (open.size() >= 8) { s.close(); continue; }
          open.add(s);
          Thread t = new Thread(() -> {
            try { serve(s); } catch (IOException | RuntimeException ignored) { /* (that phone is gone) */ }
            finally { open.remove(s); try { s.close(); } catch (IOException ignored) { /* gone */ } }
          }, "share to");
          t.setDaemon(true);
          t.start();
        } catch (IOException e) {
          if (server.isClosed()) return;
        }
      }
      try { close(); } catch (IOException ignored) { /* closed */ }
    }

    private void serve(Socket s) throws IOException {
      s.setSoTimeout(15000);
      s.setTcpNoDelay(true);
      DataInputStream in = new DataInputStream(new BufferedInputStream(s.getInputStream()));
      DataOutputStream out = new DataOutputStream(new BufferedOutputStream(s.getOutputStream(), 1 << 17));
      byte[] mine = new byte[16], his = new byte[16], proof = new byte[32];
      RANDOM.nextBytes(mine);
      out.writeInt(MAGIC);
      out.writeByte(FORMAT);
      out.write(mine);
      out.flush();
      in.readFully(his);
      in.readFully(proof);
      if (!MessageDigest.isEqual(proof, mac(key, word("take"), mine, his))) {
        synchronized (this) { wrong++; }
        return;
      }
      s.setSoTimeout(10 * 60000);  // (the other player reads the list and chooses)
      out.writeInt(list.length);
      out.write(list);
      out.write(mac(key, word("give"), mine, his, list));
      out.flush();
      boolean began = false;
      try {
        for (;;) {
          int i = in.readInt();
          if (i == -1) { finished++; return; }
          if (i < 0 || i >= files.size()) return;
          if (!began) { began = true; given = 0; taking++; }
          long left = sizes.get(i);
          byte[] b = new byte[1 << 17];
          try (InputStream f = new FileInputStream(files.get(i))) {
            while (left > 0) {
              int n = f.read(b, 0, (int) Math.min(b.length, left));
              if (n <= 0) return;  // (the file changed meanwhile)
              out.write(b, 0, n);
              left -= n;
              given += n;
            }
          }
          out.flush();
        }
      } finally {
        if (began) taking--;
      }
    }

    @Override public void close() throws IOException {
      server.close();
      synchronized (open) { for (Socket s : open) s.close(); }
    }
  }

  // ---- taking ----

  /** The connection to the giving phone, its list checked. */
  static final class Taker implements Closeable {
    private final Socket socket;
    private final DataInputStream in;
    private final DataOutputStream out;
    final Offer offer;

    private Taker(Socket s, DataInputStream in, DataOutputStream out, Offer o) { socket = s; this.in = in; this.out = out; offer = o; }

    /** Null: a phone that shares, with another code (or no phone of ours at all: IOException). */
    static Taker meet(Socket s, byte[] key) throws IOException {
      s.setSoTimeout(15000);
      s.setTcpNoDelay(true);
      DataInputStream in = new DataInputStream(new BufferedInputStream(s.getInputStream(), 1 << 17));
      DataOutputStream out = new DataOutputStream(s.getOutputStream());
      if (in.readInt() != MAGIC || in.readUnsignedByte() != FORMAT) throw new IOException("not CubeEvil4");
      byte[] his = new byte[16], mine = new byte[16], sum = new byte[32];
      in.readFully(his);
      RANDOM.nextBytes(mine);
      byte[] hello = Arrays.copyOf(mine, 48);
      System.arraycopy(mac(key, word("take"), his, mine), 0, hello, 16, 32);
      out.write(hello);
      int n;
      try { n = in.readInt(); } catch (EOFException | SocketException e) { return null; }
      if (n < 0 || n > MOST_LIST) throw new IOException("bad list");
      byte[] list = new byte[n];
      in.readFully(list);
      in.readFully(sum);
      if (!MessageDigest.isEqual(sum, mac(key, word("give"), his, mine, list))) return null;
      return new Taker(s, in, out, read(list));
    }

    /** One file into `to`, its hash checked. */
    private void fetch(int index, Item f, File to, long[] done, long total, Progress p) throws IOException {
      File dir = to.getParentFile();
      if (dir != null && !dir.isDirectory() && !dir.mkdirs()) throw new IOException("no folder: " + dir);
      out.writeInt(index);
      MessageDigest d = sha();
      byte[] b = new byte[1 << 17];
      try (OutputStream o = new FileOutputStream(to)) {
        for (long left = f.size; left > 0;) {
          int n = in.read(b, 0, (int) Math.min(b.length, left));
          if (n < 0) throw new EOFException("the other phone is gone");
          d.update(b, 0, n);
          o.write(b, 0, n);
          left -= n;
          done[0] += n;
          if (p != null && !p.at(done[0], total)) throw new Stopped();
        }
      }
      if (!MessageDigest.isEqual(d.digest(), f.hash)) throw new IOException("damaged on the way: " + f.path);
    }

    /**
     * The chosen packs into `mods` and the app into `app` (null: not wanted). A pack that is there is replaced as a whole
     * once the new one is complete; whether it is on, which weapon each model replaces and the Studio's tuning stay his own.
     * The names of packs that were switched off, as they replace the same files as a new one, come back.
     */
    List<String> take(Collection<String> names, File mods, File app, Progress p) throws IOException {
      recover(mods);
      socket.setSoTimeout(60000);
      long total = app != null && offer.app != null ? offer.app.size : 0, room = total;
      for (Pack k : offer.packs) if (names.contains(k.name)) { total += k.bytes(); room += k.bytes(); }
      if (!mods.isDirectory() && !mods.mkdirs()) throw new IOException("no folder: " + mods);
      if (mods.getUsableSpace() < room + SPARE) throw new NoRoom();
      long[] done = {0};
      List<String> off = new ArrayList<>();
      File temp = new File(mods, TEMP);
      ModSwitch.delete(temp);
      int at = offer.app != null ? 1 : 0;
      try {
        for (Pack k : offer.packs) {
          if (!names.contains(k.name)) { at += k.files.size(); continue; }
          File in = new File(temp, k.name), here = new File(mods, k.name);
          boolean had = here.isDirectory();
          for (Item f : k.files) {
            int index = at++;
            if (had && own(f.path)) { done[0] += f.size; continue; }
            File same = new File(here, f.path), to = new File(in, f.path);
            if (had && same.isFile() && same.length() == f.size && Arrays.equals(hash(same, new long[1], 1, null), f.hash)) {
              copy(same, to);
              done[0] += f.size;
              if (p != null && !p.at(done[0], total)) throw new Stopped();
            } else {
              fetch(index, f, to, done, total, p);
            }
          }
          if (had) keep(here, in, 0); else if (!new File(in, ModSwitch.OFF).createNewFile()) throw new IOException("cannot write");
          place(mods, k.name, in);
          if (!had && k.on) off.addAll(ModSwitch.set(mods, k.name, true));
        }
        if (app != null && offer.app != null) fetch(0, offer.app, app, done, total, p);
        out.writeInt(-1);
      } catch (IOException e) {
        if (app != null) ModSwitch.delete(app);
        throw e;
      } finally {
        ModSwitch.delete(temp);
      }
      return off;
    }

    @Override public void close() throws IOException { socket.close(); }
  }

  /** A file that is the player's own choice in a pack, not the pack's. */
  private static boolean own(String path) { return path.equals(ModSwitch.OFF_FILES) || ModSwitch.isMade(path); }

  private static boolean tuning(String path) {
    for (String t : ModSwitch.TUNING) if (path.equals("melee/" + t)) return true;
    return false;
  }

  /** The player's own choices of the pack `old` into the new one. */
  private static void keep(File old, File in, int depth) throws IOException {
    for (String s : new String[] {ModSwitch.OFF, ModSwitch.OFF_FILES}) if (new File(old, s).isFile()) copy(new File(old, s), new File(in, s));
    ModSwitch.keepTuning(old, in);
    File[] all = old.listFiles();
    if (all != null) for (File f : all) if (f.isDirectory() && ModSwitch.isMade(f.getName())) copyDir(f, new File(in, f.getName()), depth);
  }

  private static void copyDir(File from, File to, int depth) throws IOException {
    File[] all = from.listFiles();
    if (all != null && depth < 12) for (File f : all) if (f.isDirectory()) copyDir(f, new File(to, f.getName()), depth + 1); else copy(f, new File(to, f.getName()));
  }

  private static void copy(File from, File to) throws IOException {
    File dir = to.getParentFile();
    if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("no folder: " + dir);
    try (InputStream in = new FileInputStream(from); OutputStream out = new FileOutputStream(to)) {
      byte[] b = new byte[1 << 17];
      for (int n; (n = in.read(b)) > 0;) out.write(b, 0, n);
    }
  }

  /** The complete pack `in` as mods/name; the one there goes only then. */
  private static void place(File mods, String name, File in) throws IOException {
    File here = new File(mods, name), old = new File(new File(mods, OLD), name);
    if (here.exists()) {
      if (!old.getParentFile().isDirectory() && !old.getParentFile().mkdirs()) throw new IOException("cannot replace " + name);
      ModSwitch.delete(old);
      if (!here.renameTo(old)) throw new IOException("cannot replace " + name);
    }
    if (!in.renameTo(here)) {
      if (old.exists()) old.renameTo(here);
      throw new IOException("cannot put " + name + " in place");
    }
    ModSwitch.delete(old.getParentFile());
  }

  /** What an update cut off halfway left (the app closed between the two steps of place): the old pack goes back. */
  static void recover(File mods) {
    File dir = new File(mods, OLD);
    File[] all = dir.listFiles();
    if (all == null) return;
    for (File f : all) if (!new File(mods, f.getName()).exists()) f.renameTo(new File(mods, f.getName()));
    ModSwitch.delete(dir);
  }

  /** Which packs of the offer are new here, changed or the same. */
  static void compare(Offer o, File mods, Progress p) throws IOException {
    long total = 0;
    long[] done = {0};
    for (Pack k : o.packs) total += k.bytes();
    for (Pack k : o.packs) {
      File here = new File(mods, k.name);
      if (!here.isDirectory()) { k.state = NEW; done[0] += k.bytes(); continue; }
      List<Item> mine = new ArrayList<>();
      collect(here, "", mine, 0);
      Set<String> left = new HashSet<>();
      for (Item f : mine) if (!own(f.path) && !tuning(f.path)) left.add(f.path);
      k.state = SAME;
      for (Item f : k.files) {
        if (own(f.path)) continue;
        left.remove(f.path);
        File h = new File(here, f.path);
        if (k.state == SAME && (h.length() != f.size || !h.isFile() || !Arrays.equals(hash(h, done, total, p), f.hash))) k.state = CHANGED;
      }
      if (!left.isEmpty()) k.state = CHANGED;
    }
  }

  // ---- finding the other phone ----

  /** Every address beside this phone's own private ones (their /24, as net_link.cpp). */
  static List<InetAddress> around() throws IOException {
    List<InetAddress> out = new ArrayList<>();
    Enumeration<NetworkInterface> all = NetworkInterface.getNetworkInterfaces();
    while (all != null && all.hasMoreElements()) {
      NetworkInterface n = all.nextElement();
      if (!n.isUp() || n.isLoopback()) continue;
      for (InetAddress a : Collections.list(n.getInetAddresses())) {
        if (!(a instanceof Inet4Address) || !a.isSiteLocalAddress()) continue;
        byte[] b = a.getAddress();
        int own = b[3] & 0xFF;
        for (int k = 1; k < 255; k++) if (k != own) { b[3] = (byte) k; out.add(InetAddress.getByAddress(b.clone())); }
      }
    }
    return out;
  }

  /** The phone that shares with this code, among these addresses. */
  static Taker find(List<InetAddress> where, int port, String code, Progress p) throws IOException {
    byte[] key = stretch(code);
    ExecutorService pool = Executors.newFixedThreadPool(48);
    CompletionService<Socket> found = new ExecutorCompletionService<>(pool);
    boolean seen = false;
    Taker taker = null;
    try {
      for (InetAddress a : where) {
        found.submit(() -> {
          Socket s = new Socket();
          try { s.connect(new InetSocketAddress(a, port), 1500); return s; }
          catch (IOException e) { s.close(); return null; }
        });
      }
      for (int i = 0; i < where.size(); i++) {
        Socket s = null;
        try { s = found.take().get(); } catch (ExecutionException e) { /* not that one */ }
        catch (InterruptedException e) { throw new Stopped(); }
        if (s != null) {
          try {
            if (taker == null) { taker = Taker.meet(s, key); seen = true; }
          } catch (IOException e) { /* something else listens there */ }
          if (taker == null || taker.socket != s) s.close();
          if (taker != null) return taker;
        }
        if (p != null && !p.at(i + 1, where.size())) throw new Stopped();
      }
    } finally {
      // (sockets that still connect: closed when they are through)
      List<Runnable> none = pool.shutdownNow();
      none.clear();
    }
    throw new NotFound(seen);
  }
}
