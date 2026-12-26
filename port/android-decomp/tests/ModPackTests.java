package com.ast.re4decomp;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.Arrays;
import java.util.List;

/** ModPack without Android: versions, updates, collections. javac + java (see .github/workflows/build-apk.yml). */
public final class ModPackTests {
  private static int checks, failed;

  private static void check(boolean ok, String what) {
    checks++;
    if (!ok) { failed++; System.out.println("FAIL: " + what); }
  }

  private static void put(File f, String text) throws IOException {
    f.getParentFile().mkdirs();
    try (FileOutputStream o = new FileOutputStream(f)) { o.write(text.getBytes(StandardCharsets.UTF_8)); }
  }

  private static String get(File f) throws IOException { return new String(Files.readAllBytes(f.toPath()), StandardCharsets.UTF_8); }

  private static File pack(File dir, String folder, String id, int version, String more, String... files) throws IOException {
    File p = new File(dir, folder);
    put(new File(p, id + ".cubemod"), "name=" + folder + "\r\nversion=" + version + "\n" + more);
    for (String f : files) put(new File(p, f), id + version);
    return p;
  }

  public static void main(String[] args) throws IOException {
    File mods = Files.createTempDirectory("modpack").toFile(), in = new File(mods, ".incoming");
    try {
      // what the player has: old versions under other names, one of them on, one tuned
      put(new File(mods, "Z9J FBX/em/pl01.drs"), "old");
      put(new File(mods, "Leon_Musculoso_v66/em/pl00.drs"), "66");
      put(new File(mods, "Leon_Musculoso_v66/.off"), "");
      put(new File(mods, "Leon_Musculoso_v67/em/pl00.drs"), "67");
      put(new File(mods, "Leon_Musculoso_v67/.off"), "");
      put(new File(mods, "LeonRequiem/em/pl00.drs"), "req");
      put(new File(mods, "Combat/melee/move.dat"), "old");
      put(new File(mods, "Combat/melee/combat.cfg"), "mine");
      put(new File(mods, "Dante/em/pl0a.drs"), "his own");

      pack(in, "Ashley Remake", "ashley", 5, "replaces=Z9J FBX;Ashley_Remake*\n", "em/pl01.drs");
      pack(in, "Leon Musculoso", "musculoso", 67, "replaces=Leon_Musculoso_v*\nstart=off\n", "em/pl00.drs");
      pack(in, "LeonRequiem", "requiem", 25, "", "em/pl00.drs");
      pack(in, "Combat", "combat", 25, "", "melee/move.dat");
      pack(in, "Church", "church", 1, "", "Evd/r117s00.evd");
      pack(in, "Hound", "hound", 6, "", "em/pl00.drs");
      put(new File(in, "LEEME.txt"), "a note");
      List<File> many = ModPack.collection(in);
      check(many.size() == 6, "a collection of six: " + many.size());
      check(ModSwitch.files(new File(in, "Church")).size() == 1, "the .cubemod file is none of the pack's: " + ModSwitch.files(new File(in, "Church")));
      ModPack.Done[] d = new ModPack.Done[6];
      for (int i = 0; i < 6; i++) d[i] = ModPack.install(mods, many.get(i), many.get(i).getName(), true);
      // name order: Ashley, Church, Combat, Hound, Leon Musculoso, LeonRequiem
      check(d[0].how == ModPack.Done.How.UPDATED && d[0].removed.equals(Arrays.asList("Z9J FBX")) && !new File(mods, "Z9J FBX").exists(), "Ashley in place of the old folder: " + d[0].removed);
      check(ModSwitch.isOn(new File(mods, "Ashley Remake")) && get(new File(mods, "Ashley Remake/em/pl01.drs")).equals("ashley5"), "Ashley on, new");
      check(d[1].how == ModPack.Done.How.ADDED && ModSwitch.isOn(new File(mods, "Church")), "the church is new and on");
      check(d[2].how == ModPack.Done.How.UPDATED && get(new File(mods, "Combat/melee/combat.cfg")).equals("mine") && get(new File(mods, "Combat/melee/move.dat")).equals("combat25"), "combat: the tuning stays, the movements are new");
      check(d[3].how == ModPack.Done.How.ADDED && !ModSwitch.isOn(new File(mods, "Hound")) && d[3].switchedOff.isEmpty(), "a new skin of the same files waits switched off");
      check(d[4].how == ModPack.Done.How.UPDATED && d[4].removed.size() == 2 && !ModSwitch.isOn(new File(mods, "Leon Musculoso")), "both old Musculoso go, the new one stays off: " + d[4].removed);
      check(d[5].how == ModPack.Done.How.UPDATED && ModSwitch.isOn(new File(mods, "LeonRequiem")), "Requiem stays the one that is on");
      check(new File(mods, "Dante/em/pl0a.drs").isFile(), "a pack of his own is left alone");
      check(!new File(mods, ".replaced").exists(), "nothing left aside");

      // the same collection once more, one newer, one older
      pack(in, "Church", "church", 1, "", "Evd/r117s00.evd");
      pack(in, "LeonRequiem", "requiem", 24, "", "em/pl00.drs");
      pack(in, "Hound", "hound", 7, "", "em/pl00.drs");
      check(ModPack.install(mods, new File(in, "Church"), "Church", true).how == ModPack.Done.How.SAME, "the same version is left alone");
      check(ModPack.install(mods, new File(in, "LeonRequiem"), "LeonRequiem", true).label().equals("LeonRequiem v25"), "no older one over a newer one");
      check(ModPack.install(mods, new File(in, "Hound"), "Hound", true).how == ModPack.Done.How.UPDATED && !ModSwitch.isOn(new File(mods, "Hound")), "an update stays off");

      // one pack on its own: what the player picks is on, also an older version
      pack(in, "Hound", "hound", 6, "", "em/pl00.drs");
      ModPack.Done one = ModPack.install(mods, new File(in, "Hound"), "Hound", false);
      check(one.version == 6 && ModSwitch.isOn(new File(mods, "Hound")) && one.switchedOff.equals(Arrays.asList("LeonRequiem")), "picked alone: on, the others off: " + one.switchedOff);

      // closed between the two steps: the old one comes back; replaced already: it does not
      new File(mods, ".replaced").mkdirs();
      new File(mods, "Church").renameTo(new File(mods, ".replaced/Church"));
      put(new File(mods, ".replaced/Hound/hound.cubemod"), "version=5\n");
      ModPack.recover(mods);
      check(new File(mods, "Church").isDirectory() && ModPack.read(new File(mods, "Hound")).version == 6 && !new File(mods, ".replaced").exists(), "recovered");

      // folders without the file are no collection
      put(new File(in, "x/a/em/wep01.drs"), "");
      pack(new File(in, "x"), "b", "b", 1, "", "em/wep02.drs");
      check(ModPack.collection(new File(in, "x")).isEmpty(), "a pack with variants in folders is no collection");
    } finally {
      ModSwitch.delete(mods);
    }
    System.out.println("ModPackTests: " + checks + " checks, " + failed + " failed");
    if (failed > 0) System.exit(1);
  }
}
