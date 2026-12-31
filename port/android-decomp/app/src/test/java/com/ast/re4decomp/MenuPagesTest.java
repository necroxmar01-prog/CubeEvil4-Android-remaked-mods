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
    @Implementation public static void load() { }
    @Implementation public static int cheatAction(int what) { return 1; }
    @Implementation public static String netCodes(String text) { return text.startsWith("mods:") ? "+2\t5242880\t10485760" : text.equals("net:here") ? "+192.168.1.23" : "+"; }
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
      ModShop shop = new ModShop(controller.get(), new ModShop.Host() {
        @Override public void changed() { }
        @Override public void pickZips() { }
        @Override public void pickPicture() { }
        @Override public Runnable game() { return () -> { }; }
      });
      shop.list(someCards());
      Shadows.shadowOf(Looper.getMainLooper()).idle();
      android.app.Dialog d0 = org.robolectric.shadows.ShadowDialog.getLatestDialog();
      assertTrue(d0 instanceof ShopScreen);
      android.widget.GridView grid = grid(d0.getWindow().getDecorView());
      assertEquals(4, grid.getAdapter().getCount());
      android.view.View first = grid.getAdapter().getView(0, null, grid);  // (v4 here, v5 there: the update comes first)
      assertTrue(texts(first).contains("Ashley Remake") && texts(first).contains("v4 → v5"));
      grid.performItemClick(first, 0, 0);
      Shadows.shadowOf(Looper.getMainLooper()).idle();
      // its page inside the window, no box over it; B goes back to the list
      assertSame(d0, org.robolectric.shadows.ShadowDialog.getLatestDialog());
      assertTrue(words(d0), words(d0).contains("v4 → v5") && words(d0).contains("Ashley Remake") && !words(d0).contains("SG-09"));
      d0.dispatchKeyEvent(new android.view.KeyEvent(android.view.KeyEvent.ACTION_DOWN, android.view.KeyEvent.KEYCODE_BUTTON_B));
      assertTrue(d0.isShowing() && grid.getVisibility() == android.view.View.VISIBLE);
      android.app.AlertDialog d;
      Method ask = ModShop.class.getDeclaredMethod("askName");
      ask.setAccessible(true);
      ask.invoke(shop);
      assertTrue(org.robolectric.shadows.ShadowDialog.getLatestDialog().isShowing());
      // nothing tells of the owner; the title held for three seconds asks for his key, a tap does not
      android.app.Dialog asks = org.robolectric.shadows.ShadowDialog.getLatestDialog();
      String owner = controller.get().getString(R.string.ingame_shop_owner), help = controller.get().getString(R.string.ingame_shop_key_help);
      assertFalse(words(asks), words(asks).contains(owner + "\n"));
      android.view.View title = titled(asks.getWindow().getDecorView(), controller.get().getString(R.string.ingame_shop));
      assertNotNull(title);
      long now = android.os.SystemClock.uptimeMillis();
      title.dispatchTouchEvent(android.view.MotionEvent.obtain(now, now, android.view.MotionEvent.ACTION_DOWN, 5, 5, 0));
      Shadows.shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(1000));
      title.dispatchTouchEvent(android.view.MotionEvent.obtain(now, now + 1000, android.view.MotionEvent.ACTION_UP, 5, 5, 0));
      Shadows.shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(4000));
      assertSame(asks, org.robolectric.shadows.ShadowDialog.getLatestDialog());
      title.dispatchTouchEvent(android.view.MotionEvent.obtain(now, now, android.view.MotionEvent.ACTION_DOWN, 5, 5, 0));
      Shadows.shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(ModShop.HOLD_MS + 100));
      assertTrue(texts(org.robolectric.shadows.ShadowDialog.getLatestDialog().getWindow().getDecorView()).contains(help));
      java.util.List<ModShop.Up> up = new java.util.ArrayList<>();
      ShopPacks.Found plain = new ShopPacks.Found(null, "", "Mi Mod", ModPack.of("mi-mod", "Mi Mod", 0), true);
      up.add(new ModShop.Up(plain, 0));
      up.add(new ModShop.Up(plain, 3));
      shop.choose(up, new java.util.ArrayList<>(), 0, dir);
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

  private static java.util.List<ShopCards.Card> someCards() {
    java.util.List<ShopCards.Card> l = new java.util.ArrayList<>();
    l.add(new ShopCards.Card("leon-rpd", "Leon R.P.D. clásico", 7, 6_100_000, "", 9, "DevParalax", "Uniforme de Raccoon City con el rostro y el pelo de RE2.", "character", "", 12));
    l.add(new ShopCards.Card("sg09", "SG-09", 2, 900_000, "", 8, "DevParalax", "La pistola del Remake en lugar de la inicial.", "weapon", "", 5));
    l.add(new ShopCards.Card("ashley", "Ashley Remake", 5, 7_300_000, "", 7, "DevParalax", "Rostro, pelo y ropa del Remake.", "character", "", 8));
    l.add(new ShopCards.Card("pueblo", "Pueblo Remake", 10, 21_000_000, "", 6, "", "", "weapon", "", 0));
    return l;
  }
  private static android.widget.GridView grid(android.view.View v) {
    if (v instanceof android.widget.GridView) return (android.widget.GridView) v;
    if (v instanceof android.view.ViewGroup) for (int i = 0; i < ((android.view.ViewGroup) v).getChildCount(); i++) {
      android.widget.GridView g = grid(((android.view.ViewGroup) v).getChildAt(i));
      if (g != null) return g;
    }
    return null;
  }
  private static android.view.View titled(android.view.View v, String text) {
    if (v instanceof android.widget.TextView && text.contentEquals(((android.widget.TextView) v).getText())) return v;
    if (v instanceof android.view.ViewGroup) for (int i = 0; i < ((android.view.ViewGroup) v).getChildCount(); i++) {
      android.view.View f = titled(((android.view.ViewGroup) v).getChildAt(i), text);
      if (f != null) return f;
    }
    return null;
  }
  private static String texts(android.view.View v) {
    if (v instanceof android.widget.TextView) return ((android.widget.TextView) v).getText() + "\n";
    StringBuilder b = new StringBuilder();
    if (v instanceof android.view.ViewGroup) for (int i = 0; i < ((android.view.ViewGroup) v).getChildCount(); i++) b.append(texts(((android.view.ViewGroup) v).getChildAt(i)));
    return b.toString();
  }

  /** The library's window drawn as on a phone, for the eye (app/build/shots; the workflow shows it in its log). */
  @Test @org.robolectric.annotation.GraphicsMode(org.robolectric.annotation.GraphicsMode.Mode.NATIVE)
  @org.robolectric.annotation.Config(sdk = 33, qualifiers = "es-w870dp-h392dp-land-xhdpi")
  public void theLibraryDrawn() throws Exception {
    try (var controller = Robolectric.buildActivity(Activity.class).setup()) {
      final boolean[] stopped = {false};
      ShopScreen screen = new ShopScreen(controller.get(), "1.3.0", new ShopScreen.Host() {
        @Override public void stop() { stopped[0] = true; }
        @Override public void remove(ShopCards.Card card) { }
        @Override public void edit(ShopCards.Card card) { }
        @Override public void addPicture(ShopCards.Card card) { }
        @Override public void dropPicture(ShopCards.Card card, int place) { }
        @Override public void restart() { }
        @Override public void get(ShopCards.Card card) { }
        @Override public void getAll(java.util.List<ShopCards.Card> cards) { }
        @Override public void refresh() { }
        @Override public void manage() { }
        @Override public void owner() { }
        @Override public byte[] picture(ShopCards.Card card, int place) { return null; }
        @Override public Runnable game() { return () -> { }; }
        @Override public void closed() { }
      });
      java.util.Map<String, Integer> have = new java.util.HashMap<>();
      have.put("ashley", 4); have.put("sg09", 2);
      screen.show(someCards(), have, true, 18_400_000_000L);
      Shadows.shadowOf(Looper.getMainLooper()).idle();
      android.view.View root = ((android.view.ViewGroup) screen.findViewById(android.R.id.content)).getChildAt(0);
      int w = Math.round(870 * 2 * .97f), h = Math.round(392 * 2 * .96f);
      root.measure(android.view.View.MeasureSpec.makeMeasureSpec(w, android.view.View.MeasureSpec.EXACTLY),
          android.view.View.MeasureSpec.makeMeasureSpec(h, android.view.View.MeasureSpec.EXACTLY));
      root.layout(0, 0, w, h);
      Shadows.shadowOf(Looper.getMainLooper()).idle();
      android.widget.GridView grid = grid(root);
      assertTrue("cards to be seen", grid.getChildCount() >= 2);
      assertTrue("two rows nearly fit", grid.getHeight() >= 2 * 80 * 2);
      android.graphics.Bitmap b = android.graphics.Bitmap.createBitmap(w, h, android.graphics.Bitmap.Config.ARGB_8888);
      root.draw(new android.graphics.Canvas(b));
      java.io.File out = new java.io.File("build/shots/library.jpg");
      out.getParentFile().mkdirs();
      try (java.io.FileOutputStream f = new java.io.FileOutputStream(out)) { b.compress(android.graphics.Bitmap.CompressFormat.JPEG, 80, f); }
      screen.open(new ShopCards.Card("iglesia", "Escena Iglesia Ashley", 1, 3_250_000, "", 1_766_700_000L, "DevParalax",
          "Animaciones nuevas para la escena de Ashley y Leon en la iglesia.", "play", "", 3, "Texto de ejemplo.\n- Un punto\n- Otro punto",
          "1:iglesia/1-a.jpg 2:iglesia/2-b.jpg"));
      Shadows.shadowOf(Looper.getMainLooper()).idle();
      draw(screen, "page");
      ShopCards.Card open = ((ShopPage) field(screen, "page")).card();
      screen.loading("iglesia", 450, "Escena Iglesia Ashley  ·  1.4 MB / 3.1 MB");
      assertTrue(words(screen), words(screen).contains("45 %") && words(screen).contains("1.4 MB / 3.1 MB"));
      draw(screen, "loading");
      screen.press(open);
      assertTrue("the same button stops it", stopped[0]);
      screen.tell("Listo", true);
      assertTrue(words(screen).contains("Listo") && words(screen).contains("Reiniciar") && !words(screen).contains("45 %"));
      screen.dismiss();
    }
  }

  /** In the title's menu only the touch buttons it takes, where the player has them; the game gets all of them back. */
  @Test public void theTitlesTouchButtons() {
    TouchControls t = new TouchControls(org.robolectric.RuntimeEnvironment.getApplication(), new CoreInput(), TouchShowRule.FORCE, new TouchControls.Host() {
      @Override public void select(boolean down, boolean finger) { }
      @Override public void editing(boolean on) { }
      @Override public void send() { }
      @Override public void r3(boolean down) { }
      @Override public void dodge(boolean down) { }
      @Override public void melee() { }
      @Override public void crouch() { }
      @Override public void zoom(int direction, boolean down) { }
    });
    t.update();
    com.ast.retrotouch.RetroTouchView view = (com.ast.retrotouch.RetroTouchView) t.view();
    assertEquals("the few with letters", 8, actions(view).size());
    t.setSimple(false);
    java.util.List<String> all = actions(view);
    assertTrue(all.toString(), all.contains(CoreTouch.RELOAD) && all.contains(CoreTouch.A) && all.contains(CoreTouch.L));
    t.setTitle(true);
    java.util.List<String> few = actions(view);
    assertTrue(few.toString(), few.contains(CoreTouch.A) && few.contains(CoreTouch.B) && few.contains(CoreTouch.START) && few.contains(CoreTouch.MENU));
    assertFalse(few.toString(), few.contains(CoreTouch.RELOAD) || few.contains(CoreTouch.L) || few.contains(CoreTouch.MELEE) || few.contains(CoreTouch.X));
    boolean pad = false;
    for (com.ast.retrotouch.RetroTouchControl c : view.getCurrentLayout().getControls()) pad |= c.getType() == com.ast.retrotouch.RetroTouchControl.Type.D_PAD;
    assertTrue("the cross stays", pad);
    t.setTitle(true, true);
    java.util.List<String> card = actions(view);
    assertTrue("the saved games take X and Y: " + card, card.contains(CoreTouch.X) && card.contains(CoreTouch.Y) && card.contains(CoreTouch.A) && !card.contains(CoreTouch.RELOAD));
    t.setTitle(true, false);
    assertEquals(few, actions(view));
    t.setTitle(false);
    assertEquals(all, actions(view));
    assertEquals("in", CoreActivity.titleLanguage("id"));
    assertEquals("es", CoreActivity.titleLanguage("es"));
  }
  private static java.util.List<String> actions(com.ast.retrotouch.RetroTouchView view) {
    java.util.List<String> out = new java.util.ArrayList<>();
    for (com.ast.retrotouch.RetroTouchControl c : view.getCurrentLayout().getControls()) {
      if (c.getType() == com.ast.retrotouch.RetroTouchControl.Type.BUTTON) out.add(c.getActionId());
    }
    return out;
  }

  /** The installed mods' window (DevJunior's picture of 26.12.2026): its rows, tabs, search and switches, and drawn. */
  @Test @org.robolectric.annotation.GraphicsMode(org.robolectric.annotation.GraphicsMode.Mode.NATIVE)
  @Config(sdk = 33, application = Application.class, shadows = MenuPagesTest.Bridge.class, qualifiers = "es-w870dp-h392dp-land-xhdpi")
  public void theModsDrawn() throws Exception {
    java.io.File dir = java.nio.file.Files.createTempDirectory("mods").toFile();
    final java.util.List<ModList.Row> rows = new java.util.ArrayList<>();
    String[][] all = {{"Leon RE2 Remake", "character", "1", "1"}, {"Escena Iglesia Ashley", "play", "1", "1"}, {"Ashley Heather", "character", "0", "2"},
        {"SG-09", "weapon", "1", "2"}, {"MusicMod", "sound", "1", "0"}, {"Remake Pueblo", "weapon", "1", "10"}, {"Mochila Combate", "character", "0", "1"}};
    for (int i = 0; i < all.length; i++) {
      ModList.Row r = new ModList.Row();
      r.folder = r.name = all[i][0]; r.kind = all[i][1]; r.on = "1".equals(all[i][2]); r.version = Integer.parseInt(all[i][3]);
      r.author = "DevParalax"; r.bytes = 3_200_000L * (i + 1); r.files = i + 1;
      if (i == 3) { r.models = 2; r.used = 1; r.weapons = true; }
      if (i == 4) r.songs = 4;
      if (i != 4 && i != 6) {
        android.graphics.Bitmap b = android.graphics.Bitmap.createBitmap(384, 384, android.graphics.Bitmap.Config.ARGB_8888);
        b.eraseColor(0xff304050 + i * 0x00201008);
        r.picture = new java.io.File(dir, i + ".jpg");
        try (java.io.FileOutputStream f = new java.io.FileOutputStream(r.picture)) { b.compress(android.graphics.Bitmap.CompressFormat.JPEG, 80, f); }
      }
      rows.add(r);
    }
    try (var controller = Robolectric.buildActivity(Activity.class).setup()) {
      final StringBuilder did = new StringBuilder();
      ModsScreen screen = new ModsScreen(controller.get(), "1.3.0", new ModsScreen.Host() {
        @Override public java.util.List<ModList.Row> rows() { return rows; }
        @Override public byte[] libraryPicture(ModList.Row row) { return null; }
        @Override public long free() { return 56_900_000_000L; }
        @Override public String[] turn(String folder, boolean on) { did.append(folder).append(on ? "+" : "-"); return new String[] {"Otra"}; }
        @Override public void choose(ModList.Row row) { did.append("?").append(row.folder); }
        @Override public boolean remove(String folder) { return true; }
        @Override public void removeAll() { }
        @Override public void add(int how) { }
        @Override public void songs() { }
        @Override public Runnable library() { return () -> { }; }
        @Override public void restart() { did.append("!"); }
        @Override public void game() { }
        @Override public void closed() { did.append("."); }
      });
      Immersive.show(screen);
      screen.refresh();
      LinearLayout list = (LinearLayout) field(screen, "list");
      for (int i = 0; i < 100 && list.getChildCount() < rows.size(); i++) { Thread.sleep(30); Shadows.shadowOf(Looper.getMainLooper()).idle(); }
      for (int i = 0; i < 20; i++) { Thread.sleep(20); Shadows.shadowOf(Looper.getMainLooper()).idle(); }
      assertEquals(7, list.getChildCount());
      assertTrue(words(screen), words(screen).contains("Todos (7)") && words(screen).contains("Activados (5)") && words(screen).contains("Desactivados (2)"));
      draw(screen, "mods");
      assertTrue("three rows to be seen", ((android.view.View) list.getParent()).getHeight() >= 3 * 62 * 2);
      list.getChildAt(0).performClick();  // by name: Ashley Heather, off until now
      assertTrue(did.toString(), did.toString().startsWith("Ashley Heather+"));
      for (int i = 0; i < 10; i++) { Thread.sleep(20); Shadows.shadowOf(Looper.getMainLooper()).idle(); }
      assertTrue(words(screen), words(screen).contains("Otra") && words(screen).contains("Reiniciar"));
      screen.dispatchKeyEvent(new android.view.KeyEvent(android.view.KeyEvent.ACTION_DOWN, android.view.KeyEvent.KEYCODE_BUTTON_L1));  // to the last tab
      assertEquals("only what is off", 1, list.getChildCount());
      ((android.widget.EditText) field(screen, "search")).setText("nada");
      assertEquals(0, list.getChildCount());
      screen.dispatchKeyEvent(new android.view.KeyEvent(android.view.KeyEvent.ACTION_DOWN, android.view.KeyEvent.KEYCODE_BUTTON_B));
      assertFalse(screen.isShowing());
    }
  }

  /** Two players' window: every state of it, and drawn as on a phone (DevJunior, 26.12.2026). */
  @Test @org.robolectric.annotation.GraphicsMode(org.robolectric.annotation.GraphicsMode.Mode.NATIVE)
  @Config(sdk = 33, application = Application.class, shadows = MenuPagesTest.Bridge.class, qualifiers = "es-w870dp-h392dp-land-xhdpi")
  public void twoPlayersDrawn() throws Exception {
    try (var controller = Robolectric.buildActivity(Activity.class).setup()) {
      final boolean[] far = {false}, server = {true}, left = {false};
      final int[] told = {-1}, state = {0};
      final java.util.List<Integer> lobby = new java.util.ArrayList<>();
      final int[] begins = {0};
      final CoopRoom room = new CoopRoom(new CoopRoom.Server() {
        @Override public String open(String link, String wanted) { return "K7M4PX"; }
        @Override public String enter(String code, String link) throws java.io.IOException {
          if (!code.equals("K7M4PX")) throw new CoopRoom.No("no-room");
          return "CE4-HOST";
        }
        @Override public String keep(String code, String link) { return ""; }
        @Override public void leave(String code) { }
      }, new CoopRoom.Net() {
        @Override public String link() { return "CE4-ME"; }
        @Override public boolean call(String link) { return true; }
        @Override public boolean together() { return false; }
      }, Runnable::run, Runnable::run);
      CoopScreen screen = new CoopScreen(controller.get(), "1.3.0", new CoopScreen.Host() {
        @Override public boolean internet() { return far[0]; }
        @Override public void choose(int role, boolean internet) {
          far[0] = internet;
          TwoPlayers.choose(role, internet);
          if (role == TwoPlayers.HOST && internet) room.host(); else room.stop();
        }
        @Override public CoopRoom room() { return server[0] ? room : null; }
        @Override public int state() { return state[0]; }
        @Override public void room(int command) { lobby.add(command); }
        @Override public int begin() { return begins[0]; }
        @Override public void begin(int what) { begins[0] = what; }
        @Override public boolean hasPlace() { return true; }
        @Override public boolean hasBack() { return true; }
        @Override public void goBack() { choose(TwoPlayers.JOIN, false); }
        @Override public TwoPlayers.Mods mods() { return null; }
        @Override public int shared() { return 2; }
        @Override public void chooseShared(Runnable then) { then.run(); }
        @Override public void share(String text) { }
        @Override public int character() { return 0; }
        @Override public void character(int index) { told[0] = index; }
        @Override public void game() { left[0] = true; }
        @Override public void more() { }
        @Override public void closed() { }
      });
      Immersive.show(screen);
      Shadows.shadowOf(Looper.getMainLooper()).idle();
      String all = words(screen);
      android.view.View[] cards = (android.view.View[]) field(screen, "cards");
      cards[2].performClick();  // host over the Wi-Fi: no code
      assertEquals(TwoPlayers.HOST, TwoPlayers.chosen());
      assertEquals(android.view.View.GONE, ((android.view.View) field(screen, "codeBox")).getVisibility());
      state[0] = 1 | 16;
      screen.refresh();
      Shadows.shadowOf(Looper.getMainLooper()).idleFor(java.time.Duration.ofSeconds(17));
      screen.refresh();
      assertTrue(words(screen), words(screen).contains("192.168.1.23") && words(screen).contains(screen.getContext().getString(R.string.ingame_two_not_found)));
      draw(screen, "cooplan");
      state[0] = 8 | 16;
      screen.refresh();
      assertTrue(words(screen), words(screen).contains(screen.getContext().getString(R.string.ingame_two_same_role)));
      state[0] = 0;
      cards[1].performClick();  // over the internet: the room's letters
      state[0] = 6 | 16;
      room.tick(1000);
      screen.refresh();
      assertTrue(words(screen), words(screen).contains("K7M-4PX"));
      draw(screen, "coop");
      android.view.View bar = (android.view.View) field(screen, "lobby");
      assertTrue("the ready button is on the screen", bar.getVisibility() == android.view.View.VISIBLE && bar.getHeight() > 0
          && bar.getBottom() <= ((android.view.View) bar.getParent()).getHeight());
      // the room before the game: ready, not any more, both off, or into the other one's game
      android.widget.Button go = (android.widget.Button) field(screen, "go");
      state[0] = 2 | 16;
      screen.refresh();
      go.performClick();
      ((android.view.View) field(screen, "begin")).performClick();
      go.performClick();
      state[0] = 2 | 16 | TwoPlayers.READY;
      screen.refresh();
      go.performClick();
      state[0] |= TwoPlayers.HIS_READY;
      screen.refresh();
      draw(screen, "coopready");
      go.performClick();
      state[0] = 2 | 16 | TwoPlayers.THERE;
      screen.refresh();
      go.performClick();
      assertEquals(java.util.Arrays.asList(TwoPlayers.READY_LAST, TwoPlayers.READY_NEW, TwoPlayers.READY_OFF, TwoPlayers.START,
          TwoPlayers.READY_NEW, TwoPlayers.START), lobby);
      assertTrue("nobody has left yet", screen.isShowing());
      state[0] = 2 | 16 | 32 | 64 | 128 | 38 << 8;
      screen.refresh();
      assertTrue(words(screen), words(screen).contains("38 ms"));
      state[0] = 6;
      cards[3].performClick();  // join: it asks for the code
      assertEquals(TwoPlayers.JOIN, TwoPlayers.chosen());
      screen.enter("zzz-zzz");
      room.tick(9000);
      screen.refresh();
      assertEquals("no-room", room.problem());
      screen.enter("k7m 4px");
      room.tick(20000);
      screen.refresh();
      assertTrue(room.in());
      server[0] = false;
      screen.refresh();
      screen.dispatchKeyEvent(new android.view.KeyEvent(android.view.KeyEvent.ACTION_DOWN, android.view.KeyEvent.KEYCODE_BUTTON_R1));
      screen.dispatchKeyEvent(new android.view.KeyEvent(android.view.KeyEvent.ACTION_DOWN, android.view.KeyEvent.KEYCODE_BUTTON_START));
      Shadows.shadowOf(Looper.getMainLooper()).idle();
      assertEquals("Ada, told once the window closed", 1, told[0]);
      assertTrue(left[0] && !screen.isShowing());
      assertFalse(all.isEmpty());
      TwoPlayers.choose(TwoPlayers.OFF, false);
    }
  }

  private static String words(android.app.Dialog d) { return words((android.view.View) d.findViewById(android.R.id.content)); }
  /** What is to be seen. */
  private static String words(android.view.View root) {
    StringBuilder b = new StringBuilder();
    java.util.ArrayDeque<android.view.View> all = new java.util.ArrayDeque<>();
    all.add(root);
    while (!all.isEmpty()) {
      android.view.View v = all.poll();
      if (v.getVisibility() != android.view.View.VISIBLE) continue;
      if (v instanceof android.widget.TextView) b.append(((android.widget.TextView) v).getText()).append('\n');
      if (v instanceof android.view.ViewGroup) for (int i = 0; i < ((android.view.ViewGroup) v).getChildCount(); i++) all.add(((android.view.ViewGroup) v).getChildAt(i));
    }
    return b.toString();
  }

  private static void draw(android.app.Dialog d, String name) throws Exception {
    android.view.View root = ((android.view.ViewGroup) d.findViewById(android.R.id.content)).getChildAt(0);
    int w = Math.round(870 * 2 * .97f), h = Math.round(392 * 2 * .96f);
    root.measure(android.view.View.MeasureSpec.makeMeasureSpec(w, android.view.View.MeasureSpec.EXACTLY),
        android.view.View.MeasureSpec.makeMeasureSpec(h, android.view.View.MeasureSpec.EXACTLY));
    root.layout(0, 0, w, h);
    android.graphics.Bitmap b = android.graphics.Bitmap.createBitmap(w, h, android.graphics.Bitmap.Config.ARGB_8888);
    root.draw(new android.graphics.Canvas(b));
    java.io.File out = new java.io.File("build/shots/" + name + ".jpg");
    out.getParentFile().mkdirs();
    try (java.io.FileOutputStream f = new java.io.FileOutputStream(out)) { b.compress(android.graphics.Bitmap.CompressFormat.JPEG, 80, f); }
  }

  @Test public void theWayToPlay() throws Exception {
    android.content.Context c = org.robolectric.RuntimeEnvironment.getApplication();
    android.content.SharedPreferences in = c.getSharedPreferences(CoreActivity.INPUT_PREFS, 0), g = c.getSharedPreferences(CoreActivity.GAME_PREFS, 0);
    in.edit().clear().commit(); g.edit().clear().commit();
    assertEquals(PlayWay.MIXED, PlayWay.now(in, true));  // (one from before: the pack on, no free movement)
    PlayWay.choose(c, true, false);
    assertEquals(PlayWay.IMPROVED, PlayWay.now(in, false));  // the pack still to come
    assertEquals(PlayWay.IMPROVED, PlayWay.now(in, true));
    assertEquals(1, CoreActivity.challenge(g));
    // a choice of his own, there and back
    in.edit().putInt(CoreActivity.FOV_OFFSET, 7).putBoolean(CoreActivity.AUTO_AIM, false).putFloat(CoreActivity.AIM_SPEED, 2f).commit();
    g.edit().putInt(CoreActivity.CHALLENGE, 3).commit();
    PlayWay.choose(c, false, true);
    assertEquals(PlayWay.ORIGINAL, PlayWay.now(in, true));
    assertEquals(0, CoreActivity.challenge(g));
    assertEquals(0, CoreActivity.fovOffset(in));
    assertFalse(in.contains(CoreActivity.BINDINGS_CONTROLLER));
    PlayWay.choose(c, false, false);  // (again: what is kept stays)
    PlayWay.choose(c, true, false);
    assertEquals(PlayWay.IMPROVED, PlayWay.now(in, true));
    assertEquals(3, CoreActivity.challenge(g));
    assertEquals(7, CoreActivity.fovOffset(in));
    assertFalse(in.getBoolean(CoreActivity.AUTO_AIM, true));
    assertEquals(2f, in.getFloat(CoreActivity.AIM_SPEED, 0), 0);
    assertTrue(ActionMap.decode(ActionMap.KIND_CONTROLLER, in.getString(CoreActivity.BINDINGS_CONTROLLER, null)).isRemake());
    in.edit().putBoolean(CoreActivity.FREE_MOVE, false).commit();
    assertEquals(PlayWay.MIXED, PlayWay.now(in, true));
  }

  @Test public void theAppsNews() {
    String text = "[es]\n- Uno\n- Dos [x]\n[en]\n- One\n";
    assertEquals("- Uno\n- Dos [x]", AppNews.notes(text, "es"));
    assertEquals("- One", AppNews.notes(text, "de"));
    assertEquals("plain", AppNews.notes("plain\n", "es"));
    assertEquals("", AppNews.notes("", "es"));
  }

  @Test public void theOtherPlayersMods() {
    TwoPlayers.Mods m = TwoPlayers.parseMods("1\t0\t700001\nMochila v1\t700001");
    assertEquals(TwoPlayers.MODS_ASK, m.phase);
    assertEquals("Mochila v1", m.names.get(0));
    assertEquals(700001L, (long) m.sizes.get(0));
    assertEquals(0, TwoPlayers.parseMods("").phase);
    assertEquals(0, TwoPlayers.parseMods("x\ty\tz\n\t\nq").phase);
  }

  /** The start screen in the phone's language, and what an import says (DevJunior, 26.12.2026). */
  @Test @org.robolectric.annotation.GraphicsMode(org.robolectric.annotation.GraphicsMode.Mode.NATIVE)
  @Config(sdk = 33, application = Re4Application.class, shadows = MenuPagesTest.Bridge.class, qualifiers = "es-w393dp-h800dp-port-xhdpi")
  public void theStartScreenInSpanish() throws Exception {
    try (var controller = Robolectric.buildActivity(MainActivity.class).setup()) {
      MainActivity screen = controller.get();
      Shadows.shadowOf(Looper.getMainLooper()).idle();
      android.view.View root = screen.findViewById(android.R.id.content);
      String all = words(root);
      for (String s : new String[] {"Iniciar juego", "Importar disco 1", "Importar disco 2", "Disco 1: falta", "Elige los archivos ISO/GCM/RVZ"})
        assertTrue(s + " in\n" + all, all.contains(s));
      for (String s : new String[] {"Start game", "Import Disc", "missing", "Requires"}) assertFalse(s + " in\n" + all, all.contains(s));
      assertTrue(ImportText.failure(screen, 2, "Please import Disc 2 selected").startsWith("Este no es el disco 2"));
      assertTrue(ImportText.failure(screen, 1, "Truncated data field").endsWith("Truncated data field"));
      assertEquals("Disco 1: verificando, 40 %", ImportText.step(screen, 1, "Verify European release", 40));
      assertEquals("Disco 2: copiando los archivos, 7 %", ImportText.step(screen, 2, "Disc 2: Extracting", 7));
      int w = 786, h = 1600;
      root.measure(android.view.View.MeasureSpec.makeMeasureSpec(w, android.view.View.MeasureSpec.EXACTLY),
          android.view.View.MeasureSpec.makeMeasureSpec(h, android.view.View.MeasureSpec.EXACTLY));
      root.layout(0, 0, w, h);
      android.graphics.Bitmap b = android.graphics.Bitmap.createBitmap(w, h, android.graphics.Bitmap.Config.ARGB_8888);
      b.eraseColor(0xff303030);
      root.draw(new android.graphics.Canvas(b));
      java.io.File out = new java.io.File("build/shots/start.jpg");
      out.getParentFile().mkdirs();
      try (java.io.FileOutputStream f = new java.io.FileOutputStream(out)) { b.compress(android.graphics.Bitmap.CompressFormat.JPEG, 80, f); }
    }
  }

  /** The CUBE style of the touch controls (DevJunior's drawing, 27.12.2026): drawn, its layout apart from the others'. */
  @Test @org.robolectric.annotation.GraphicsMode(org.robolectric.annotation.GraphicsMode.Mode.NATIVE)
  @Config(sdk = 33, application = Re4Application.class, shadows = MenuPagesTest.Bridge.class, qualifiers = "es-w914dp-h411dp-land-xhdpi")
  public void theTouchButtonsOfGlass() throws Exception {
    android.content.Context c = org.robolectric.RuntimeEnvironment.getApplication();
    android.content.SharedPreferences p = c.getSharedPreferences(TouchLayoutFile.PREFS, 0);
    TouchControls.Host host = new TouchControls.Host() {
      @Override public void select(boolean down, boolean finger) { }
      @Override public void editing(boolean on) { }
      @Override public void send() { }
      @Override public void r3(boolean down) { }
      @Override public void dodge(boolean down) { }
      @Override public void melee() { }
      @Override public void crouch() { }
      @Override public void zoom(int direction, boolean down) { }
    };
    TouchControls t = new TouchControls(c, new CoreInput(), TouchShowRule.FORCE, host);
    assertEquals(TouchStyle.CUBE, t.look());
    t.setSimple(false);  // (all of them first; the few are the default)
    final int w = 1828, h = 822;
    final Runnable place = () -> {
      for (android.view.View v : new android.view.View[] {t.view(), t.glass()}) {
        v.measure(android.view.View.MeasureSpec.makeMeasureSpec(w, android.view.View.MeasureSpec.EXACTLY),
            android.view.View.MeasureSpec.makeMeasureSpec(h, android.view.View.MeasureSpec.EXACTLY));
        v.layout(0, 0, w, h);
      }
    };
    t.setLevel(GlassFade.ALL);
    place.run();
    android.graphics.Bitmap b = android.graphics.Bitmap.createBitmap(w, 2 * h, android.graphics.Bitmap.Config.ARGB_8888);
    b.eraseColor(0xff3c4238);
    android.graphics.Canvas canvas = new android.graphics.Canvas(b);
    assertEquals("RetroTouch only takes the fingers", 0f, t.view().getAlpha(), 0f);
    assertEquals(1f, t.glass().getAlpha(), 0f);
    t.glass().draw(canvas);
    assertNotEquals("FIRE", 0xff3c4238, b.getPixel((int) (0.795f * w), (int) (0.60f * h)));
    // faint (the default): every control there, none lit
    final android.view.ViewGroup panes = (android.view.ViewGroup) t.glass();
    final int all = panes.getChildCount();
    assertTrue("a view for each control", all > 12);
    t.setLevel(GlassFade.FAINT);
    place.run();
    assertEquals(all, panes.getChildCount());
    for (int k = 0; k < all; k++) assertEquals("faint, not gone", GlassFade.REST, panes.getChildAt(k).getAlpha(), 0.001f);
    canvas.translate(0, h);
    t.glass().draw(canvas);
    java.io.File out = new java.io.File("build/shots/touch.jpg");
    out.getParentFile().mkdirs();
    try (java.io.FileOutputStream f = new java.io.FileOutputStream(out)) { b.compress(android.graphics.Bitmap.CompressFormat.JPEG, 80, f); }
    // what the game shows: its own few buttons, whole in the menus, faint in a film; the player's own come back
    b.eraseColor(0xff3c4238);
    canvas = new android.graphics.Canvas(b);
    t.setScene(CoreTouch.CASE, 0);
    place.run();
    assertEquals(9, panes.getChildCount());
    for (int k = 0; k < 9; k++) assertEquals(1f, panes.getChildAt(k).getAlpha(), 0.001f);
    t.glass().draw(canvas);
    canvas.translate(0, h);
    t.setScene(CoreTouch.BINOCULARS, 0);
    place.run();
    assertEquals(5, panes.getChildCount());
    t.glass().draw(canvas);
    try (java.io.FileOutputStream f = new java.io.FileOutputStream(new java.io.File("build/shots/touchscene.jpg"))) { b.compress(android.graphics.Bitmap.CompressFormat.JPEG, 80, f); }
    t.setScene(CoreTouch.SCENE, 0);
    place.run();
    assertEquals(3, panes.getChildCount());
    assertEquals(GlassFade.REST, panes.getChildAt(0).getAlpha(), 0.001f);
    t.setScene(CoreTouch.SCENE, CoreInput.GC_L | CoreInput.GC_R);
    place.run();
    assertEquals(3, panes.getChildCount());
    assertEquals(1f, panes.getChildAt(0).getAlpha(), 0.001f);
    assertEquals("SALIR", c.getString(TouchControls.sceneName(CoreTouch.BINOCULARS, 0, CoreTouch.B)));
    assertEquals("VOLVER", c.getString(TouchControls.sceneName(CoreTouch.SHOP, 0, CoreTouch.B)));
    t.setScene(CoreTouch.PLAY, 0);
    place.run();
    assertEquals(all, panes.getChildCount());
    // the few with their letters (the default): eight buttons, two sticks' worth and the gear, no names under them
    t.setSimple(true);
    place.run();
    assertEquals(11, panes.getChildCount());
    b.eraseColor(0xff3c4238);
    canvas = new android.graphics.Canvas(b);
    t.setLevel(GlassFade.ALL);
    place.run();
    t.glass().draw(canvas);
    try (java.io.FileOutputStream f = new java.io.FileOutputStream(new java.io.File("build/shots/touchfew.jpg"))) { b.compress(android.graphics.Bitmap.CompressFormat.JPEG, 80, f); }
    t.setSimple(false);
    place.run();
    assertEquals(all, panes.getChildCount());
    // another style and back: each its own layout, the player's kept
    p.edit().putString(TouchLayoutFile.KEY, "{\"mine\":1}").commit();
    assertTrue(TouchControls.swapSet(p, ""));
    assertNull(p.getString(TouchLayoutFile.KEY, null));
    p.edit().putString(TouchLayoutFile.KEY, "{\"old\":1}").commit();
    assertTrue(TouchControls.swapSet(p, "cube"));
    assertEquals("{\"mine\":1}", p.getString(TouchLayoutFile.KEY, null));
    assertFalse(TouchControls.swapSet(p, "cube"));
    assertTrue(TouchControls.swapSet(p, ""));
    assertEquals("{\"old\":1}", p.getString(TouchLayoutFile.KEY, null));
    p.edit().clear().commit();
    t.setLook(TouchStyle.RE);
    assertEquals(0f, t.glass().getAlpha(), 0f);
    assertEquals(1f, t.view().getAlpha(), 0f);
    t.setLook(TouchStyle.CUBE);
    assertEquals(0f, t.view().getAlpha(), 0f);
    // buttons arranged before there was CUBE, no style chosen: RE as before
    p.edit().clear().putString(TouchLayoutFile.KEY, TouchControls.defaultLayout().toJson()).commit();
    assertEquals(TouchStyle.RE, new TouchControls(c, new CoreInput(), TouchShowRule.FORCE, host).look());
    p.edit().clear().commit();
  }

  /** What a new installation starts with, and one from before keeps (DevJunior, 27.12.2026; FirstSetup). */
  @Test public void theFirstSetup() throws Exception {
    android.content.Context c = org.robolectric.RuntimeEnvironment.getApplication();
    android.content.SharedPreferences in = c.getSharedPreferences(CoreActivity.INPUT_PREFS, 0), g = c.getSharedPreferences(CoreActivity.GRAPHICS_PREFS, 0);
    FirstSetup.apply(c);
    assertTrue(in.getBoolean(CoreActivity.FREE_MOVE, false) && in.getBoolean(CoreActivity.AIM_MOVE, false)
        && in.getBoolean(CoreActivity.QUICK_SLOTS, false) && in.getBoolean(CoreActivity.PARRY, false));
    assertTrue(ActionMap.decode(ActionMap.KIND_CONTROLLER, in.getString(CoreActivity.BINDINGS_CONTROLLER, null)).isRemake());
    assertTrue("the picture is the player's", g.getAll().isEmpty());
    in.edit().clear().putBoolean(CoreActivity.FREE_MOVE, false).commit();
    FirstSetup.apply(c);
    assertFalse("only once", in.getBoolean(CoreActivity.FREE_MOVE, true));
    // one in use before: every choice stays
    c.getSharedPreferences("first_setup", 0).edit().clear().commit();
    in.edit().clear().putBoolean(CoreActivity.AUTO_AIM, true).commit();
    FirstSetup.apply(c);
    assertFalse(in.contains(CoreActivity.FREE_MOVE));
    // the animations' pack: due until one is there, also one that is switched off or has another name
    java.io.File mods = new java.io.File(c.getCacheDir(), "first-mods"), pack = new java.io.File(mods, "My pack/melee");
    assertTrue(FirstSetup.due(c, mods));
    assertTrue(pack.mkdirs() && new java.io.File(pack, "fists.dat").createNewFile());
    assertFalse(FirstSetup.due(c, mods));
    assertEquals(FirstSetup.HERE, FirstSetup.state(c));
  }

  /** Asked for access at the first start: the dialog in Spanish, and "play without them" goes on into the game. */
  @Test @Config(sdk = 33, application = Application.class, shadows = MenuPagesTest.Bridge.class, qualifiers = "es-w393dp-h800dp-port-xhdpi")
  public void theEssentialsAsked() throws Exception {
    try (var controller = Robolectric.buildActivity(Activity.class).setup()) {
      Activity a = controller.get();
      ModShop shop = new ModShop(a, new ModShop.Host() {
        @Override public void changed() { }
        @Override public void pickZips() { }
        @Override public void pickPicture() { }
      });
      int[] went = {0};
      Method ask = ModShop.class.getDeclaredMethod("askForEssentials", Runnable.class);
      ask.setAccessible(true);
      ask.invoke(shop, (Runnable) () -> went[0]++);
      Shadows.shadowOf(Looper.getMainLooper()).idle();
      android.app.AlertDialog d = (android.app.AlertDialog) org.robolectric.shadows.ShadowDialog.getLatestDialog();
      assertTrue(d.isShowing());
      assertEquals("Jugar sin ellas", d.getButton(android.app.AlertDialog.BUTTON_NEGATIVE).getText().toString());
      d.getButton(android.app.AlertDialog.BUTTON_NEGATIVE).performClick();
      Shadows.shadowOf(Looper.getMainLooper()).idle();
      assertEquals(1, went[0]);
      assertEquals(FirstSetup.WITHOUT, FirstSetup.state(a));
      assertFalse(FirstSetup.due(a, a.getCacheDir()));
      shop.close();
    }
  }
}
