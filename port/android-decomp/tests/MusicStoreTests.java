package com.ast.re4decomp;

import java.io.ByteArrayInputStream;
import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.util.Map;

/** MusicStore: the player's songs by place as a mod pack. */
public final class MusicStoreTests {
  private static void check(boolean ok, String what) {
    if (!ok) throw new AssertionError(what);
  }

  public static void main(String[] args) throws Exception {
    File mods = Files.createTempDirectory("music").toFile();
    check(MusicStore.songs(mods).isEmpty(), "empty");
    File other = new File(mods, "Remake Music/music");
    check(other.mkdirs(), "mkdirs");
    Files.write(new File(other, "Village_Battle.ogg").toPath(), new byte[4]);
    Files.write(new File(other, "battle.mp3").toPath(), new byte[4]);
    MusicStore.set(mods, "village_battle", "Mi canción.MP3", new ByteArrayInputStream(new byte[10]));
    MusicStore.set(mods, "r103_explore", "sin tipo", new ByteArrayInputStream(new byte[10]));
    Map<String, String> s = MusicStore.songs(mods);
    check("Mi canción.MP3".equals(s.get("village_battle")), "own wins: " + s);
    check("battle.mp3 · Remake Music".equals(s.get("battle")), "another pack's: " + s);
    check(new File(mods, "My music/music/village_battle.mp3").isFile(), "file");
    check(new File(mods, "My music/music/r103_explore.audio").isFile(), "file without a type");
    MusicStore.set(mods, "village_battle", "otra.m4a", new ByteArrayInputStream(new byte[5]));
    check(!new File(mods, "My music/music/village_battle.mp3").exists(), "the one before is gone");
    check(MusicStore.own(mods).size() == 2, "two of his own");
    try {
      MusicStore.set(mods, "../x", "a.mp3", new ByteArrayInputStream(new byte[5]));
      check(false, "a path as a place");
    } catch (IOException expected) {
      // refused
    }
    try {
      MusicStore.set(mods, "boss", "a.mp3", new ByteArrayInputStream(new byte[0]));
      check(false, "an empty file");
    } catch (IOException expected) {
      check(!MusicStore.own(mods).containsKey("boss"), "nothing left of it");
    }
    ModSwitch.set(mods, "My music", false);
    check("Village_Battle.ogg · Remake Music".equals(MusicStore.songs(mods).get("village_battle")), "switched off");
    check(MusicStore.remove(mods, "village_battle") && !MusicStore.remove(mods, "village_battle"), "removed once");
    ModStoreDelete(mods);
    System.out.println("MusicStoreTests ok");
  }

  private static void ModStoreDelete(File f) {
    File[] all = f.listFiles();
    if (all != null) for (File c : all) ModStoreDelete(c);
    f.delete();
  }
}
