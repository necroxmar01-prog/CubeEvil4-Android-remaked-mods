package com.ast.re4decomp;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.file.Files;
import java.security.KeyPairGenerator;
import java.security.Signature;
import java.security.spec.ECGenParameterSpec;
import java.util.Arrays;
import java.util.List;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/** The shop's files and packs on this device (ShopFile, ShopPacks), and the packs of both folders as one list (ModSwitch). */
public final class ShopTests {
  private static File dir() throws IOException { return java.nio.file.Files.createTempDirectory("shop").toFile(); }
  private static int checks;
  private static void check(boolean ok, String what) { checks++; if (!ok) throw new AssertionError(what); }

  private static byte[] zip(String... files) throws IOException {
    ByteArrayOutputStream out = new ByteArrayOutputStream();
    try (ZipOutputStream z = new ZipOutputStream(out)) {
      for (int i = 0; i < files.length; i += 2) { z.putNextEntry(new ZipEntry(files[i])); z.write(files[i + 1].getBytes("UTF-8")); z.closeEntry(); }
    }
    return out.toByteArray();
  }
  private static String sha(byte[] b) { return ShopFile.hex(ShopPacks.sha256().digest(b)); }
  private static void put(File f, String text) throws IOException {
    f.getParentFile().mkdirs();
    try (FileOutputStream o = new FileOutputStream(f)) { o.write(text.getBytes("UTF-8")); }
  }
  private static ModPack.Done install(byte[] zip, File shop, byte[] key, boolean gentle) throws IOException {
    return ShopPacks.install(new ByteArrayInputStream(zip), sha(zip), zip.length, shop, key, gentle, null);
  }
  private static String refused(byte[] zip, String sha, long size, File shop, byte[] key, ShopPacks.Progress p) {
    try { ShopPacks.install(new ByteArrayInputStream(zip), sha, size, shop, key, true, p); return "taken"; } catch (IOException e) { return e.getMessage(); }
  }

  public static void main(String[] args) throws Exception {
    // RFC 8439, 2.3.2 (block 1), the same numbers as port/whole/tests/runtime_tests.cpp testShopFile
    byte[] key = new byte[32];
    for (int i = 0; i < 32; i++) key[i] = (byte) i;
    byte[] stream = new byte[128];
    new ShopFile.Cipher(key, new byte[] {0, 0, 0, 9, 0, 0, 0, 0x4a, 0, 0, 0, 0}).apply(stream, 0, 128);
    check(ShopFile.hex(Arrays.copyOfRange(stream, 64, 80)).equals("10f1e7e4d13b5915500fdd1fa32071c4") && stream[127] == 0x4e, "ChaCha20");

    File top = Files.createTempDirectory("shop").toFile(), mods = new File(top, "mods"), shop = new File(top, "shop");
    mods.mkdirs();
    ModSwitch.game = mods;
    ModSwitch.shop = shop;
    byte[] v1 = zip("Ashley Remake/ashley-remake.cubemod", "name=Ashley Remake\nversion=1\n", "Ashley Remake/em/pl01.drs", "SECRET BODY",
        "Ashley Remake/music/a.ogg", "OggS", "Ashley Remake/../evil", "x", "Ashley Remake/.off", "");
    ModPack.Done d = install(v1, shop, key, false);
    File pack = new File(shop, "Ashley Remake"), body = new File(pack, "em/pl01.drs");
    check(d.how == ModPack.Done.How.ADDED && ModSwitch.isOn(pack), "added and on");
    check(ShopFile.is(body) && !new String(Files.readAllBytes(body.toPath()), "ISO-8859-1").contains("SECRET"), "enciphered on the disk");
    check(ShopFile.is(new File(pack, "music/a.ogg")) && !new File(shop, "evil").exists() && !new File(shop, ".incoming").exists(), "music enciphered too, nothing outside, no rest");
    // a pack from before: its plain music is enciphered in place, once; the .cubemod and the app's notes stay
    try (OutputStream o = new FileOutputStream(new File(pack, "music/old.mp3"))) { o.write("ID3 an old song".getBytes("UTF-8")); }
    try (OutputStream o = new FileOutputStream(new File(pack, ".note"))) { o.write('x'); }
    check(ShopPacks.shut(shop, key) == 1 && ShopPacks.shut(shop, key) == 0 && ShopFile.is(new File(pack, "music/old.mp3")) && !ShopFile.is(new File(pack, ".note"))
        && ModPack.read(pack) != null, "the old plain ones enciphered");
    ShopFile.key = key;
    check(MusicStore.isSong(new File(pack, "music/old.mp3")) && MusicStore.isSong(new File(pack, "music/a.ogg")) == false, "a song read through its cipher");
    ShopFile.key = null;
    check(!MusicStore.isSong(new File(pack, "music/old.mp3")), "without the key nothing");
    new File(pack, "music/old.mp3").delete(); new File(pack, ".note").delete();
    ByteArrayOutputStream plain = new ByteArrayOutputStream();
    try (InputStream in = ShopFile.reading(body, key)) { ShopFile.copy(in, plain); }
    check(plain.toString("UTF-8").equals("SECRET BODY"), "read back");
    File a = new File(top, "a"), b = new File(top, "b");
    ShopFile.decipher(body, a, key); ShopFile.encipher(a, b, key);
    check(b.length() == body.length() && !Arrays.equals(Files.readAllBytes(b.toPath()), Files.readAllBytes(body.toPath())), "a nonce of its own each time");

    // damaged, cut, stopped, no pack: nothing changes
    byte[] v2 = zip("Ashley Remake/ashley-remake.cubemod", "name=Ashley Remake\nversion=2\n", "Ashley Remake/em/pl01.drs", "TWO");
    check(refused(v2, sha(v1), v2.length, shop, key, null).equals("damaged download"), "another file's sum");
    check(refused(v2, sha(v2), v2.length + 1, shop, key, null).equals("damaged download"), "too short");
    check(refused(v2, sha(v2), 10, shop, key, null).equals("damaged download"), "too long");
    byte[] none = zip("x/em/pl01.drs", "x");
    check(refused(none, sha(none), none.length, shop, key, null).equals("no mod pack in it"), "no pack");
    check(ModPack.read(pack).version == 1 && !new File(shop, ".incoming").exists(), "the old one stays");
    // an update: off stays off
    ModSwitch.set(shop, "Ashley Remake", false);
    check(install(v2, shop, key, true).how == ModPack.Done.How.UPDATED && ModPack.read(pack).version == 2 && !ModSwitch.isOn(pack), "updated, still off");
    check(install(v2, shop, key, true).how == ModPack.Done.How.SAME, "the same");

    // both folders are one list: a skin of a .zip and the shop's never both on; one version of a pack in one place
    put(new File(mods, "Zip Skin/em/pl01.drs"), "z");
    check(ModSwitch.set(mods, "Ashley Remake", true).equals(Arrays.asList("Zip Skin")), "the shop's on: the .zip's off");
    check(ModSwitch.set(mods, "Zip Skin", true).equals(Arrays.asList("Ashley Remake")) && !ModSwitch.isOn(pack), "and back");
    check(String.join(",", ModStore_packs(mods)).equals("Ashley Remake,Zip Skin"), "one list, by name");
    byte[] other = zip("Bosque/bosque.cubemod", "name=Bosque\nversion=3\nreplaces=Bosque Viejo\n", "Bosque/em/pl01.drs", "b");
    put(new File(mods, "Bosque Viejo/em/x.drs"), "old");
    d = install(other, shop, key, true);
    check(d.how == ModPack.Done.How.UPDATED && !new File(mods, "Bosque Viejo").exists() && d.removed.contains("Bosque Viejo"), "takes the .zip version's place");
    File in = new File(mods, ".incoming/Bosque");
    put(new File(in, "bosque.cubemod"), "name=Bosque\nversion=4\n");
    put(new File(in, "em/pl01.drs"), "four");
    ModPack.install(mods, in, "Bosque", false);
    check(!new File(shop, "Bosque").exists() && ModPack.read(ModSwitch.pack(mods, "Bosque")).version == 4, "and the other way round");

    // the owner's .zip parted into packs
    File picked = new File(top, "picked.zip"), work = new File(top, "work");
    work.mkdirs();
    Files.write(picked.toPath(), zip("One/one.cubemod", "name=Uno\nversion=7\n", "Two/two.cubemod", "version=1\n", "One/em/a.drs", "aa", "Two/em/b.drs", "b", "readme.txt", "r",
        "Old/em/c.drs", "no version"));
    List<ShopPacks.Found> packs = ShopPacks.find(picked, "picked.zip", work);
    check(packs.size() == 3 && packs.get(1).folder.equals("One") && packs.get(1).pack.id.equals("one") && packs.get(1).pack.version == 7 && !packs.get(1).plain,
        "two packs with a version");
    check(packs.get(0).folder.equals("Old") && packs.get(0).plain, "and one without");
    ShopPacks.Ready r = ShopPacks.part(packs.get(1), 7, work);
    byte[] up = Files.readAllBytes(r.zip.toPath());
    check(r.sha.equals(sha(up)) && r.name.equals("Uno"), "its sum");
    check(install(up, shop, key, false).label().equals("One v7") && ShopFile.is(new File(shop, "One/em/a.drs")), "what goes up can be installed");

    // any mod of his, without a .cubemod: a folder (his own example), files at the top, several, deeper, nothing of the game
    Files.write(picked.toPath(), zip("Escena Iglesia Ashley/Evd/r117s00.evd", "scene", "Escena Iglesia Ashley/leeme.txt", "t"));
    packs = ShopPacks.find(picked, "a.zip", work);
    check(packs.size() == 1 && packs.get(0).plain && packs.get(0).pack.id.equals("escena-iglesia-ashley") && packs.get(0).pack.name.equals("Escena Iglesia Ashley"), "a plain folder");
    r = ShopPacks.part(packs.get(0), 1, work);
    String first = r.sha;
    up = Files.readAllBytes(r.zip.toPath());
    check(install(up, shop, key, false).label().equals("Escena Iglesia Ashley v1") && ShopFile.is(new File(shop, "Escena Iglesia Ashley/Evd/r117s00.evd")), "gets its file and installs");
    check(ShopPacks.part(packs.get(0), 1, work).sha.equals(first) && !ShopPacks.part(packs.get(0), 2, work).sha.equals(first), "the same files, the same sum");
    up = Files.readAllBytes(ShopPacks.part(packs.get(0), 2, work).zip.toPath());
    check(install(up, shop, key, true).how == ModPack.Done.How.UPDATED, "its next version is an update");
    Files.write(picked.toPath(), zip("em/pl00.drs", "x", "ss/a.dat", "y"));
    packs = ShopPacks.find(picked, "Cañón Ágil_v3.zip", work);
    check(packs.size() == 1 && packs.get(0).pack.id.equals("canon-agil") && packs.get(0).folder.equals("Cañón Ágil"), "the whole .zip: " + packs.get(0).pack.id);
    r = ShopPacks.part(packs.get(0), 1, work);
    check(install(Files.readAllBytes(r.zip.toPath()), shop, key, false).label().equals("Cañón Ágil v1") && new File(shop, "Cañón Ágil/em/pl00.drs").isFile(), "installs too");
    Files.write(picked.toPath(), zip("Mods/Uno/em/a.drs", "x", "Mods/Dos v2/files/em/b.drs", "y", "Mods/Dos v2/dos.cubemod", "name=Dos\n"));
    packs = ShopPacks.find(picked, "a.zip", work);
    check(packs.size() == 2 && packs.get(0).folder.equals("Dos") && packs.get(1).root.equals("Mods/Uno"), "deeper, several");
    up = Files.readAllBytes(ShopPacks.part(packs.get(0), 5, work).zip.toPath());
    check(install(up, shop, key, false).label().equals("Dos v5"), "a file without a version gives way");
    Files.write(picked.toPath(), zip("fotos/a.jpg", "x", "b.txt", "y"));
    check(ShopPacks.find(picked, "a.zip", work).isEmpty(), "no mod in it");
    check(ShopPacks.id("模组").matches("mod-[0-9a-f]{12}") && ShopPacks.title("v2").equals("v2"), "names");

    // the cards: a kind by the files, the picture beside the folders (not among the game's), the pack's own words
    Files.write(picked.toPath(), zip("Mi Pistola/em/wep02.drs", "x", "Mi Pistola/screenshot.PNG", "png!", "Voces/sound/a.adp", "s", "Leon X/em/pl00.drs", "l", "Leon X/ss/a.dat", "l",
        "Golpes/melee/fists.dat", "f", "Uno/uno.cubemod", "name=Uno\nversion=2\nauthor=Dev\nabout=Una prueba\nkind=play\n", "Uno/em/pl01.drs", "u", "Uno/uno.jpg", "jpg!", "Uno/a.jpg", "no"));
    StringBuilder kinds = new StringBuilder();
    for (ShopPacks.Found f : ShopPacks.find(picked, "a.zip", work)) kinds.append(f.folder).append('=').append(f.kind).append(' ');
    check(kinds.toString().equals("Golpes=play Leon X=character Mi Pistola=weapon Uno=play Voces=sound "), kinds.toString());
    packs = ShopPacks.find(picked, "a.zip", work);
    check(new String(ShopPacks.picture(packs.get(2), packs.get(2).picture), "UTF-8").equals("png!") && new String(ShopPacks.picture(packs.get(3), packs.get(3).picture), "UTF-8").equals("jpg!") && ShopPacks.picture(packs.get(0), packs.get(0).picture) == null, "pictures");
    // the same mod from its folder on the phone gives the very same .zip as from a .zip
    File inst = new File(dir(), "Mi Doblaje_v2");
    for (String[] f : new String[][] {{"voice/bio4evt.xwb", "WAVES"}, {"em/pl00.drs", "BODY"}, {".off", ""}, {"as wep01/em/wep01.drs", "MADE HERE"}, {"foto.jpg", "jpg!"}}) {
      File to = new File(inst, f[0]);
      to.getParentFile().mkdirs();
      try (OutputStream o = new FileOutputStream(to)) { o.write(f[1].getBytes("UTF-8")); }
    }
    ShopPacks.Found here = ShopPacks.of(inst);
    check(here.plain && here.pack.id.equals("mi-doblaje") && here.folder.equals("Mi Doblaje") && here.pictures.size() == 1 && here.bytes == 13, "an installed mod: " + here.pack.id + " " + here.bytes);
    File w1 = dir(), w2 = dir(), z = new File(w1, "Mi Doblaje.zip");
    try (java.util.zip.ZipOutputStream o = new java.util.zip.ZipOutputStream(new FileOutputStream(z))) {
      for (String[] f : new String[][] {{"em/pl00.drs", "BODY"}, {"voice/bio4evt.xwb", "WAVES"}, {"foto.jpg", "jpg!"}}) { o.putNextEntry(new java.util.zip.ZipEntry(f[0])); o.write(f[1].getBytes("UTF-8")); }
    }
    ShopPacks.Found zipped = ShopPacks.find(z, "Mi Doblaje.zip", w1).get(0);
    check(ShopPacks.part(here, 3, w2).sha.equals(ShopPacks.part(zipped, 3, w1).sha) && new String(ShopPacks.picture(here, here.picture), "UTF-8").equals("jpg!"), "folder and .zip the same");
    File bare0 = new File(dir(), "Nada"); bare0.mkdirs();
    check(ShopPacks.of(bare0) == null, "an empty one is none");
    ShopCards.Card page = new ShopCards.Card("a", "A", 1, 1, "", 0, "", "Corto", "", "a/x.jpg", 0, "Largo\n- uno\n* dos", "1:a/1-b.jpg 3:a/3-c.jpg");
    check(ShopCards.story(page).equals("Corto\n\nLargo\n  •  uno\n  •  dos"), "the page's text");
    check(ShopCards.places(page).equals(java.util.Arrays.asList(1, 3)) && ShopCards.free(page) == 2 && ShopCards.picture(page, 3).equals("a/3-c.jpg")
        && ShopCards.picture(page, 0).equals("a/x.jpg") && ShopCards.picture(page, 2).isEmpty(), "the page's pictures");
    ShopCards.Card bare = new ShopCards.Card("b", "B", 1, 1, "", 0, "", "", "", "b/x.jpg", 0);
    check(ShopCards.places(bare).equals(java.util.Arrays.asList(0)) && ShopCards.story(bare).isEmpty() && ShopCards.free(bare) == 1, "a card without a page");
    check(packs.get(3).pack.author.equals("Dev") && packs.get(3).pack.about.equals("Una prueba"), "the pack's words");
    install(Files.readAllBytes(ShopPacks.part(packs.get(2), 1, work).zip.toPath()), shop, key, false);
    check(new File(shop, "Mi Pistola/em/wep02.drs").isFile() && !new File(shop, "Mi Pistola/screenshot.PNG").exists(), "no picture among the files");
    // a modest phone gets the light version where there is one, not over the mod it has, each once
    List<ShopCards.Card> modest = Arrays.asList(card("pueblo", "Pueblo", 1, 1, 1, "", "", 0), card("voces", "Voces", 1, 1, 1, "", "", 0), card("pueblo-ligero", "Pueblo (ligero)", 1, 1, 1, "", "", 0));
    java.util.Set<String> own = new java.util.HashSet<>(Arrays.asList("pueblo"));
    List<ShopCards.Card> got = ShopCards.light(modest, modest, new java.util.HashSet<>());
    check(got.size() == 2 && got.get(0).id.equals("pueblo-ligero") && got.get(1).id.equals("voces"), "the light version");
    check(ShopCards.light(modest.subList(0, 1), modest, own).get(0).id.equals("pueblo"), "the mod it has is updated");

    List<ShopCards.Card> all = Arrays.asList(card("a", "Leon Árbol", 2, 50, 9, "Pepe", "character", 4), card("b", "Bosque", 1, 10, 30, "Ana", "weapon", 9), card("c", "Voces", 3, 70, 20, "", "sound", 0));
    java.util.Map<String, Integer> have = new java.util.HashMap<>();
    check(ids(ShopCards.pick(all, 0, "", ShopCards.BY_DOWNLOADS, have)).equals("bac") && ids(ShopCards.pick(all, 0, "", ShopCards.BY_DATE, have)).equals("bca")
        && ids(ShopCards.pick(all, 0, " ", ShopCards.BY_NAME, have)).equals("bac") && ids(ShopCards.pick(all, 0, "", ShopCards.BY_SIZE, have)).equals("bac"), "orders");
    check(ids(ShopCards.pick(all, 0, "arbol PEPE", 0, have)).equals("a") && ids(ShopCards.pick(all, 4, "", 0, have)).equals("c") && ShopCards.pick(all, ShopCards.MINE, "", 0, have).isEmpty(), "search, tabs");
    have.put("c", 2); have.put("a", 2);
    check(ids(ShopCards.pick(all, 0, "", 0, have)).equals("cba") && ids(ShopCards.pick(all, ShopCards.MINE, "", 0, have)).equals("ca"), "an update first, mine");
    check(ShopCards.popular(all).equals(new java.util.HashSet<>(Arrays.asList("a", "b"))), "popular: three people at least");

    // mods installed by hand, without an id or under another one (DevJunior, 27.12.2026: "no detecta mis mods instalados")
    File hand = dir(), store = dir();
    ModSwitch.shop = store; ModSwitch.game = hand;
    put(new File(hand, "Remake_Hierbas/em/a.drs"), "old");
    put(new File(hand, "Leon_Clasico_Musculoso_v67/em/pl00.drs"), "x");
    put(new File(hand, "Leon_Clasico_Musculoso_v67/.off"), "");
    put(new File(hand, "Z9JKLY5RU0JKH0ZKRIJIB7VRJ FBX/em/pl01.drs"), "x");
    put(new File(hand, "Escena Iglesia Ashley/Evd/a.evd"), "x");
    put(new File(hand, "Escena Iglesia Ashley/escena-iglesia.cubemod"), "name=Escena Iglesia Ashley\nversion=1\n");
    put(new File(hand, "Halo SMG/em/w.drs"), "x");
    put(new File(hand, "Halo SMG/other.cubemod"), "name=Halo SMG\nversion=9\n");
    put(new File(hand, "Dante/em/b.drs"), "x");
    List<ShopCards.Card> cards = Arrays.asList(card("hierbas", "Remake Hierbas", 2, 1, 0, "", "", 0), card("leon-musculoso", "Leon Clasico Musculoso", 67, 1, 0, "", "", 0),
        card("ashley-remake", "Ashley Remake", 5, 1, 0, "", "", 0), card("escena-iglesia-ashley", "Escena Iglesia Ashley", 1, 1, 0, "", "", 0),
        card("halo-smg", "Halo SMG", 3, 1, 0, "", "", 0), card("other", "Otro", 9, 1, 0, "", "", 0), card("sg09", "SG-09", 2, 1, 0, "", "", 0));
    java.util.Map<String, Integer> found = ShopPacks.have(cards, ModSwitch.all(store));
    check(found.equals(java.util.Map.of("hierbas", 0, "leon-musculoso", 67, "ashley-remake", 0, "escena-iglesia-ashley", 1, "other", 9)), "installed by hand: " + found);
    check(ShopCards.isUpdate(cards.get(0), found) && !ShopCards.isUpdate(cards.get(1), found) && ShopCards.isUpdate(cards.get(2), found) && !ShopCards.isUpdate(cards.get(3), found), "what is an update");
    byte[] herbs = zip("Hierbas Nuevas/hierbas.cubemod", "name=Remake Hierbas\nversion=2\n", "Hierbas Nuevas/em/a.drs", "new");
    byte[] lock = new byte[32];
    ModPack.Done up2 = ShopPacks.install(new ByteArrayInputStream(herbs), sha(herbs), herbs.length, store, lock, true, null, ShopPacks.versions(cards.get(0), cards, ModSwitch.all(store)));
    check(up2.how == ModPack.Done.How.UPDATED && !new File(hand, "Remake_Hierbas").exists() && ModSwitch.isOn(new File(store, "Hierbas Nuevas")), "the update takes the old one's place, on as it was");
    check(ShopPacks.have(cards, ModSwitch.all(store)).get("hierbas") == 2 && new File(hand, "Dante").isDirectory(), "up to date, the others untouched");
    // "new" beside the title's mods
    List<ShopCards.Card> two = Arrays.asList(card("a", "A", 2, 1, 100, "", "", 0), card("b", "B", 1, 1, 200, "", "", 0));
    check(ShopCards.news(two, java.util.Map.of(), -1) && ShopCards.news(two, java.util.Map.of(), 150) && !ShopCards.news(two, java.util.Map.of(), 200), "news since the last look");
    check(ShopCards.news(two, java.util.Map.of("a", 1), 200) && !ShopCards.news(two, java.util.Map.of("a", 2, "b", 1), -1), "an update is news, what is here is not");
    ModSwitch.shop = null; ModSwitch.game = null;
    ModSwitch.delete(hand); ModSwitch.delete(store);

    // the signature's two numbers, of 64 digits each whatever their size
    KeyPairGenerator g = KeyPairGenerator.getInstance("EC");
    g.initialize(new ECGenParameterSpec("secp256r1"));
    java.security.KeyPair pair = g.generateKeyPair();
    for (int i = 0; i < 600; i++) {
      Signature s = Signature.getInstance("SHA256withECDSA");
      s.initSign(pair.getPrivate());
      s.update((byte) i);
      byte[] der = s.sign();
      String rs = ShopPacks.rs(der);
      check(rs.length() == 128, "length " + rs.length());
      Signature v = Signature.getInstance("SHA256withECDSAinP1363Format");
      v.initVerify(pair.getPublic());
      v.update((byte) i);
      check(v.verify(ShopFile.unhex(rs)), "signature " + i);
    }
    ModSwitch.delete(top);
    System.out.println("ShopTests: " + checks + " checks ok");
  }

  private static ShopCards.Card card(String id, String name, int version, long size, long updated, String author, String kind, int downloads) {
    return new ShopCards.Card(id, name, version, size, "", updated, author, "", kind, "", downloads);
  }
  private static String ids(List<ShopCards.Card> l) { StringBuilder b = new StringBuilder(); for (ShopCards.Card c : l) b.append(c.id); return b.toString(); }

  private static String[] ModStore_packs(File mods) {  // (ModStore itself needs Android)
    return Arrays.stream(ModSwitch.all(mods)).map(File::getName).filter(n -> !n.startsWith(".")).toArray(String[]::new);
  }
}
