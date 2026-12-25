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

/**
 * Every page of the menu opens, with what it does a moment later on the main thread (DevJunior's report 24.12.2026: the
 * app closed on opening "Multiplayer", the tenth page, because the list of the pages' places had nine).
 */
@RunWith(org.robolectric.RobolectricTestRunner.class)
@Config(sdk = 33, application = Application.class, shadows = CoreMenuLayoutTest.Bridge.class, qualifiers = "w960dp-h540dp-land-mdpi")
public class MenuPagesTest {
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
        assertTrue("page " + page + " has something on it", ((LinearLayout) CoreMenuLayoutTest.field(menu, "body")).getChildCount() > 2);
      }
      menu.dismiss();
    }
  }

  @Test public void multiplayerOverTheSameWifi() throws Exception { open(false, 9, 9); }

  @Test public void multiplayerOverTheInternet() throws Exception { open(true, 9, 9); }

  @Test public void everyPage() throws Exception { open(false, 0, 9); }

  @Test public void theOtherPlayersMods() {
    TwoPlayers.Mods m = TwoPlayers.parseMods("1\t0\t700001\nMochila v1\t700001");
    assertEquals(TwoPlayers.MODS_ASK, m.phase);
    assertEquals("Mochila v1", m.names.get(0));
    assertEquals(700001L, (long) m.sizes.get(0));
    assertEquals(0, TwoPlayers.parseMods("").phase);
    assertEquals(0, TwoPlayers.parseMods("x\ty\tz\n\t\nq").phase);
  }
}
