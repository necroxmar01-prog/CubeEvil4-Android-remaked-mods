package com.ast.re4decomp;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.List;

/** The rows of the "Mods" window (ModList): what a pack is, which rows a tab, a kind, a search and an order leave. */
public final class ModListTests {
  private static int checks;
  private static void check(boolean ok, String what) { checks++; if (!ok) throw new AssertionError(what); }
  private static void put(File dir, String rel, String text) throws IOException {
    File f = new File(dir, rel);
    f.getParentFile().mkdirs();
    Files.write(f.toPath(), text.getBytes(StandardCharsets.UTF_8));
  }
  private static String names(List<ModList.Row> rows) {
    StringBuilder b = new StringBuilder();
    for (ModList.Row r : rows) b.append(b.length() == 0 ? "" : ",").append(r.name);
    return b.toString();
  }

  public static void main(String[] args) throws IOException {
    File mods = Files.createTempDirectory("mods").toFile();
    put(mods, "Leon RPD Clasico/em/pl00.drs", "0123456789");
    put(mods, "Leon RPD Clasico/leon-rpd.cubemod", "name=Leon R.P.D.\nversion=7\nauthor=DevParalax\nabout=Policía de Raccoon\n");
    put(mods, "Leon RPD Clasico/a.jpg", "x");
    put(mods, "Leon RPD Clasico/leon-rpd.jpg", "y");
    put(mods, "Mochila/em/pl00.drs", "01");
    put(mods, "Mochila/.off", "");
    put(mods, "Armas/em/wep02.drs", "0123");
    put(mods, "Armas/em/wep07.drs", "0123");
    put(mods, "Armas/.off-files", "em/wep07.drs\n");
    put(mods, "Iglesia/evd/r11.evd", "012345678901234567890");
    List<ModList.Row> all = new ArrayList<>();
    for (String n : new String[] {"Leon RPD Clasico", "Mochila", "Armas", "Iglesia"}) all.add(ModList.row(new File(mods, n)));
    ModList.Row leon = all.get(0), bag = all.get(1), guns = all.get(2), church = all.get(3);
    check(leon.name.equals("Leon R.P.D.") && leon.folder.equals("Leon RPD Clasico") && leon.version == 7 && leon.author.equals("DevParalax"), "the pack's own words");
    check(leon.picture != null && leon.picture.getName().equals("leon-rpd.jpg"), "its picture: the one with its id");
    check(leon.kind.equals("character") && church.kind.equals("play") && guns.kind.equals("weapon"), "the kinds: " + leon.kind + " " + church.kind + " " + guns.kind);
    check(leon.active() && !leon.choices() && !bag.active() && bag.picture == null, "on and off");
    check(guns.models == 2 && guns.used == 1 && guns.weapons && guns.choices() && guns.active(), "weapons: " + guns.used + "/" + guns.models);
    guns.used = 0;
    check(!guns.active(), "a pack of weapons none of which has it is off");
    guns.used = 1;
    check(ModList.count(all, ModList.ALL) == 4 && ModList.count(all, ModList.ON) == 3 && ModList.count(all, ModList.OFF) == 1, "the tabs' numbers");
    check(names(ModList.pick(all, ModList.ALL, "", "", ModList.BY_NAME)).equals("Armas,Iglesia,Leon R.P.D.,Mochila"), "by name");
    check(names(ModList.pick(all, ModList.OFF, "", "", ModList.BY_NAME)).equals("Mochila"), "what is off");
    check(names(ModList.pick(all, ModList.ALL, "character", "", ModList.BY_NAME)).equals("Leon R.P.D.,Mochila"), "a kind");
    check(names(ModList.pick(all, ModList.ALL, "", "policia devparalax", ModList.BY_NAME)).equals("Leon R.P.D."), "a search without accents, every word");
    check(ModList.pick(all, ModList.ALL, "", "nada", ModList.BY_NAME).isEmpty(), "nothing found");
    check(ModList.pick(all, ModList.ALL, "", "", ModList.BY_SIZE).get(0) == leon, "the largest first");
    church.date = Long.MAX_VALUE;
    check(ModList.pick(all, ModList.ALL, "", "", ModList.BY_DATE).get(0) == church, "the newest first");
    check(ModList.row(new File(mods, "not there")).files == 0, "a folder that went");
    List<ShopCards.Card> cards = new ArrayList<>();
    cards.add(new ShopCards.Card("leon-musculoso", "Leon Clasico Musculoso", 67, 1, "", 0, "", "", "", "p", 0));
    cards.add(new ShopCards.Card("leon-requiem", "LeonRequiemRemake", 26, 1, "", 0, "", "", "", "q", 0));
    ModList.Row hand = new ModList.Row(); hand.folder = hand.name = "Leon_Clasico_Musculoso_v67";
    check(ModList.card(hand, cards) == cards.get(0), "by its name without the version");
    hand.folder = hand.name = "Otro"; hand.id = "leon-requiem";
    check(ModList.card(hand, cards) == cards.get(1), "by its id"); hand.id = "";
    check(ModList.card(hand, cards) == null, "none of that name");
    System.out.println("ModListTests: " + checks + " checks passed");
  }
}
