package com.ast.re4decomp;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.file.Files;
import java.util.Arrays;
import java.util.List;

/** ModSwitch without Android: packs on and off, one pack per file. javac + java (see .github/workflows/build-apk.yml). */
public final class ModSwitchTests {
  private static int checks, failed;

  private static void check(boolean ok, String what) {
    checks++;
    if (!ok) {
      failed++;
      System.out.println("FAIL: " + what);
    }
  }

  private static void file(File f) throws IOException {
    f.getParentFile().mkdirs();
    try (FileOutputStream o = new FileOutputStream(f)) { o.write(1); }
  }

  private static void delete(File f) {
    File[] all = f.listFiles();
    if (all != null) for (File c : all) delete(c);
    f.delete();
  }

  /** The look in use of a weapon ("pack path"), "" the disc's. */
  private static String used(File mods, String key) {
    String out = "";
    for (String[] r : ModSwitch.weaponSkins(mods)) if (r[0].equals(key) && r[3].equals("1")) out += r[1] + " " + r[2];
    return out;
  }

  public static void main(String[] args) throws IOException {
    File mods = Files.createTempDirectory("modswitch").toFile();
    try {
      file(new File(mods, "Leon Asia/em/pl08.das"));
      file(new File(mods, "Leon Asia/em/pl00.das"));
      file(new File(mods, "Leon Requiem/files/EM/PL08.das"));   // files/ and other case: the same disc file
      file(new File(mods, "Leon Requiem/em/wep16.das"));
      file(new File(mods, "Ashley/em/pl01.das"));
      file(new File(mods, ".incoming/em/pl08.das"));             // a copy under way: no pack

      check(ModSwitch.files(new File(mods, "Leon Requiem")).equals(new java.util.HashSet<>(Arrays.asList("em/pl08.das"))),
          "files/ of a pack, lower case");
      check(ModSwitch.isOn(new File(mods, "Leon Asia")) && ModSwitch.isOn(new File(mods, "Leon Requiem")), "on at first");

      List<String> off = ModSwitch.set(mods, "Leon Requiem", true);
      check(off.equals(Arrays.asList("Leon Asia")), "switching on switches off the pack with the same file: " + off);
      check(!ModSwitch.isOn(new File(mods, "Leon Asia")) && ModSwitch.isOn(new File(mods, "Ashley")), "Ashley stays on");
      check(new File(mods, "Leon Asia/" + ModSwitch.OFF).isFile() && ModSwitch.files(new File(mods, "Leon Asia")).size() == 2,
          "the marker is a hidden file, not one of the pack's");

      off = ModSwitch.set(mods, "Leon Asia", true);
      check(off.equals(Arrays.asList("Leon Requiem")) && ModSwitch.isOn(new File(mods, "Leon Asia")), "and back: " + off);

      off = ModSwitch.set(mods, "Ashley", false);
      check(off.isEmpty() && !ModSwitch.isOn(new File(mods, "Ashley")), "off");
      off = ModSwitch.set(mods, "Ashley", false);
      check(off.isEmpty() && !ModSwitch.isOn(new File(mods, "Ashley")), "off twice");
      off = ModSwitch.set(mods, "Ashley", true);
      check(off.isEmpty() && ModSwitch.isOn(new File(mods, "Ashley")), "on without others");

      // weapons one by one (11.12.2026): two weapon packs share wep04; a skin pack has a weapon too
      file(new File(mods, "PC Weapons/em/wep04.drs"));
      file(new File(mods, "PC Weapons/em/wep07.drs"));
      file(new File(mods, "Halo/Halo Magnum/em/wep04.drs"));   // its own folder inside the pack
      check(ModSwitch.isWeapon("em/wep04.drs") && ModSwitch.isWeapon("halo magnum/em/wep04.drs")
          && !ModSwitch.isWeapon("em/pl08.das") && !ModSwitch.isWeapon("em/wep.drs"), "weapon files");
      check(ModSwitch.weapons(new File(mods, "PC Weapons")).equals(Arrays.asList("em/wep04.drs", "em/wep07.drs")),
          "a pack's weapons");
      off = ModSwitch.set(mods, "Halo", true);
      check(off.equals(Arrays.asList("PC Weapons · wep04.drs")), "a pack sharing only a weapon takes just it: " + off);
      check(ModSwitch.isOn(new File(mods, "PC Weapons")) && !ModSwitch.fileOn(new File(mods, "PC Weapons"), "em/wep04.drs")
          && ModSwitch.fileOn(new File(mods, "PC Weapons"), "em/wep07.drs"), "the other pack keeps its other weapons");
      check(!ModSwitch.files(new File(mods, "PC Weapons")).contains(".off-files"), "the list is a hidden file");
      off = ModSwitch.setFile(mods, "PC Weapons", "em/wep04.drs", true);
      check(off.equals(Arrays.asList("Halo · wep04.drs")), "a weapon on takes it from the others: " + off);
      check(ModSwitch.fileOn(new File(mods, "PC Weapons"), "em/wep04.drs")
          && !ModSwitch.fileOn(new File(mods, "Halo"), "halo magnum/em/wep04.drs") && ModSwitch.isOn(new File(mods, "Halo")),
          "only the weapon switched");
      off = ModSwitch.setFile(mods, "PC Weapons", "em/wep07.drs", false);
      check(off.isEmpty() && !ModSwitch.fileOn(new File(mods, "PC Weapons"), "em/wep07.drs"), "a weapon off");
      ModSwitch.set(mods, "PC Weapons", false);
      off = ModSwitch.setFile(mods, "PC Weapons", "em/wep07.drs", true);
      check(ModSwitch.isOn(new File(mods, "PC Weapons")) && ModSwitch.fileOn(new File(mods, "PC Weapons"), "em/wep07.drs"),
          "a weapon on switches its pack on: " + off);

      // (22.12.2026) two pistols from two packs, the second pack switched off before: each keeps the one chosen
      file(new File(mods, "A/em/wep01.drs"));
      file(new File(mods, "A/em/wep02.drs"));
      file(new File(mods, "B/em/wep01.drs"));
      file(new File(mods, "B/em/wep02.drs"));
      file(new File(mods, "B/em/pl10.das"));
      ModSwitch.set(mods, "B", false);
      ModSwitch.setFile(mods, "A", "em/wep02.drs", true);
      off = ModSwitch.setFile(mods, "B", "em/wep01.drs", true);
      check(off.equals(Arrays.asList("A · wep01.drs")) && used(mods, "wep02.drs").equals("A em/wep02.drs")
          && used(mods, "wep01.drs").equals("B em/wep01.drs"), "two pistols from two packs: " + off);
      check(!ModSwitch.fileOn(new File(mods, "B"), "em/pl10.das"), "one weapon of a pack that was off: only that one");
      ModSwitch.original(mods, "wep01.drs");
      check(used(mods, "wep01.drs").isEmpty() && used(mods, "wep02.drs").equals("A em/wep02.drs"), "the original again");
      ModSwitch.set(mods, "B", false);
      off = ModSwitch.set(mods, "B", true);
      check(ModSwitch.offFiles(new File(mods, "B")).isEmpty() && used(mods, "wep02.drs").equals("B em/wep02.drs"),
          "the whole pack on: all its files: " + off);
      // a collection: two looks of one weapon in one pack, one in use
      file(new File(mods, "C/gold/em/wep17.drs"));
      file(new File(mods, "C/silver/em/wep17.drs"));
      ModSwitch.set(mods, "C", true);
      check(used(mods, "wep17.drs").equals("C gold/em/wep17.drs")
          && !ModSwitch.fileOn(new File(mods, "C"), "silver/em/wep17.drs"), "a collection: the first look");
      ModSwitch.setFile(mods, "C", "silver/em/wep17.drs", true);
      check(used(mods, "wep17.drs").equals("C silver/em/wep17.drs")
          && !ModSwitch.fileOn(new File(mods, "C"), "gold/em/wep17.drs"), "a collection: the look chosen");

      boolean threw = false;
      try {
        ModSwitch.set(mods, "missing", true);
      } catch (IOException e) {
        threw = true;
      }
      check(threw, "a missing pack");

      // a model for another weapon of its kind (assign)
      File guns = new File(mods, "guns");
      file(new File(guns, "Halo/files/EM/Wep07.drs"));
      file(new File(guns, "Pack/em/wep01.drs"));
      file(new File(guns, "Pack/em/wep02.drs"));
      file(new File(guns, "Riot/em/wep33.drs"));
      final int[] made = {0};
      ModSwitch.Maker maker = (source, key, out) -> {
        check(source.isFile(), "the maker gets the model's real file " + source);
        made[0]++;
        file(out);
      };
      check(ModSwitch.onlyWeapons(new File(guns, "Halo")) && !ModSwitch.onlyWeapons(new File(mods, "Leon Asia")), "only weapons");
      off = ModSwitch.assign(guns, "Halo", "em/wep07.drs", "wep33.drs", maker);
      check(off.equals(Arrays.asList("Riot · wep33.drs")) && made[0] == 1, "the other pack's riot gun goes off: " + off);
      List<String[]> m = ModSwitch.models(new File(guns, "Halo"));
      check(m.size() == 1 && m.get(0)[1].equals("wep33.drs"), "one model, on the riot gun");
      check(used(guns, "wep33.drs").equals("Halo as em_wep07/em/wep33.drs") && used(guns, "wep07.drs").isEmpty(),
          "the riot gun is the model, the shotgun the disc's: " + used(guns, "wep33.drs"));
      ModSwitch.assign(guns, "Halo", "em/wep07.drs", "wep08.drs", maker);
      check(used(guns, "wep33.drs").isEmpty() && used(guns, "wep08.drs").startsWith("Halo"), "one weapon at a time");
      ModSwitch.assign(guns, "Halo", "em/wep07.drs", "wep07.drs", maker);
      check(used(guns, "wep07.drs").equals("Halo em/wep07.drs") && used(guns, "wep08.drs").isEmpty() && made[0] == 2, "its own again");
      ModSwitch.assign(guns, "Halo", "em/wep07.drs", "wep33.drs", maker);
      check(made[0] == 2, "made once");
      ModSwitch.assign(guns, "Halo", "em/wep07.drs", "", maker);
      check(ModSwitch.models(new File(guns, "Halo")).get(0)[1].isEmpty(), "on none");
      ModSwitch.set(guns, "Halo", true);
      check(ModSwitch.models(new File(guns, "Halo")).get(0)[1].equals("wep07.drs"), "the whole pack on: as it was made");
      ModSwitch.assign(guns, "Pack", "em/wep01.drs", "wep02.drs", maker);
      m = ModSwitch.models(new File(guns, "Pack"));
      check(m.size() == 2 && m.get(0)[1].equals("wep02.drs") && m.get(1)[1].isEmpty(), "two models of a pack on one weapon: the last");
      // a pack's strikes switch "Fists and kicks" on until it is chosen
      File fight = new File(mods, "fight");
      check(!ModSwitch.anyHolds(fight, "melee/fists.dat"), "no mods folder: no strikes");
      File strikes = new File(fight, "Combat/melee/fists.dat");
      check(strikes.getParentFile().mkdirs() && strikes.createNewFile() && new File(fight, "Skin/em").mkdirs(), "a pack made");
      check(ModSwitch.anyHolds(fight, "melee/fists.dat"), "the pack's strikes found");
      ModSwitch.set(fight, "Combat", false);
      check(!ModSwitch.anyHolds(fight, "melee/fists.dat"), "not in a pack that is off");
    } finally {
      delete(mods);
    }
    System.out.println("ModSwitchTests: " + checks + " checks, " + failed + " failed");
    if (failed > 0) System.exit(1);
  }
}
