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
    // a music pack's songs put to places in the menu
    byte[] mp3 = new byte[64], mp4 = new byte[64];
    mp3[0] = 'I'; mp3[1] = 'D'; mp3[2] = '3';
    mp4[4] = 'f'; mp4[5] = 't'; mp4[6] = 'y'; mp4[7] = 'p';
    File mine = new File(mods, "MusicMod/music");
    check(mine.mkdirs(), "mkdirs");
    Files.write(new File(mine, "village_battle.mp3").toPath(), mp4);
    Files.write(new File(mine, "village_explore.mp3").toPath(), mp3);
    Files.write(new File(mine, "village_battle.bak").toPath(), mp4);
    Files.write(new File(mine, "instrucciones_extra.txt").toPath(), new byte[64]);
    File pack = new File(mods, "MusicMod");
    check(MusicStore.tracks(pack).toString().equals("[village_battle.bak, village_battle.mp3, village_explore.mp3]"),
        "tracks " + MusicStore.tracks(pack));
    check(MusicStore.places(pack).toString().equals("{village_battle=village_battle.mp3, village_explore=village_explore.mp3}"),
        "by their names " + MusicStore.places(pack));
    MusicStore.set(mods, "salvador", "mia.mp3", new ByteArrayInputStream(new byte[5]));
    MusicStore.assign(mods, "MusicMod", "village_battle.bak", "salvador", true);
    MusicStore.assign(mods, "MusicMod", "village_battle.bak", "castle_halls_battle", true);
    MusicStore.assign(mods, "MusicMod", "village_explore.mp3", "village_explore", false);
    check(MusicStore.places(pack).toString().equals("{castle_halls_battle=village_battle.bak, salvador=village_battle.bak, "
        + "village_battle=village_battle.mp3}"), "picked " + MusicStore.places(pack));
    check(!MusicStore.own(mods).containsKey("salvador"), "the last pick counts");
    check("village_battle.bak · MusicMod".equals(MusicStore.songs(mods).get("salvador"))
        && "village_battle.mp3 · MusicMod".equals(MusicStore.songs(mods).get("village_battle"))
        && !MusicStore.songs(mods).containsKey("village_explore"), "in use " + MusicStore.songs(mods));
    MusicStore.set(mods, "salvador", "mia.mp3", new ByteArrayInputStream(new byte[5]));
    check("mia.mp3".equals(MusicStore.songs(mods).get("salvador")), "picked by place again: " + MusicStore.songs(mods));
    try {
      MusicStore.assign(mods, "MusicMod", "village_battle.bak", "../x", true);
      check(false, "a path as a place");
    } catch (IOException expected) {
      // refused
    }
    // songs of the phone into a pack: its own keep their places, even with a new one called like a place
    File two = new File(mods, "Second/music");
    check(two.mkdirs(), "mkdirs");
    Files.write(new File(two, "battle.ogg").toPath(), mp3);
    File second = new File(mods, "Second");
    check("battle.mp3".equals(MusicStore.add(mods, "Second", "battle.mp3", new ByteArrayInputStream(mp3))), "added");
    check("battle (2).mp3".equals(MusicStore.add(mods, "Second", "battle.mp3", new ByteArrayInputStream(mp3))), "same name");
    check("a_b.m4a".equals(MusicStore.add(mods, "Second", "a/b.m4a", new ByteArrayInputStream(mp4))), "a path as a name");
    check(MusicStore.places(second).toString().equals("{battle=battle.ogg}"), "places kept " + MusicStore.places(second));
    try {
      MusicStore.add(mods, "Second", "foto.mp3", new ByteArrayInputStream(new byte[64]));
      check(false, "no song");
    } catch (IOException expected) {
      check(two.list().length == 4, "nothing left of it " + java.util.Arrays.toString(two.list()));
    }
    MusicStore.assign(mods, "Second", "a_b.m4a", "title", true);
    check("a_b.m4a · Second".equals(MusicStore.songs(mods).get("title")), "the new one placed");
    ModStoreDelete(mods);
    System.out.println("MusicStoreTests ok");
  }

  private static void ModStoreDelete(File f) {
    File[] all = f.listFiles();
    if (all != null) for (File c : all) ModStoreDelete(c);
    f.delete();
  }
}
