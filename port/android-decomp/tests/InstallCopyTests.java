package com.ast.re4decomp;

import com.ast.re4decomp.disc.GameCubeDisc;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.*;

/** InstallCopy without a device: folders of this computer as the picked place. */
public final class InstallCopyTests {
  static final class FileNode implements InstallCopy.Node {
    final File f;
    FileNode(File f) { this.f = f; }
    public String name() { return f.getName(); }
    public boolean folder() { return f.isDirectory(); }
    public long size() { return f.isFile() ? f.length() : 0; }
    public List<InstallCopy.Node> children() {
      List<InstallCopy.Node> out = new ArrayList<>();
      for (File c : f.listFiles()) out.add(new FileNode(c));
      return out;
    }
    public InputStream open() throws IOException { return new FileInputStream(f); }
  }

  static void check(boolean ok, String what) { if (!ok) throw new AssertionError(what); }

  static void write(File f, String text) throws IOException {
    f.getParentFile().mkdirs();
    Files.write(f.toPath(), text.getBytes(StandardCharsets.UTF_8));
  }

  static void sized(File f, long n) throws IOException {
    f.getParentFile().mkdirs();
    try (RandomAccessFile r = new RandomAccessFile(f, "rw")) { r.setLength(n); }
  }

  static void disc(File d, int n) throws IOException {
    write(new File(d, "ready.properties"), "format=1\nid=" + GameCubeDisc.gameId(GameCubeDisc.EUROPEAN) + "\ndisc=" + n
        + "\nrelease=" + GameCubeDisc.EUROPEAN + "\nreferences=12\n");
    sized(new File(d, "sys/main.dol"), GameCubeDisc.dolSize(GameCubeDisc.EUROPEAN));
    sized(new File(d, "sys/boot.bin"), 0x440);
    write(new File(d, "sys/fst.bin"), "fst");
    write(new File(d, "manifest.tsv"), "m");
    write(new File(d, "files/St1/r100.das"), "room " + n);
  }

  static String read(File f) throws IOException { return new String(Files.readAllBytes(f.toPath()), StandardCharsets.UTF_8); }
  static final InstallCopy.Progress GO = (a, b) -> {};
  static File temp() throws IOException { return Files.createTempDirectory("copy").toFile(); }

  public static void main(String[] a) throws Exception {
    File src = temp(), files = new File(src, "CubeEvil4/files"), game = new File(files, "game");
    disc(new File(game, "disc1"), 1);
    disc(new File(game, "disc2"), 2);
    write(new File(game, "mods/A/em/pl00.drs"), "skin");
    write(new File(game, "mods/B/em/wep02.drs"), "gun");
    write(new File(game, "mods/B/.off"), "");
    write(new File(game, "mods/.incoming/x"), "half");
    write(new File(game, "memcard/card-a.bin"), "card");
    write(new File(files, "textures/pack.c4tex"), "hd");

    // whatever folder of it is picked, everything comes
    for (File pick : new File[] {src, files, game}) {
      File base = temp();
      InstallCopy.Result r = InstallCopy.run(new FileNode(pick), base, GO);
      check(r.discs == 2 && r.mods == 2 && r.saves, "all from " + pick);
      check(r.textures == (pick != game), "textures from " + pick);
      check(read(new File(base, "game/disc2/files/St1/r100.das")).equals("room 2"), "disc 2");
      check(!new File(base, "game/mods/A/.off").exists() && new File(base, "game/mods/B/.off").exists(), "on and off kept");
      check(!new File(base, "game/mods/.incoming").exists() && !new File(base, "game/.work-disc1").exists(), "nothing left over");
      check(InstallCopy.run(new FileNode(pick), base, GO).nothing(), "a second time: nothing new");
    }

    // what is here stays; mods next to the player's own wait switched off
    File base = temp();
    write(new File(base, "game/mods/A/em/pl00.drs"), "mine");
    write(new File(base, "game/memcard/card-a.bin"), "my card");
    InstallCopy.Result r = InstallCopy.run(new FileNode(src), base, GO);
    check(r.discs == 2 && r.mods == 1 && !r.saves, "only what is missing");
    check(read(new File(base, "game/mods/A/em/pl00.drs")).equals("mine"), "my mod");
    check(read(new File(base, "game/memcard/card-a.bin")).equals("my card"), "my card");
    check(new File(base, "game/mods/B/.off").exists(), "B off");

    // a disc's folder itself, under another name
    File odd = new File(temp(), "Disco dos");
    disc(odd, 2);
    base = temp();
    r = InstallCopy.run(new FileNode(odd), base, GO);
    check(r.discs == 1 && new File(base, "game/disc2/manifest.tsv").isFile(), "a disc alone");

    // no installation
    File none = temp();
    write(new File(none, "game.iso"), "iso");
    try { InstallCopy.run(new FileNode(none), temp(), GO); check(false, "none"); } catch (InstallCopy.NotFound e) { /* right */ }

    // an incomplete disc and a cancelled copy leave nothing
    File bad = temp();
    disc(new File(bad, "game/disc1"), 1);
    new File(bad, "game/disc1/sys/fst.bin").delete();
    base = temp();
    try { InstallCopy.run(new FileNode(bad), base, GO); check(false, "bad"); } catch (IOException e) { /* right */ }
    check(!new File(base, "game/disc1").exists() && !new File(base, "game/.work-disc1").exists(), "bad left nothing");
    final int[] n = {0};
    base = temp();
    try {
      InstallCopy.run(new FileNode(src), base, (d, t) -> { if (t > 0 && ++n[0] == 3) throw new IOException("stop"); });
      check(false, "cancel");
    } catch (IOException e) { check("stop".equals(e.getMessage()), "cancel " + e); }
    check(!new File(base, "game/disc1").exists() && !new File(base, "game/.work-disc1").exists(), "cancel left nothing");

    check(!InstallCopy.plain("..") && !InstallCopy.plain("a/b") && !InstallCopy.plain("a\\b") && InstallCopy.plain("St1"), "names");
    System.out.println("InstallCopyTests: ok");
  }
}
