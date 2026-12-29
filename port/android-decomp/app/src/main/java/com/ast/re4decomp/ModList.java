package com.ast.re4decomp;

import java.io.File;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.List;
import java.util.Locale;

/**
 * The installed mods as the "Mods" window shows them (DevJunior, 26.12.2026, with a picture: "Y mira interfaz para el menú de
 * mods"): each pack with its name, kind, size, picture and state, and which of them a tab, a kind, a search and an order leave.
 * Plain java, so the tests run without Android (tests/ModListTests.java).
 */
final class ModList {
  static final int ALL = 0, ON = 1, OFF = 2;
  static final int BY_NAME = 0, BY_DATE = 1, BY_SIZE = 2;

  static final class Row {
    /** The folder (what ModSwitch takes) and what is shown. */
    String folder = "", id = "", name = "", author = "", about = "", kind = "";
    int version, files, songs, models, used;
    long bytes, date;
    boolean on, weapons;
    /** The pack's picture, enciphered or not (ShopFile.open); null none. */
    File picture;

    /** In use: switched on, and one of nothing but weapons only with a weapon that has a model of it. */
    boolean active() { return on && (!weapons || used > 0); }
    /** It has more to choose than on and off. */
    boolean choices() { return models > 0 || songs > 0; }
  }

  private ModList() {}

  /** The pack in the folder `pack`. */
  static Row row(File pack) {
    Row r = new Row();
    r.folder = r.name = pack.getName();
    List<String> files = new ArrayList<>();
    walk(pack, "", files, r);
    r.files = files.size();
    r.on = ModSwitch.isOn(pack);
    ModPack p = ModPack.read(pack);
    if (p != null) {
      r.id = p.id;
      r.name = p.name;
      r.version = p.version;
      r.author = p.author;
      r.about = p.about;
      r.kind = p.kind;
      File own = r.picture;
      for (String end : new String[] {".jpg", ".jpeg", ".png", ".webp"}) if (new File(pack, p.id + end).isFile()) own = new File(pack, p.id + end);
      r.picture = own;
    }
    if (!java.util.Arrays.asList(ShopCards.KINDS).contains(r.kind)) r.kind = ShopCards.kind(files);
    List<String[]> models = ModSwitch.models(pack);
    r.models = models.size();
    for (String[] m : models) if (!m[1].isEmpty()) r.used++;
    r.weapons = r.models > 0 && ModSwitch.onlyWeapons(pack);
    r.songs = r.models > 0 || r.folder.equals(MusicStore.PACK) ? 0 : MusicStore.tracks(pack).size();
    return r;
  }

  private static void walk(File dir, String below, List<String> files, Row r) {
    File[] all = dir.listFiles();
    if (all == null) return;
    java.util.Arrays.sort(all);
    for (File f : all) {
      if (f.isDirectory()) { walk(f, below + f.getName() + "/", files, r); continue; }
      r.bytes += f.length();
      r.date = Math.max(r.date, f.lastModified());
      String rel = below + f.getName();
      if (f.getName().startsWith(".")) continue;
      if (ModPack.isPicture(rel)) { if (r.picture == null) r.picture = f; continue; }
      files.add(rel);
    }
  }

  /** A pack's name without what only tells its version: "Leon_Clasico_Musculoso_v67" and "Leon Clasico Musculoso" are one. */
  static String bare(String name) {
    return ShopCards.plain(name).replaceAll("[_\\-\\s]+", " ").trim().replaceAll("( v\\d+[a-z0-9.]*)$", "");
  }

  /** The library's card of an installed pack: by its id, else by its name; null none. For a pack without a picture of its own
   *  (DevJunior, 28.12.2026: "no aparece imagen en los mods": those added by hand, or published without one, had two letters). */
  static ShopCards.Card card(Row r, List<ShopCards.Card> cards) {
    for (ShopCards.Card c : cards) if (!r.id.isEmpty() && c.id.equals(r.id)) return c;
    for (ShopCards.Card c : cards) {
      String name = bare(c.name);
      if (!name.isEmpty() && (name.equals(bare(r.name)) || name.equals(bare(r.folder)))) return c;
    }
    return null;
  }

  static int count(List<Row> all, int tab) {
    int n = 0;
    for (Row r : all) if (tab == ALL || r.active() == (tab == ON)) n++;
    return n;
  }

  /** The rows of a tab and a kind ("" every one) whose name, author or text has every word of `search`, in the order `by`. */
  static List<Row> pick(List<Row> all, int tab, String kind, String search, int by) {
    String[] words = ShopCards.plain(search).trim().split("\\s+");
    List<Row> out = new ArrayList<>();
    for (Row r : all) {
      if (tab != ALL && r.active() != (tab == ON) || !kind.isEmpty() && !kind.equals(r.kind)) continue;
      String text = ShopCards.plain(r.name + " " + r.folder + " " + r.author + " " + r.about);
      boolean fits = true;
      for (String w : words) fits &= text.contains(w);
      if (fits) out.add(r);
    }
    Comparator<Row> name = (a, b) -> a.name.toLowerCase(Locale.ROOT).compareTo(b.name.toLowerCase(Locale.ROOT));
    Collections.sort(out, by == BY_DATE ? ((Comparator<Row>) (a, b) -> Long.compare(b.date, a.date)).thenComparing(name)
        : by == BY_SIZE ? ((Comparator<Row>) (a, b) -> Long.compare(b.bytes, a.bytes)).thenComparing(name) : name);
    return out;
  }
}
