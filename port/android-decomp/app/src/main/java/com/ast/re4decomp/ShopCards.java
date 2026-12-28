package com.ast.re4decomp;

import java.text.Normalizer;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;

/**
 * The mod library's cards (DevJunior, 26.12.2026, with a picture: "Mira esto es lo que busco"): which kind a mod is, and what
 * the list shows for a kind, a search and an order. Plain java, so the tests run without Android (tests/ShopTests.java).
 */
final class ShopCards {
  /** The kinds the shop knows (port/shop/worker.js): the list's tabs in this order. */
  static final String[] KINDS = {"character", "weapon", "play", "sound"};
  /** The tabs: all, one a kind, the ones on this phone. */
  static final int ALL = 0, MINE = KINDS.length + 1, TABS = KINDS.length + 2;
  static final int BY_DOWNLOADS = 0, BY_DATE = 1, BY_NAME = 2, BY_SIZE = 3;

  static final class Card {
    final String id, name, author, about, kind, picture, sha;
    final int version, downloads;
    final long size, updated;
    /** The page's long text; the places (1 to SHOTS) of its pictures and their names in the bucket, in order. */
    final String details;
    final java.util.TreeMap<Integer, String> shots = new java.util.TreeMap<>();
    Card(String id, String name, int version, long size, String sha, long updated, String author, String about, String kind,
         String picture, int downloads) {
      this(id, name, version, size, sha, updated, author, about, kind, picture, downloads, "", "");
    }
    /** `shots`: "1:name 2:name", as the shop lists them. */
    Card(String id, String name, int version, long size, String sha, long updated, String author, String about, String kind,
         String picture, int downloads, String details, String shots) {
      this.details = details;
      for (String s : shots.split(" ")) if (s.matches("[1-9]:.+")) this.shots.put(s.charAt(0) - '0', s.substring(2));
      this.id = id; this.name = name; this.version = version; this.size = size; this.sha = sha; this.updated = updated;
      this.author = author; this.about = about; this.kind = kind; this.picture = picture; this.downloads = downloads;
    }
  }

  static final int SHOTS = 4;

  /** A mod's version for modest phones is a card of its own, by this ending of its id. */
  static final String LIGHT = "-ligero";

  /** What a phone with the profile "Low" gets for the cards asked for (DevJunior, 28.12.2026): the light version where there
   *  is one, the mod itself where it is here already (`have`: its update) or asked for with the light one. */
  static List<Card> light(List<Card> many, List<Card> all, java.util.Set<String> have) {
    final java.util.Map<String, Card> by = new java.util.LinkedHashMap<>();
    for (Card c : many) {
      Card take = c;
      if (!have.contains(c.id)) for (Card o : all) if (o.id.equals(c.id + LIGHT)) take = o;
      by.put(take.id, take);
    }
    return new ArrayList<>(by.values());
  }

  /** The pictures' places as the page shows them: its own, else the card's square one (0), else none. */
  static List<Integer> places(Card c) {
    List<Integer> out = new ArrayList<>(c.shots.keySet());
    if (out.isEmpty() && !c.picture.isEmpty()) out.add(0);
    return out;
  }

  static String picture(Card c, int place) { String s = place == 0 ? c.picture : c.shots.get(place); return s == null ? "" : s; }

  /** The first place without a picture, 0 none. */
  static int free(Card c) {
    for (int i = 1; i <= SHOTS; i++) if (!c.shots.containsKey(i)) return i;
    return 0;
  }

  /** What the page says about a mod: the short text, then the long one; "- " and "* " at a line's start are points. */
  static String story(Card c) {
    StringBuilder b = new StringBuilder(c.about.trim());
    if (!c.details.trim().isEmpty()) {
      if (b.length() > 0) b.append("\n\n");
      for (String l : c.details.trim().split("\n", -1)) b.append(l.matches("\\s*[-*•]\\s+.*") ? "  •  " + l.replaceFirst("\\s*[-*•]\\s+", "") : l).append('\n');
    }
    return b.toString().trim();
  }

  private ShopCards() {}

  /** What a mod is by its files: sounds alone, weapons alone, a figure, new moves, otherwise the look of things and places. */
  static String kind(List<String> files) {
    boolean sound = false, weapon = false, figure = false, play = false, other = false;
    for (String f : files) {
      String l = "/" + f.toLowerCase(Locale.ROOT), last = l.substring(l.lastIndexOf('/') + 1);
      if (last.endsWith(".cubemod") || last.endsWith(".txt") || last.endsWith(".cfg")) continue;
      if (l.contains("/sound/") || l.contains("/music/") || l.contains("/snd/") || l.contains("/voice/")) sound = true;
      else if (l.contains("/melee/") || l.contains("/evd/") || l.contains("/event/")) play = true;
      else if (l.contains("/em/") && last.startsWith("wep")) weapon = true;
      else if (l.contains("/em/")) figure = true;
      else other = true;
    }
    if (figure) return KINDS[0];
    if (play) return KINDS[2];
    if (weapon || other) return KINDS[1];
    return sound ? KINDS[3] : KINDS[1];
  }

  static String plain(String s) {
    return Normalizer.normalize(s, Normalizer.Form.NFD).replaceAll("\\p{M}+", "").toLowerCase(Locale.ROOT);
  }

  /** The cards of a tab whose name, author or text has every word of `search`, in the order `by`; updates come first. */
  static List<Card> pick(List<Card> all, int tab, String search, int by, Map<String, Integer> have) {
    List<Card> out = new ArrayList<>();
    String[] words = plain(search).trim().split("\\s+");
    for (Card c : all) {
      if (tab == MINE ? !have.containsKey(c.id) : tab != ALL && !KINDS[tab - 1].equals(c.kind)) continue;
      String text = plain(c.name + " " + c.author + " " + c.about);
      boolean fits = true;
      for (String w : words) fits &= text.contains(w);
      if (fits) out.add(c);
    }
    Comparator<Card> name = (a, b) -> plain(a.name).compareTo(plain(b.name)), order = name;
    if (by == BY_DOWNLOADS) order = (a, b) -> Integer.compare(b.downloads, a.downloads);
    if (by == BY_DATE) order = (a, b) -> Long.compare(b.updated, a.updated);
    if (by == BY_SIZE) order = (a, b) -> Long.compare(a.size, b.size);
    final Comparator<Card> then = order;
    Collections.sort(out, (a, b) -> {
      int c = Boolean.compare(isUpdate(b, have), isUpdate(a, have));
      if (c == 0) c = then.compare(a, b);
      return c != 0 ? c : name.compare(a, b);
    });
    return out;
  }

  static boolean isUpdate(Card c, Map<String, Integer> have) {
    Integer v = have.get(c.id);
    return v != null && v < c.version;
  }

  /** "New" beside the title's mods: an update for one that is here, or a mod that came or changed since `seen` (-1: any). */
  static boolean news(List<Card> cards, Map<String, Integer> have, long seen) {
    for (Card c : cards) if (isUpdate(c, have) || c.updated > seen && !have.containsKey(c.id)) return true;
    return false;
  }

  /** The three most taken, by three people at least. */
  static Set<String> popular(List<Card> all) {
    List<Card> by = new ArrayList<>(all);
    Collections.sort(by, (a, b) -> Integer.compare(b.downloads, a.downloads));
    Set<String> out = new HashSet<>();
    for (Card c : by) if (c.downloads >= 3 && out.size() < 3) out.add(c.id);
    return out;
  }
}
