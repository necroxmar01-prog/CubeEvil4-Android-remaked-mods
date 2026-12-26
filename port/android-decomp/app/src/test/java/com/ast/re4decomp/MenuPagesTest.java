package com.ast.re4decomp;

import static org.junit.Assert.*;

import android.app.Activity;
import android.app.Application;
import android.os.Looper;
import android.widget.LinearLayout;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.lang.reflect.Proxy;
import java.time.Duration;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.Shadows;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

/**
 * Every page of the menu opens, with what it does a moment later on the main thread (DevJunior's report 24.12.2026: the
 * app closed on opening "Multiplayer", the tenth page, because the list of the pages' places had nine).
 */
@RunWith(org.robolectric.RobolectricTestRunner.class)
@Config(sdk = 33, application = Application.class, shadows = MenuPagesTest.Bridge.class, qualifiers = "w960dp-h540dp-land-mdpi")
public class MenuPagesTest {
  /** The native part (on its own here: the CI compiles this test alone). */
  @Implements(CoreBridge.class)
  public static class Bridge {
    @Implementation public static int[] graphicsInfo() { return new int[] {4, 16}; }
    @Implementation public static String[] cardList() { return new String[0]; }
    @Implementation public static String setTexturePack(String path, boolean half, int budgetMb) { return ""; }
    @Implementation public static long[] texturePackUse() { return new long[] {87, 133, 12_000_000}; }
    /** The other player's packs on their way. */
    @Implementation public static String netCodes(String text) { return text.startsWith("mods:") ? "+2\t5242880\t10485760" : "+"; }
  }

  private static Object field(Object owner, String name) throws Exception {
    java.lang.reflect.Field f = owner.getClass().getDeclaredField(name);
    f.setAccessible(true);
    return f.get(owner);
  }

  private static CoreMenu.Host host() {
    return (CoreMenu.Host) Proxy.newProxyInstance(CoreMenu.Host.class.getClassLoader(), new Class<?>[] {CoreMenu.Host.class},
        (proxy, method, args) -> {
          Class<?> r = method.getReturnType();
          if (r == boolean.class) return false;
          if (r == int.class) return 0;
          if (r == long.class) return 0L;
          if (r == float.class) return 1f;
          if (r == double.class) return 60.0;
          if (r == String.class) return "";
          if (r == String[].class) return new String[] {};
          return null;
        });
  }

  private static void open(boolean internet, int from, int to) throws Exception {
    try (var controller = Robolectric.buildActivity(Activity.class).setup()) {
      Activity activity = controller.get();
      activity.getSharedPreferences(CoreActivity.GAME_PREFS, 0).edit().putBoolean(TwoPlayers.INTERNET, internet).commit();
      CoreMenu menu = new CoreMenu(activity, host(), false, 1920, 1080);
      menu.show();
      Method show = CoreMenu.class.getDeclaredMethod("showPage", int.class, boolean.class);
      show.setAccessible(true);
      for (int page = from; page <= to; page++) {
        try {
          show.invoke(menu, page, true);
          Shadows.shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(2500));
        } catch (InvocationTargetException e) {
          throw new AssertionError("page " + page, e.getCause());
        } catch (RuntimeException e) {
          throw new AssertionError("page " + page + ", a moment later", e);
        }
        assertTrue("page " + page + " has something on it", ((LinearLayout) field(menu, "body")).getChildCount() > 2);
      }
      menu.dismiss();
    }
  }

  @Test public void multiplayerOverTheSameWifi() throws Exception { open(false, 9, 9); }

  @Test public void multiplayerOverTheInternet() throws Exception { open(true, 9, 9); }

  @Test public void everyPage() throws Exception { open(false, 0, 9); }

  /** The mod shop's list, with something new, an update and what is here (ModShop; the build has -Pre4.shop). */
  @Test public void theModShop() throws Exception {
    assertTrue(ModShop.here());
    assertFalse("nobody gets into the app's folder", BuildConfig.DEBUG && (org.robolectric.RuntimeEnvironment.getApplication()
        .getApplicationInfo().flags & android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE) != 0);
    java.io.File dir = java.nio.file.Files.createTempDirectory("shop").toFile(), pack = new java.io.File(dir, "Ashley");
    assertTrue(pack.mkdirs());
    java.nio.file.Files.write(new java.io.File(pack, "ashley.cubemod").toPath(), "version=4\n".getBytes());
    ModSwitch.shop = dir;
    try (var controller = Robolectric.buildActivity(Activity.class).setup()) {
      ModShop shop = new ModShop(controller.get(), () -> { }, () -> { });
      java.util.List<ShopClient.Mod> mods = new java.util.ArrayList<>();
      for (String m : new String[] {"ashley", "bosque"}) mods.add(new ShopClient.Mod(new org.json.JSONObject().put("id", m).put("name", m)
          .put("version", 5).put("size", 12_000_000)));
      Method list = ModShop.class.getDeclaredMethod("list", java.util.List.class);
      list.setAccessible(true);
      list.invoke(shop, mods);
      Shadows.shadowOf(Looper.getMainLooper()).idle();
      android.app.AlertDialog d = (android.app.AlertDialog) org.robolectric.shadows.ShadowDialog.getLatestDialog();
      assertEquals(2, d.getListView().getCount());
      assertTrue(String.valueOf(d.getListView().getItemAtPosition(0)).contains("v4"));
      Method ask = ModShop.class.getDeclaredMethod("askName");
      ask.setAccessible(true);
      ask.invoke(shop);
      assertTrue(org.robolectric.shadows.ShadowDialog.getLatestDialog().isShowing());
      java.util.List<ModShop.Up> up = new java.util.ArrayList<>();
      ShopPacks.Found plain = new ShopPacks.Found(null, "", "Mi Mod", ModPack.of("mi-mod", "Mi Mod", 0), true);
      up.add(new ModShop.Up(plain, 0));
      up.add(new ModShop.Up(plain, 3));
      shop.choose(up, 0, dir);
      Shadows.shadowOf(Looper.getMainLooper()).idle();
      d = (android.app.AlertDialog) org.robolectric.shadows.ShadowDialog.getLatestDialog();
      assertEquals("Mi Mod v1", String.valueOf(d.getListView().getItemAtPosition(0)));
      assertTrue(String.valueOf(d.getListView().getItemAtPosition(1)).contains("v4"));
      assertTrue(d.getListView().isItemChecked(1));
      shop.close();
    } finally {
      ModSwitch.shop = null;
    }
  }

  @Test public void theOtherPlayersMods() {
    TwoPlayers.Mods m = TwoPlayers.parseMods("1\t0\t700001\nMochila v1\t700001");
    assertEquals(TwoPlayers.MODS_ASK, m.phase);
    assertEquals("Mochila v1", m.names.get(0));
    assertEquals(700001L, (long) m.sizes.get(0));
    assertEquals(0, TwoPlayers.parseMods("").phase);
    assertEquals(0, TwoPlayers.parseMods("x\ty\tz\n\t\nq").phase);
  }
}
