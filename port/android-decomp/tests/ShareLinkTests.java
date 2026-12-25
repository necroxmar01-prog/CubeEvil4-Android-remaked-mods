package com.ast.re4decomp;

import java.io.*;
import java.net.*;
import java.nio.file.Files;
import java.util.*;

/** ShareLink with both phones in this process, over 127.0.0.1. */
public final class ShareLinkTests {
  static void check(boolean ok, String what) { if (!ok) throw new AssertionError(what); }
  static void write(File f, String s) throws IOException { f.getParentFile().mkdirs(); Files.write(f.toPath(), s.getBytes("UTF-8")); }
  static String text(File f) throws IOException { return new String(Files.readAllBytes(f.toPath()), "UTF-8"); }

  static List<InetAddress> here() throws IOException { return Collections.singletonList(InetAddress.getByName("127.0.0.1")); }

  public static void main(String[] args) throws Exception {
    // what a pack may not hold
    for (String bad : new String[] {"", "..", "../a", "a/../b", "/etc/x", "a//b", "a/.off", ".off", "a\\b", "a\nb", "c:x", "a/", "a/.off-files", "a/b/c/d/e/f/g/h/i/j/k/l/m"})
      check(!ShareLink.goodPath(bad), "taken: " + bad);
    for (String good : new String[] {"em/pl00.drs", ".off-files", "as em_wep01.drs/em/wep02.drs", "música/ñ.sfd"}) check(ShareLink.goodPath(good), "refused: " + good);
    String code = ShareLink.newCode();
    check(code.equals(ShareLink.cleanCode(" " + ShareLink.showCode(code).toLowerCase() + "\n")), "code");
    check(ShareLink.cleanCode("ABCD-EFG") == null && ShareLink.cleanCode("ABCD-EFG1") == null, "bad code");

    File dir = Files.createTempDirectory("share").toFile(), a = new File(dir, "a/mods"), b = new File(dir, "b/mods");
    File app = new File(dir, "a.apk"), got = new File(dir, "b/update.apk");
    byte[] big = new byte[3 << 20];
    new Random(4).nextBytes(big);
    Files.write(app.toPath(), big);
    write(new File(a, "Combat/melee/moves.dat"), "version two");
    write(new File(a, "Combat/melee/same.dat"), "the same");
    write(new File(a, "Combat/melee/combat.cfg"), "hers");
    write(new File(a, "Skin/em/pl00.drs"), "a skin");
    write(new File(a, "Guns/em/wep01.drs"), "one");
    write(new File(a, "Guns/em/wep02.drs"), "two");
    write(new File(a, "Guns/.off-files"), "em/wep02.drs\n");
    write(new File(a, "Secret/em/pl01.drs"), "not offered");
    write(new File(a, "Equal/st1/r100.dat"), "equal");
    write(new File(a, "Empty/zero.dat"), "");
    // the taking one: an older pack, switched off, a weapon left out, tuned, with a file the new one lacks
    write(new File(b, "Combat/melee/moves.dat"), "version one");
    write(new File(b, "Combat/melee/same.dat"), "the same");
    write(new File(b, "Combat/melee/gone.dat"), "no longer in it");
    write(new File(b, "Combat/melee/ganado.cfg"), "his");
    write(new File(b, "Combat/.off"), "");
    write(new File(b, "Combat/.off-files"), "em/wep09.drs\n");
    write(new File(b, "Equal/st1/r100.dat"), "equal");
    write(new File(b, "OldSkin/em/pl00.drs"), "his skin");
    write(new File(b, "Lost/.share-x"), "");

    ShareLink.Offer o = ShareLink.offer(700, "1.2.9-core", app, a, Arrays.asList("Combat", "Skin", "Guns", "Equal", "Empty"), null);
    try (ShareLink.Giver g = new ShareLink.Giver(o, app, a, code, 0)) {
      // another code: nothing, and the other one learns only that somebody shares
      try { ShareLink.find(here(), g.port(), "ABCDEFGH", null); check(false, "the wrong code"); }
      catch (ShareLink.NotFound e) { check(e.seen, "seen"); }
      try (ShareLink.Taker t = ShareLink.find(here(), g.port(), code, null)) {
        check(t.offer.build == 700 && t.offer.version.equals("1.2.9-core") && t.offer.app.size == big.length && t.offer.packs.size() == 5, "list");
        ShareLink.compare(t.offer, b, null);
        Map<String, Integer> s = new HashMap<>();
        for (ShareLink.Pack p : t.offer.packs) s.put(p.name, p.state);
        check(s.get("Combat") == ShareLink.CHANGED && s.get("Skin") == ShareLink.NEW && s.get("Equal") == ShareLink.SAME, "states " + s);
        long[] last = {0, 0};
        List<String> off = t.take(Arrays.asList("Combat", "Skin", "Guns", "Empty"), b, got, (d, n) -> { last[0] = d; last[1] = n; return true; });
        check(last[0] == last[1], "progress " + last[0] + "/" + last[1]);
        check(off.equals(Collections.singletonList("OldSkin")), "switched off " + off);
      }
      check(Arrays.equals(Files.readAllBytes(got.toPath()), big), "the app");
      check(text(new File(b, "Combat/melee/moves.dat")).equals("version two") && !new File(b, "Combat/melee/gone.dat").exists(), "replaced");
      check(text(new File(b, "Combat/melee/same.dat")).equals("the same"), "unchanged file");
      check(text(new File(b, "Combat/melee/ganado.cfg")).equals("his") && new File(b, "Combat/.off").exists()
          && text(new File(b, "Combat/.off-files")).equals("em/wep09.drs\n"), "his own choices");
      check(ModSwitch.isOn(new File(b, "Skin")) && !ModSwitch.isOn(new File(b, "OldSkin")), "the new skin on");
      check(ModSwitch.fileOn(new File(b, "Guns"), "em/wep01.drs") && !ModSwitch.fileOn(new File(b, "Guns"), "em/wep02.drs"), "weapons");
      check(!new File(b, "Secret").exists() && new File(b, "Empty/zero.dat").isFile(), "only the chosen ones");
      check(!new File(b, ShareLink.TEMP).exists() && !new File(b, ShareLink.OLD).exists(), "nothing left over");

      // the same once more: nothing changed (his own tuning does not count)
      try (ShareLink.Taker t = ShareLink.find(here(), g.port(), code, null)) {
        ShareLink.compare(t.offer, b, null);
        for (ShareLink.Pack p : t.offer.packs) check(p.state == ShareLink.SAME, "again " + p.name + " " + p.state);
      }
      // stopped halfway: the old pack stays whole
      write(new File(b, "Combat/melee/moves.dat"), "version one");
      try (ShareLink.Taker t = ShareLink.find(here(), g.port(), code, null)) {
        t.take(Collections.singletonList("Combat"), b, got, (d, n) -> false);
        check(false, "stopped");
      } catch (ShareLink.Stopped e) { /* right */ }
      check(text(new File(b, "Combat/melee/moves.dat")).equals("version one") && !got.exists(), "stopped: the old one");
      // a file changed after the list was made: refused, the old pack stays
      write(new File(a, "Combat/melee/moves.dat"), "version 2.1");
      try (ShareLink.Taker t = ShareLink.find(here(), g.port(), code, null)) {
        t.take(Collections.singletonList("Combat"), b, null, null);
        check(false, "a damaged file");
      } catch (IOException e) { check(e.getMessage().startsWith("damaged"), e.toString()); }
      check(text(new File(b, "Combat/melee/moves.dat")).equals("version one"), "damaged: the old one");
      // guessing: after 20 wrong codes nobody gets anything more
      for (int i = 0; i < 25; i++) try { ShareLink.find(here(), g.port(), "ABCDEFG" + "ABCDEFGHJKLMNPQRSTUVWXYZ23456789".charAt(i), null).close(); } catch (ShareLink.NotFound e) { /* right */ }
      check(g.shut(), "guessing goes on");
      try { ShareLink.find(here(), g.port(), code, null); check(false, "open after guessing"); } catch (ShareLink.NotFound e) { /* right */ }
    }
    // a false phone that listens at the same place: it does not know the code, its list is not taken
    try (ServerSocket s = new ServerSocket(0)) {
      Thread t = new Thread(() -> {
        try (Socket c = s.accept()) {
          DataOutputStream out = new DataOutputStream(c.getOutputStream());
          out.writeInt(0x43453453); out.writeByte(1); out.write(new byte[16]);
          new DataInputStream(c.getInputStream()).readFully(new byte[48]);
          byte[] list = ShareLink.write(new ShareLink.Offer());
          out.writeInt(list.length); out.write(list); out.write(new byte[32]);
        } catch (IOException e) { /* gone */ }
      });
      t.start();
      try { ShareLink.find(here(), s.getLocalPort(), code, null); check(false, "a false phone"); } catch (ShareLink.NotFound e) { /* right */ }
    }
    // a list with a bad path, though signed
    ShareLink.Offer bad = new ShareLink.Offer();
    ShareLink.Pack p = new ShareLink.Pack();
    p.name = "X";
    ShareLink.Item i = new ShareLink.Item();
    i.path = "../../x"; i.size = 1; i.hash = new byte[32];
    p.files.add(i); bad.packs.add(p);
    try { ShareLink.read(ShareLink.write(bad)); check(false, "a bad path"); } catch (IOException e) { /* right */ }
    // an update cut off between its two steps
    write(new File(b, ".share-old/Cut/em/x.dat"), "old");
    ShareLink.recover(b);
    check(text(new File(b, "Cut/em/x.dat")).equals("old") && !new File(b, ".share-old").exists(), "recover");
    System.out.println("ShareLinkTests: all right");
  }
}
