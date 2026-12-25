package com.ast.re4decomp;

import com.ast.re4decomp.disc.DiscInstaller;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.List;
import java.util.Properties;

/**
 * A whole installation (the imported discs, the mods, the memory card, the HD texture pack) copied from a folder the player
 * picks into the app's own data folder (DevJunior, 25.12.2026: "que pueda tomar la instalación de otra carpeta y llevarla a
 * su carpeta, porque hay teléfonos con seguro de la carpeta Android"): Android 11 and later let nobody but the app itself
 * write into Android/data. What is here already stays: a disc that is ready, a mod of the same name, a memory card, a
 * texture pack. Each part is complete before it takes its name. No Android classes here (tests/InstallCopyTests.java); the
 * picked folder comes through Node (DocumentNode).
 */
final class InstallCopy {
  /** A file or folder of the picked place. */
  interface Node {
    String name();
    boolean folder();
    /** Bytes; 0 or less when the place does not say. */
    long size();
    List<Node> children() throws IOException;
    InputStream open() throws IOException;
  }

  interface Progress {
    /** Throws to stop (the player's Cancel). */
    void at(long done, long total) throws IOException;
  }

  /** No installation in the picked folder. */
  static final class NotFound extends IOException {
    NotFound() { super("no installation in that folder"); }
  }

  static final class NoSpace extends IOException {
    final long need, free;
    NoSpace(long need, long free) {
      super("not enough free storage");
      this.need = need;
      this.free = free;
    }
  }

  static final class Result {
    int discs, mods;
    boolean saves, textures;
    boolean nothing() { return discs == 0 && mods == 0 && !saves && !textures; }
  }

  private static final class Item {
    final Node node;
    final String rel;
    Item(Node node, String rel) { this.node = node; this.rel = rel; }
  }

  /** One thing to copy: its files, the hidden place it is made in, the name it takes. */
  private static final class Part {
    final List<Item> files = new ArrayList<>();
    File work, target;
    int disc;  // 1, 2; 0: no disc
    boolean mod, saves;
  }

  private static final int SEARCH_DEPTH = 6, SEARCH_FOLDERS = 600, DEPTH = 20;
  static final long SPARE = 64L << 20;

  private InstallCopy() {}

  /** `base`: the app's data folder (AppStorage), the discs and mods in its "game". */
  static Result run(Node picked, File base, Progress progress) throws IOException {
    File game = new File(base, "game");
    Node[] discs = new Node[3];
    Node home = find(picked, discs);
    if (home == null && discs[1] == null && discs[2] == null) throw new NotFound();

    List<Part> parts = new ArrayList<>();
    for (int n = 1; n <= 2; n++) {
      if (discs[n] == null || DiscInstaller.coreReady(new File(game, "disc" + n), n)) continue;
      Part p = new Part();
      p.disc = n;
      p.work = new File(game, ".work-disc" + n);  // (DiscInstaller.recover clears a broken off one at the next start)
      p.target = new File(game, "disc" + n);
      list(discs[n], "", p.files, 0, progress);
      parts.add(p);
    }
    File mods = new File(game, "mods");
    boolean modsHere = hasPacks(mods);
    if (home != null) {
      Node from = child(home, "mods", true);
      if (from != null) {
        for (Node pack : from.children()) {
          if (!pack.folder() || pack.name().startsWith(".") || !plain(pack.name())) continue;
          File target = new File(mods, pack.name());
          if (target.exists()) continue;
          Part p = new Part();
          p.mod = true;
          p.work = new File(mods, ".incoming");
          p.target = target;
          list(pack, "", p.files, 0, progress);
          if (!p.files.isEmpty()) parts.add(p);
        }
      }
      Node card = child(home, "memcard", true);
      card = card == null ? null : child(card, "card-a.bin", false);
      single(parts, card, new File(game, "memcard/card-a.bin"), true);
      Node textures = child(home, "textures", true);
      if (textures == null) textures = beside;
      Node pack = textures == null ? null : child(textures, "pack.c4tex", false);
      single(parts, pack, new File(base, "textures/pack.c4tex"), false);
    }
    beside = null;

    long total = 0;
    for (Part p : parts) for (Item i : p.files) total += Math.max(0, i.node.size());
    long free = base.getUsableSpace();
    if (!parts.isEmpty() && free < total + SPARE) throw new NoSpace(total + SPARE, free);

    Result out = new Result();
    long[] done = {0};
    for (Part p : parts) {
      try {
        copy(p, done, total, progress);
      } catch (IOException | RuntimeException e) {
        DiscInstaller.delete(p.work);
        throw e;
      }
      if (p.disc > 0) {
        if (!DiscInstaller.coreReady(p.work, p.disc)) {
          DiscInstaller.delete(p.work);
          throw new IOException("disc " + p.disc + " in that folder is incomplete");
        }
        DiscInstaller.delete(p.target);  // (not a ready one, see above)
        out.discs++;
      } else if (p.mod) {
        // next to mods of the player's own it waits switched off: two may replace the same file
        if (modsHere) new File(p.work, ModSwitch.OFF).createNewFile();
        out.mods++;
      } else if (p.saves) {
        out.saves = true;
      } else {
        out.textures = true;
      }
      File parent = p.target.getParentFile();
      if (!parent.isDirectory() && !parent.mkdirs()) throw new IOException("cannot create " + parent);
      if (!p.work.renameTo(p.target)) {
        DiscInstaller.delete(p.work);
        throw new IOException("cannot create " + p.target.getName());
      }
    }
    return out;
  }

  private static Node beside;  // the "textures" folder next to "game" (one copy at a time: ImportManager's worker)

  /**
   * The folder that holds the discs or the mods ("game"), breadth first from the picked one: the player may pick "game",
   * "files", the app's folder, one above it, or a disc's folder itself. The discs by what they say they are
   * (ready.properties), not by their folder's name.
   */
  private static Node find(Node picked, Node[] discs) throws IOException {
    beside = null;
    Node home = null;
    ArrayDeque<Object[]> queue = new ArrayDeque<>();  // folder, its parent, its depth
    queue.add(new Object[] {picked, null, 0});
    for (int seen = 0; !queue.isEmpty() && seen < SEARCH_FOLDERS; seen++) {
      Object[] at = queue.remove();
      Node folder = (Node) at[0], parent = (Node) at[1];
      int depth = (Integer) at[2];
      List<Node> kids = folder.children();
      Node ready = named(kids, "ready.properties", false);
      if (ready != null) {
        int n = discNumber(ready);
        if (n > 0 && discs[n] == null) {
          discs[n] = folder;
          if (home == null) home = parent;
        }
        continue;  // nothing else inside a disc
      }
      Node mods = named(kids, "mods", true);
      if (home == null && mods != null && "game".equalsIgnoreCase(folder.name())) home = folder;
      if (beside == null && folder != home) {
        Node t = named(kids, "textures", true);
        if (t != null && named(kids, "game", true) != null) beside = t;
      }
      if (depth >= SEARCH_DEPTH) continue;
      for (Node k : kids) {
        if (k.folder() && k != mods && !k.name().startsWith(".")) queue.add(new Object[] {k, folder, depth + 1});
      }
      if (discs[1] != null && discs[2] != null && home != null) break;
    }
    return home;
  }

  private static int discNumber(Node ready) throws IOException {
    Properties p = new Properties();
    try (InputStream in = ready.open()) {
      p.load(in);
    } catch (IllegalArgumentException e) {
      return 0;
    }
    String n = p.getProperty("disc", "");
    return n.equals("1") ? 1 : n.equals("2") ? 2 : 0;
  }

  private static Node child(Node folder, String name, boolean isFolder) throws IOException {
    return named(folder.children(), name, isFolder);
  }

  private static Node named(List<Node> all, String name, boolean isFolder) {
    for (Node n : all) if (n.folder() == isFolder && name.equalsIgnoreCase(n.name())) return n;
    return null;
  }

  private static void single(List<Part> parts, Node file, File target, boolean saves) {
    if (file == null || target.exists()) return;
    Part p = new Part();
    p.saves = saves;
    p.work = new File(target.getParentFile(), "." + target.getName() + ".part");
    p.target = target;
    p.files.add(new Item(file, ""));
    parts.add(p);
  }

  private static boolean hasPacks(File mods) {
    File[] all = mods.listFiles();
    if (all != null) for (File f : all) if (f.isDirectory() && !f.getName().startsWith(".")) return true;
    return false;
  }

  /** A name that stays inside its folder. */
  static boolean plain(String name) {
    return name != null && !name.isEmpty() && !name.equals(".") && !name.equals("..") && name.indexOf('/') < 0
        && name.indexOf('\\') < 0 && name.indexOf('\0') < 0;
  }

  private static void list(Node folder, String rel, List<Item> out, int depth, Progress progress) throws IOException {
    if (depth > DEPTH) throw new IOException("the folders are nested too deep");
    progress.at(0, 0);
    for (Node n : folder.children()) {
      if (!plain(n.name())) throw new IOException("a name that cannot be used: " + n.name());
      if (n.folder()) list(n, rel + n.name() + "/", out, depth + 1, progress);
      else out.add(new Item(n, rel + n.name()));
    }
  }

  private static void copy(Part p, long[] done, long total, Progress progress) throws IOException {
    DiscInstaller.delete(p.work);
    byte[] buffer = new byte[1 << 18];
    for (Item i : p.files) {
      File to = i.rel.isEmpty() ? p.work : new File(p.work, i.rel);
      File parent = to.getParentFile();
      if (!parent.isDirectory() && !parent.mkdirs()) throw new IOException("cannot create " + parent);
      long got = 0;
      try (InputStream in = i.node.open(); FileOutputStream out = new FileOutputStream(to)) {
        if (in == null) throw new IOException(i.node.name() + " cannot be read");
        for (int n; (n = in.read(buffer)) >= 0;) {
          out.write(buffer, 0, n);
          got += n;
          done[0] += n;
          progress.at(done[0], total);
        }
      }
      if (i.node.size() > 0 && got != i.node.size()) throw new IOException(i.node.name() + " came incomplete");
    }
  }
}
