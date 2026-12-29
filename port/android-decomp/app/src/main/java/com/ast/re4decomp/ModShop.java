package com.ast.re4decomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.net.Uri;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.text.InputType;
import android.util.Log;
import android.view.WindowManager;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InterruptedIOException;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * The start screen's mod shop (DevJunior, 26.12.2026: "una tienda integrada en el juego ... solo para descargarlos por ahí";
 * "a fuerzas sería todo a través de la app"; access by request and approval). A phone asks once with a name, the owner says
 * yes on his; then the list, downloads and updates. The packs go enciphered into the app's internal folder (ShopFile,
 * ShopKeys.folder). The owner's phone also has the people and the publishing of a .zip. The server: port/shop. The list is a
 * window of its own (ShopScreen), on the start screen and over the game; there a change counts from the next start, as
 * every mod's does (the app asks).
 */
final class ModShop {
  private static final String TAG = "RE4Shop";

  private final Activity activity;
  interface Host {
    /** Mods came or went. */
    void changed();
    /** The file picker for publish(), for setPicture(). */
    void pickZips();
    void pickPicture();
    /** The mods installed by hand (game/mods). */
    default File mods() { return null; }
    /** Over the game: closes the menu, back to it; and the restart that lets mods count. null on the start screen. */
    default Runnable game() { return null; }
    default Runnable restart() { return null; }
  }
  private final Host host;
  private final ShopClient client = new ShopClient(BuildConfig.SHOP_URL);
  private final Handler main = new Handler(Looper.getMainLooper());
  private volatile boolean closed;
  private AtomicBoolean stop = new AtomicBoolean();
  private AlertDialog shown;
  private ShopScreen screen;
  private List<ShopCards.Card> cards = new ArrayList<>();
  /** The mod whose picture the picker is out for (the activity may be a new one when it comes back). */
  private static String pictureFor;
  private int turned;
  private boolean stayedOn, held;
  private ProgressBar bar;
  private TextView line;
  private ShopClient.Person me;

  /** At the game's start, with mods of the shop here: does this phone still have access? Without an answer nothing happens. */
  static void check(android.content.Context c) {
    if (!here() || !ShopKeys.here(c)) return;
    final android.content.Context app = c.getApplicationContext();
    new Thread(() -> {
      try {
        ShopClient.Person p = new ShopClient(BuildConfig.SHOP_URL).me();
        if (p != null) ShopKeys.revoked(app, p.status.equals("blocked"));
        if (p != null && !p.status.equals("blocked") && !p.status.equals("pending")) {
          List<ShopCards.Card> cards = new ShopClient(BuildConfig.SHOP_URL).mods();
          boolean fresh = ShopCards.news(cards, ShopPacks.have(cards, ModSwitch.shop == null ? null : ModSwitch.all(ModSwitch.shop)), seen(app));
          CoreBridge.netCodes(fresh ? "title:new" : "title:old");
        }
      } catch (IOException | RuntimeException e) { Log.i(TAG, "shop: access not asked: " + e); }
    }, "mod-shop-access").start();
  }

  /** The newest mod of the library the player has seen in its window (the server's time); -1 never opened. */
  private static long seen(android.content.Context c) { return c.getSharedPreferences(SEEN, 0).getLong(SEEN, -1); }
  private static final String SEEN = "shop-seen";
  private void sawAll() {
    long last = 0;
    for (ShopCards.Card c : cards) last = Math.max(last, c.updated);
    activity.getSharedPreferences(SEEN, 0).edit().putLong(SEEN, last).apply();
    final boolean fresh = ShopCards.news(cards, installed(), last);
    new Thread(() -> CoreBridge.netCodes(fresh ? "title:new" : "title:old"), "mod-shop-news").start();
  }

  /** This build knows a shop. */
  static boolean here() { return BuildConfig.SHOP_URL.startsWith("https://"); }

  ModShop(Activity activity, Host host) { this.activity = activity; this.host = host; }

  private String s(int id, Object... with) { return activity.getString(id, with); }
  private int dp(int v) { return Math.round(v * activity.getResources().getDisplayMetrics().density); }
  private static String size(long n) { return String.format(Locale.getDefault(), "%.1f MB", n / 1048576.0); }

  void close() {
    closed = true;
    stop.set(true);
    if (loading != null) loading.set(true);
    main.removeCallbacksAndMessages(null);
    if (shown != null) shown.dismiss();
    shown = null;
    if (screen != null) screen.dismiss();
    screen = null;
    awake(false);
  }

  /** The screen stays on and as it is turned (a turn would build the screen, and with it this shop, anew). */
  private void awake(boolean on) {
    if (on == held) return;
    held = on;
    if (on) {
      turned = activity.getRequestedOrientation();
      stayedOn = (activity.getWindow().getAttributes().flags & WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON) != 0;
    }
    activity.setRequestedOrientation(on ? android.content.pm.ActivityInfo.SCREEN_ORIENTATION_LOCKED : turned);
    if (on) activity.getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    else if (!stayedOn) activity.getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
  }

  private void show(AlertDialog.Builder b) {
    if (closed) return;
    if (shown != null) shown.dismiss();
    shown = Immersive.show(b.create());
  }

  private AlertDialog.Builder box(int title) { return new AlertDialog.Builder(activity).setTitle(title); }

  private void note(String text, Runnable then) {
    show(box(R.string.ingame_shop).setMessage(text).setCancelable(false)
        .setPositiveButton(android.R.string.ok, (d, w) -> { if (then != null) then.run(); }));
  }

  // ---- work off the main thread ----

  interface Work<T> { T run(AtomicBoolean stop) throws IOException; }
  interface Then<T> { void run(T value); }

  /** `work` behind a dialog with a bar and Cancel, then `then`; a failure is told, then `after` (null: nothing). */
  private <T> void run(String text, Work<T> work, Then<T> then, Runnable after) {
    LinearLayout col = new LinearLayout(activity);
    col.setOrientation(LinearLayout.VERTICAL);
    col.setPadding(dp(24), dp(16), dp(24), dp(8));
    line = new TextView(activity);
    line.setText(text);
    line.setTextSize(15);
    bar = new ProgressBar(activity, null, android.R.attr.progressBarStyleHorizontal);
    bar.setMax(1000);
    bar.setIndeterminate(true);
    col.addView(line);
    col.addView(bar, new LinearLayout.LayoutParams(-1, -2));
    final AtomicBoolean mine = stop = new AtomicBoolean();
    show(box(R.string.ingame_shop).setView(col).setCancelable(false)
        .setNegativeButton(android.R.string.cancel, (d, w) -> { mine.set(true); awake(false); if (after != null) after.run(); }));
    awake(true);
    new Thread(() -> {
      T value = null;
      Exception wrong = null;
      try { value = work.run(mine); } catch (IOException | RuntimeException e) { wrong = e; }
      final T got = value;
      final Exception why = wrong;
      main.post(() -> {
        if (mine.get() || closed) return;
        awake(false);
        if (why == null) { then.run(got); return; }
        Log.w(TAG, "shop: " + why);
        note(reason(why), after);
      });
    }, "mod-shop").start();
  }

  private void progress(AtomicBoolean mine, String text, long at, long of) {
    main.post(() -> {
      if (mine.get() || closed || bar == null) return;
      line.setText(text);
      bar.setIndeterminate(of <= 0);
      if (of > 0) bar.setProgress((int) (at * 1000 / of));
    });
  }

  private String reason(Exception e) {
    if (e instanceof ShopClient.Refused && ((ShopClient.Refused) e).type.equals("blocked")) ShopKeys.revoked(activity, true);
    if (e instanceof ShopClient.Refused) {
      switch (((ShopClient.Refused) e).type) {
        case "pending": return s(R.string.ingame_shop_waiting);
        case "blocked": return s(R.string.ingame_shop_blocked);
        case "wrong-key": return s(R.string.ingame_shop_wrong_key);
        case "too-many": return s(R.string.ingame_shop_later);
        case "clock": return s(R.string.ingame_shop_clock);
        case "own-phone": return s(R.string.ingame_shop_own_phone);
        default: return s(R.string.ingame_failed, e.getMessage());
      }
    }
    if (e instanceof java.net.UnknownHostException || e instanceof java.net.ConnectException || e instanceof java.net.SocketTimeoutException) {
      return s(R.string.ingame_shop_offline);
    }
    return s(R.string.ingame_failed, e.getMessage());
  }

  // ---- access ----

  void start() {
    run(s(R.string.ingame_shop_connecting), x -> { ShopClient.Person p = client.meOrIn(); return new ShopClient.Person[] {p}; }, got -> {
      me = got[0];
      if (me != null) ShopKeys.revoked(activity, me.status.equals("blocked"));
      if (me == null) askName();
      else if (me.status.equals("approved")) list();
      else if (me.status.equals("blocked")) note(s(R.string.ingame_shop_blocked), null);
      else waiting();
    }, null);
  }

  private EditText field(int hint, int type, int max) {
    EditText e = new EditText(activity);
    e.setHint(hint);
    e.setInputType(type);
    e.setSingleLine(true);
    e.setFilters(new android.text.InputFilter[] {new android.text.InputFilter.LengthFilter(max)});
    return e;
  }

  private FrameLayout framed(EditText e) {
    FrameLayout f = new FrameLayout(activity);
    f.setPadding(dp(20), dp(4), dp(20), 0);
    f.addView(e);
    return f;
  }

  private void askName() {
    EditText name = field(R.string.ingame_shop_name, InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PERSON_NAME
        | InputType.TYPE_TEXT_FLAG_CAP_WORDS, 40);
    show(held(() -> askOwnerKey(name.getText().toString().trim())).setMessage(R.string.ingame_shop_ask).setView(framed(name))
        .setPositiveButton(R.string.ingame_shop_request, (d, w) -> request(name.getText().toString().trim(), this::waiting))
        .setNegativeButton(android.R.string.cancel, null));
  }

  private static String phone() {
    String maker = Build.MANUFACTURER == null ? "" : Build.MANUFACTURER, model = Build.MODEL == null ? "" : Build.MODEL;
    return model.toLowerCase(Locale.ROOT).startsWith(maker.toLowerCase(Locale.ROOT)) ? model : maker + " " + model;
  }

  private void request(String name, Runnable then) {
    if (name.isEmpty()) { askName(); return; }
    run(s(R.string.ingame_shop_connecting), x -> client.ask(name, phone()), p -> {
      me = p;
      if (p.status.equals("approved")) list(); else then.run();
    }, null);
  }

  private void waiting() {
    show(held(() -> askOwnerKey("")).setMessage(R.string.ingame_shop_waiting)
        .setPositiveButton(R.string.ingame_shop_check, (d, w) -> start())
        .setNegativeButton(android.R.string.ok, null));
  }

  static final int HOLD_MS = 3000;

  /** A box whose title, held for three seconds, leads to the owner's key: the others see no word of it (DevJunior,
   *  26.12.2026). Only out of sight; what keeps them out is the server, which wants the key. */
  @android.annotation.SuppressLint("ClickableViewAccessibility")
  private AlertDialog.Builder held(Runnable then) {
    TextView title = new TextView(activity);
    title.setTextAppearance(android.R.style.TextAppearance_DeviceDefault_DialogWindowTitle);
    title.setText(R.string.ingame_shop);
    title.setPadding(dp(24), dp(18), dp(24), dp(10));
    final Runnable open = () -> { if (!closed && title.isAttachedToWindow()) then.run(); };
    title.setOnTouchListener((v, e) -> {
      int what = e.getActionMasked();
      if (what == android.view.MotionEvent.ACTION_DOWN) main.postDelayed(open, HOLD_MS);
      if (what == android.view.MotionEvent.ACTION_UP || what == android.view.MotionEvent.ACTION_CANCEL) main.removeCallbacks(open);
      return true;
    });
    return new AlertDialog.Builder(activity).setCustomTitle(title);
  }

  private void askOwnerKey(String name) {
    EditText key = field(R.string.ingame_shop_key, InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD, 200);
    show(box(R.string.ingame_shop_owner).setMessage(R.string.ingame_shop_key_help).setView(framed(key))
        .setPositiveButton(android.R.string.ok, (d, w) -> {
          String k = key.getText().toString().trim();
          if (k.isEmpty()) return;
          Runnable own = () -> run(s(R.string.ingame_shop_connecting), x -> client.own(k), p -> { me = p; list(); }, null);
          if (me != null) own.run(); else request(name.isEmpty() ? s(R.string.ingame_shop_owner) : name, own);
        }).setNegativeButton(android.R.string.cancel, null));
  }

  // ---- the essential packs at the app's start (FirstSetup) ----

  /** Asks for access, or fetches what every player should have; then `go` (always, once). Offline: `go`, the next start again. */
  void essentials(Runnable go) {
    run(s(R.string.ingame_shop_connecting), x -> {
      try { return new Object[] {client.meOrIn(), Boolean.TRUE}; }
      catch (IOException e) { Log.i(TAG, "essentials: " + e); return new Object[] {null, Boolean.FALSE}; }
    }, got -> {
      if (got[1] == Boolean.FALSE) { left(go); return; }
      me = (ShopClient.Person) got[0];
      if (me == null) askForEssentials(go);
      else if (me.status.equals("approved")) getEssentials(go);
      else if (me.status.equals("blocked")) { FirstSetup.state(activity, FirstSetup.WITHOUT); left(go); }
      else if (FirstSetup.state(activity) == FirstSetup.ASKED) left(go);
      else asked(go);
    }, () -> left(go));
  }

  private void left(Runnable go) {
    if (shown != null) shown.dismiss();
    shown = null;
    go.run();
  }

  private void askForEssentials(Runnable go) {
    EditText name = field(R.string.ingame_shop_name, InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PERSON_NAME
        | InputType.TYPE_TEXT_FLAG_CAP_WORDS, 40);
    show(new AlertDialog.Builder(activity).setTitle(R.string.app_label).setMessage(R.string.ingame_essentials_ask).setView(framed(name)).setCancelable(false)
        .setPositiveButton(R.string.ingame_shop_request, (d, w) -> {
          String who = name.getText().toString().trim();
          if (who.isEmpty()) { askForEssentials(go); return; }
          run(s(R.string.ingame_shop_connecting), x -> client.ask(who, phone()), p -> {
            me = p;
            if (p.status.equals("approved")) getEssentials(go); else asked(go);
          }, () -> left(go));
        })
        .setNegativeButton(R.string.ingame_essentials_skip, (d, w) -> { FirstSetup.state(activity, FirstSetup.WITHOUT); left(go); }));
  }

  private void asked(Runnable go) {
    FirstSetup.state(activity, FirstSetup.ASKED);
    note(s(R.string.ingame_essentials_wait), () -> left(go));
  }

  private void getEssentials(Runnable go) {
    FirstSetup.state(activity, FirstSetup.ASKED);
    final int[] done = {0}, wanted = {0};
    inBox = true;
    run(s(R.string.ingame_shop_connecting), x -> {
      ModPack.recover(ModSwitch.shop);
      cards = client.mods();
      List<ShopCards.Card> many = new ArrayList<>();
      ShopCards.Card pack = FirstSetup.essential(cards);
      if (pack != null) many.add(pack);
      wanted[0] = many.size();
      return many.isEmpty() ? "" : fetch(many, x, done);
    }, text -> {
      inBox = false;
      if (done[0] > 0 && done[0] == wanted[0]) FirstSetup.state(activity, FirstSetup.HERE);
      if (done[0] > 0) host.changed();
      Log.i(TAG, "essentials: " + done[0] + " of " + wanted[0]);
      if (done[0] < wanted[0]) note(text, () -> left(go)); else left(go);  // (not published yet: the next start again)
    }, () -> { inBox = false; left(go); });
  }

  // ---- the list ----

  /** The versions here, by the cards' ids: what came from the shop and what was installed by hand (ShopPacks.versions). */
  private Map<String, Integer> installed() { return ShopPacks.have(cards, ModSwitch.shop == null ? null : ModSwitch.all(ModSwitch.shop)); }

  private void list() {
    run(s(R.string.ingame_shop_connecting), x -> { ModPack.recover(ModSwitch.shop); return client.mods(); }, this::list, null);
  }

  void list(List<ShopCards.Card> mods) {
    if (closed) return;
    cards = mods;
    if (shown != null) shown.dismiss();
    if (screen == null) screen = new ShopScreen(activity, version(), new ShopScreen.Host() {
      @Override public void stop() { if (loading != null) loading.set(true); }
      @Override public void remove(ShopCards.Card card) { ModShop.this.remove(card); }
      @Override public void edit(ShopCards.Card card) { ModShop.this.edit(card); }
      @Override public void addPicture(ShopCards.Card card) { pictureFor = card.id; out(host::pickPicture); }
      @Override public void dropPicture(ShopCards.Card card, int place) {
        ModShop.this.run(s(R.string.ingame_shop_connecting), x -> { client.dropPicture(card.id, place); return ""; }, x -> list(), null);
      }
      @Override public void restart() { 
        Runnable go = host.restart();
        if (go != null) show(box(R.string.ingame_shop).setMessage(R.string.ingame_mods_changed)
            .setNegativeButton(R.string.ingame_later, null).setPositiveButton(R.string.ingame_restart, (d, w) -> go.run()));
      }
      @Override public void get(ShopCards.Card card) { List<ShopCards.Card> one = new ArrayList<>(); one.add(card); download(one); }
      @Override public void getAll(List<ShopCards.Card> many) { askMany(many); }
      @Override public void refresh() { list(); }
      @Override public void manage() { ModShop.this.manage(); }
      @Override public void owner() { if (me != null && !me.owner) askOwnerKey(""); }
      @Override public byte[] picture(ShopCards.Card card, int place) throws IOException { return ModShop.this.picture(card, place); }
      @Override public Runnable game() { return host.game(); }
      @Override public void closed() { screen = null; }
    });
    File at = ModSwitch.shop == null ? activity.getFilesDir() : ModSwitch.shop.getParentFile();
    screen.show(mods, installed(), me != null && me.owner, at.getUsableSpace());
    if (due && host.restart() != null) screen.due();
    if (host.game() != null) sawAll();
  }

  /** The screen as it was, with what is here now. */
  private void again() { list(cards); }

  private String version() { return version(activity); }
  static String version(Activity activity) {
    try { return AppUpdate.plain(activity.getPackageManager().getPackageInfo(activity.getPackageName(), 0).versionName); }
    catch (android.content.pm.PackageManager.NameNotFoundException e) { return null; }
  }

  private static List<ShopCards.Card> listed;
  /** The library's picture of an installed pack without one of its own (ModsScreen); null none, or no answer. Off the main thread. */
  static synchronized byte[] pictureOf(Activity activity, ModList.Row row) {
    if (!here() || !ShopKeys.here(activity)) return null;
    ShopClient client = new ShopClient(BuildConfig.SHOP_URL);
    try {
      if (listed == null) listed = client.mods();
      ShopCards.Card c = ModList.card(row, listed);
      return c == null || c.picture.isEmpty() ? null : picture(activity, client, c, 0);
    } catch (IOException | RuntimeException e) {
      Log.i(TAG, "shop: no picture for the installed " + row.folder + ": " + e);
      if (listed == null) listed = new ArrayList<>();  // (not asked again for each pack; the next start does)
      return null;
    }
  }

  private byte[] picture(ShopCards.Card c, int place) throws IOException { return picture(activity, client, c, place); }

  /** From the app's cache, else from the shop; the name in the bucket changes with the picture. */
  private static byte[] picture(Activity activity, ShopClient client, ShopCards.Card c, int place) throws IOException {
    File dir = new File(activity.getCacheDir(), "shop-pictures"), f = new File(dir, ShopCards.picture(c, place).replaceAll("[^a-z0-9.-]", "_"));
    if (f.isFile()) {
      java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream();
      try (InputStream in = new java.io.FileInputStream(f)) { ShopFile.copy(in, out); }
      return out.toByteArray();
    }
    byte[] data = client.picture(c.id, place);
    if (dir.isDirectory() || dir.mkdirs()) {
      File part = new File(dir, f.getName() + ".part");
      try (OutputStream out = new FileOutputStream(part)) { out.write(data); }
      if (!part.renameTo(f)) part.delete();
    }
    return data;
  }

  private void askMany(List<ShopCards.Card> many) {
    if (many.isEmpty()) return;
    long n = 0;
    for (ShopCards.Card m : many) n += m.size;
    show(box(R.string.ingame_shop).setMessage(s(R.string.ingame_shop_many, many.size(), size(n)))
        .setPositiveButton(R.string.ingame_shop_download, (d, w) -> download(many))
        .setNegativeButton(android.R.string.cancel, null));
  }

  private void remove(ShopCards.Card m) {
    List<File> here = ShopPacks.versions(m, cards, ModSwitch.all(ModSwitch.shop));
    boolean own = false;
    for (File f : here) own |= !ModSwitch.fromShop(f);
    if (!own) { remove(here); return; }
    // (one installed by hand may be the player's only copy)
    show(box(R.string.ingame_shop).setMessage(s(R.string.ingame_mod_remove_one_text, m.name))
        .setPositiveButton(R.string.ingame_mod_delete, (d, w) -> remove(here)).setNegativeButton(android.R.string.cancel, null));
  }

  private void remove(List<File> here) {
    for (File f : here) ModSwitch.delete(f);
    due = true;
    host.changed();
    again();
    if (screen != null && host.restart() != null) screen.tell(s(R.string.ingame_shop_next_start), true);
  }

  // ---- the download: in the button and the line below, with the window to go on in (DevJunior: "que desaparezca ese pop up") ----

  /** What runs; null nothing. It goes on with the window closed. */
  private AtomicBoolean loading;
  private String lastLine = "";
  /** Mods came or went since the app started: they count from the next start. */
  private static boolean due;
  boolean loading() { return loading != null && !closed; }
  /** The window again while a download runs. */
  void reopen() { again(); if (screen != null) screen.loading(lastId, -1, lastLine); }
  private String lastId = "";

  /** The essential packs come behind the dialog with the bar, not in the library's window. */
  private volatile boolean inBox;

  private void working(AtomicBoolean mine, String id, int thousandth, String text) {
    if (inBox) { progress(mine, text, Math.max(0, thousandth), thousandth < 0 ? 0 : 1000); return; }
    main.post(() -> {
      if (loading != mine || mine.get() || closed) return;
      lastId = id;
      lastLine = text;
      if (screen != null) screen.loading(id, thousandth, text);
    });
  }

  /** The end of it, on the main thread. */
  private void ended(AtomicBoolean mine, String text, boolean came) {
    if (loading != mine || closed) return;
    loading = null;
    awake(false);
    if (came) { due = true; host.changed(); }
    if (screen == null) { if (!text.isEmpty()) android.widget.Toast.makeText(activity, text, android.widget.Toast.LENGTH_LONG).show(); return; }
    again();
    screen.tell(text, came && host.restart() != null);
  }

  private void download(List<ShopCards.Card> wanted) {
    if (loading()) return;
    final boolean modest = PerfProfile.active(activity.getSharedPreferences(CoreActivity.GRAPHICS_PREFS, android.content.Context.MODE_PRIVATE)) == PerfProfile.LOW;
    final List<ShopCards.Card> many = modest ? ShopCards.light(wanted, cards, installed().keySet()) : wanted;
    final AtomicBoolean x = loading = new AtomicBoolean();
    awake(true);
    lastId = many.get(0).id;
    lastLine = s(R.string.ingame_shop_connecting);
    if (screen != null) screen.loading(lastId, -1, lastLine);
    new Thread(() -> {
      int[] done = {0};
      String text;
      try { text = fetch(many, x, done); }
      catch (IOException | RuntimeException e) { Log.w(TAG, "shop: " + e); text = x.get() ? "" : reason(e); }
      final String said = x.get() && done[0] == 0 ? "" : text;
      main.post(() -> ended(x, said, done[0] > 0));
    }, "mod-shop").start();
  }

  /** Off the main thread: the mods one after the other; what to say at the end. */
  private String fetch(List<ShopCards.Card> many, AtomicBoolean x, int[] done) throws IOException {
    byte[] key = ShopKeys.fileKey(activity);
    Map<String, Integer> have = installed();
    List<String> off = new ArrayList<>(), failed = new ArrayList<>();
    for (int i = 0; i < many.size() && !x.get(); i++) {
      ShopCards.Card m = many.get(i);
      if (ModSwitch.shop.getParentFile().getUsableSpace() < m.size * 2 + (64 << 20)) throw new IOException(s(R.string.ingame_shop_no_room));
      final String text = (many.size() > 1 ? (i + 1) + "/" + many.size() + "  " : "") + m.name;
      final long[] last = {0};
      working(x, m.id, -1, text);
      try {
        ModPack.Done d = client.download(m, ModSwitch.shop, key, many.size() > 1 || have.containsKey(m.id), at -> {
          long now = SystemClock.uptimeMillis();
          if (now - last[0] > 150) { last[0] = now; working(x, m.id, (int) (at * 1000 / Math.max(1, m.size)), text + "  ·  " + size(at) + " / " + size(m.size)); }
          return !x.get();
        }, ShopPacks.versions(m, cards, ModSwitch.all(ModSwitch.shop)));
        done[0]++;
        off.addAll(d.switchedOff);
        if (d.how == ModPack.Done.How.ADDED && !ModSwitch.isOn(ModSwitch.pack(ModSwitch.shop, d.name))) off.add(d.name);
        Log.i(TAG, "shop: " + d.label() + " " + d.how);
      } catch (InterruptedIOException e) {
        if (x.get()) break;
        throw e;
      } catch (ShopClient.Refused e) {
        throw e;  // (blocked meanwhile: nothing more)
      } catch (IOException e) {
        Log.w(TAG, "shop: " + m.id + ": " + e);
        failed.add(m.name + ": " + e.getMessage());
        if (failed.size() > 2) break;
      }
    }
    String text = s(R.string.ingame_shop_done, done[0]);
    if (!off.isEmpty()) text += "\n" + s(R.string.ingame_shop_off, android.text.TextUtils.join(", ", off));
    if (!failed.isEmpty()) text += "\n" + s(R.string.ingame_failed, android.text.TextUtils.join("\n", failed));
    return text;
  }

  // ---- the owner ----

  private void manage() {
    show(box(R.string.ingame_shop_manage).setItems(new String[] {s(R.string.ingame_shop_people), s(R.string.ingame_shop_publish),
        s(R.string.ingame_shop_publish_here), s(R.string.ingame_shop_withdraw), s(R.string.ingame_shop_access), s(R.string.ingame_news_builds)}, (d, i) -> {
          if (i == 0) people();
          else if (i == 4) access();
          else if (i == 5) builds();
          else if (i == 1) {
            show(box(R.string.ingame_shop_publish).setMessage(R.string.ingame_shop_publish_help)
                .setPositiveButton(android.R.string.ok, (e, w) -> out(host::pickZips)).setNegativeButton(android.R.string.cancel, null));
          } else if (i == 2) publishHere();
          else withdraw(cards);
        }).setNegativeButton(android.R.string.cancel, null));
  }

  private void out(Runnable picker) {
    try { picker.run(); } catch (ActivityNotFoundException x) { note(s(R.string.data_folder_no_picker), null); }
  }

  /** The words of the card and the page. */
  private void edit(ShopCards.Card m) {
    LinearLayout col = new LinearLayout(activity);
    col.setOrientation(LinearLayout.VERTICAL);
    col.setPadding(dp(20), dp(4), dp(20), 0);
    EditText author = field(R.string.ingame_shop_author, InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_WORDS, 40);
    EditText about = field(R.string.ingame_shop_about, InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES, 200);
    author.setText(m.author);
    about.setText(m.about);
    EditText details = field(R.string.ingame_shop_details, InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES | InputType.TYPE_TEXT_FLAG_MULTI_LINE, 1500);
    details.setSingleLine(false);
    details.setMinLines(3);
    details.setMaxLines(8);
    details.setText(m.details);
    android.widget.Spinner kind = new android.widget.Spinner(activity);
    kind.setAdapter(new android.widget.ArrayAdapter<>(activity, android.R.layout.simple_spinner_dropdown_item, new String[] {
        s(R.string.ingame_shop_kind_character), s(R.string.ingame_shop_kind_weapon), s(R.string.ingame_shop_kind_play), s(R.string.ingame_shop_kind_sound)}));
    kind.setSelection(Math.max(0, java.util.Arrays.asList(ShopCards.KINDS).indexOf(m.kind)));
    col.addView(author); col.addView(about); col.addView(details); col.addView(kind, new LinearLayout.LayoutParams(-1, dp(48)));
    android.widget.ScrollView all = new android.widget.ScrollView(activity);
    all.addView(col);
    show(new AlertDialog.Builder(activity).setTitle(m.name).setView(all)
        .setPositiveButton(R.string.ingame_shop_save, (d, w) -> run(s(R.string.ingame_shop_connecting), x -> {
          client.words(m.id, author.getText().toString().trim(), about.getText().toString().trim(), ShopCards.KINDS[kind.getSelectedItemPosition()],
              details.getText().toString().trim());
          return "";
        }, x -> list(), null))
        .setNegativeButton(android.R.string.cancel, null));
  }

  /** The picked picture for the page that asked for it; its first one is the card's too. */
  void setPicture(Uri uri) {
    String id = pictureFor;
    pictureFor = null;
    if (id == null) return;
    run(s(R.string.ingame_shop_connecting), x -> {
      java.io.ByteArrayOutputStream raw = new java.io.ByteArrayOutputStream();
      try (InputStream in = activity.getContentResolver().openInputStream(uri)) {
        if (in == null) throw new IOException("the file cannot be read");
        byte[] b = new byte[1 << 16];
        for (int n; (n = in.read(b)) > 0;) { raw.write(b, 0, n); if (raw.size() > 24 << 20) throw new IOException("the picture is too large"); }
      }
      byte[] jpeg = jpeg(raw.toByteArray()), wide = wide(raw.toByteArray());
      if (jpeg == null || wide == null) throw new IOException("no picture");
      if (me == null) me = client.me();
      for (ShopCards.Card c : client.mods()) if (c.id.equals(id)) {
        int place = ShopCards.free(c);
        if (place == 0) break;
        client.setPicture(id, place, wide);
        if (c.shots.isEmpty()) client.setPicture(id, 0, jpeg);
      }
      return "";
    }, x -> list(), null);
  }

  /** The middle of a picture, 256 by 256 at most, as a JPEG; null when it is none. */
  static byte[] jpeg(byte[] data) {
    android.graphics.BitmapFactory.Options o = new android.graphics.BitmapFactory.Options();
    o.inJustDecodeBounds = true;
    android.graphics.BitmapFactory.decodeByteArray(data, 0, data.length, o);
    int side = Math.min(o.outWidth, o.outHeight);
    if (side <= 0) return null;
    o.inJustDecodeBounds = false;
    for (o.inSampleSize = 1; side / (o.inSampleSize * 2) >= 256;) o.inSampleSize *= 2;
    android.graphics.Bitmap b = android.graphics.BitmapFactory.decodeByteArray(data, 0, data.length, o);
    if (b == null) return null;
    side = Math.min(b.getWidth(), b.getHeight());
    int to = Math.min(256, side);
    // (a tall picture, a figure from head to feet: its upper part)
    int top = b.getHeight() > b.getWidth() ? (b.getHeight() - side) / 5 : 0;
    android.graphics.Bitmap out = android.graphics.Bitmap.createBitmap(to, to, android.graphics.Bitmap.Config.ARGB_8888);
    android.graphics.Canvas c = new android.graphics.Canvas(out);
    c.drawColor(0xff121614);
    int left = (b.getWidth() - side) / 2;
    c.drawBitmap(b, new android.graphics.Rect(left, top, left + side, top + side), new android.graphics.Rect(0, 0, to, to),
        new android.graphics.Paint(android.graphics.Paint.FILTER_BITMAP_FLAG));
    java.io.ByteArrayOutputStream jpeg = new java.io.ByteArrayOutputStream();
    out.compress(android.graphics.Bitmap.CompressFormat.JPEG, 86, jpeg);
    return jpeg.toByteArray();
  }

  /** The whole picture, 1280 by 960 at most, as a JPEG the shop takes (256 KB); null when it is none. */
  static byte[] wide(byte[] data) {
    android.graphics.BitmapFactory.Options o = new android.graphics.BitmapFactory.Options();
    o.inJustDecodeBounds = true;
    android.graphics.BitmapFactory.decodeByteArray(data, 0, data.length, o);
    if (o.outWidth <= 0 || o.outHeight <= 0) return null;
    o.inJustDecodeBounds = false;
    for (o.inSampleSize = 1; o.outWidth / (o.inSampleSize * 2) >= 1280 || o.outHeight / (o.inSampleSize * 2) >= 960;) o.inSampleSize *= 2;
    android.graphics.Bitmap b = android.graphics.BitmapFactory.decodeByteArray(data, 0, data.length, o);
    if (b == null) return null;
    float by = Math.min(1f, Math.min(1280f / b.getWidth(), 960f / b.getHeight()));
    for (int quality = 86; ; quality -= 12) {
      int w = Math.max(1, Math.round(b.getWidth() * by)), h = Math.max(1, Math.round(b.getHeight() * by));
      android.graphics.Bitmap out = android.graphics.Bitmap.createBitmap(w, h, android.graphics.Bitmap.Config.ARGB_8888);
      android.graphics.Canvas c = new android.graphics.Canvas(out);
      c.drawColor(0xff121614);
      c.drawBitmap(b, null, new android.graphics.Rect(0, 0, w, h), new android.graphics.Paint(android.graphics.Paint.FILTER_BITMAP_FLAG));
      java.io.ByteArrayOutputStream jpeg = new java.io.ByteArrayOutputStream();
      out.compress(android.graphics.Bitmap.CompressFormat.JPEG, Math.max(50, quality), jpeg);
      if (jpeg.size() <= 250 << 10) return jpeg.toByteArray();
      if (quality <= 50) by *= .8f;
    }
  }

  /** Open to everybody, or by request (DevJunior, 27.12.2026: "será público"). */
  private void access() {
    run(s(R.string.ingame_shop_connecting), x -> client.open(), open -> {
      final boolean to = !open;
      show(box(R.string.ingame_shop_access).setMessage(open ? R.string.ingame_shop_access_is_open : R.string.ingame_shop_access_is_asked)
          .setPositiveButton(to ? R.string.ingame_shop_access_open : R.string.ingame_shop_access_ask, (d, w) ->
              run(s(R.string.ingame_shop_connecting), x -> client.open(to), x -> access(), null))
          .setNegativeButton(android.R.string.cancel, null));
    }, null);
  }

  /** The app's own builds: ours come to the owner's phones by themselves, one of them he gives to everybody. */
  private void builds() {
    final int[] open = {0};
    run(s(R.string.ingame_shop_connecting), x -> client.builds(open), all -> {
      if (all.isEmpty()) { note(s(R.string.ingame_news_none), null); return; }
      java.text.DateFormat when = java.text.DateFormat.getDateTimeInstance(java.text.DateFormat.MEDIUM, java.text.DateFormat.SHORT);
      String[] rows = new String[all.size()];
      for (int i = 0; i < rows.length; i++) {
        ShopClient.Build b = all.get(i);
        rows[i] = b.build + "  ·  " + b.branch + "  ·  " + b.commit + (b.build == open[0] ? "  ·  " + s(R.string.ingame_news_public) : "")
            + "\n" + when.format(new java.util.Date(b.made * 1000));
      }
      show(box(R.string.ingame_news_builds).setItems(rows, (d, i) -> {
        ShopClient.Build b = all.get(i);
        AlertDialog.Builder box = box(R.string.ingame_news_builds).setMessage(s(R.string.ingame_news_all_ask, b.build)
            + "\n\n" + AppNews.notes(b.notes, Locale.getDefault().getLanguage()))
            .setNegativeButton(android.R.string.cancel, (e, w) -> builds())
            .setNeutralButton(R.string.ingame_share_install, (e, w) -> AppNews.fetch(activity, b));
        if (b.build != open[0]) box.setPositiveButton(R.string.ingame_news_all, (e, w) ->
            run(s(R.string.ingame_shop_connecting), x -> { client.giveOut(b.build); return ""; }, x -> builds(), null));
        show(box);
      }).setNegativeButton(android.R.string.cancel, null));
    }, null);
  }

  private void people() {
    run(s(R.string.ingame_shop_connecting), x -> client.people(), all -> {
      String[] rows = new String[all.size()];
      for (int i = 0; i < rows.length; i++) {
        ShopClient.Person p = all.get(i);
        rows[i] = p.name + "  ·  " + p.model + "\n" + (p.owner ? s(R.string.ingame_shop_owner) : s(p.status.equals("approved")
            ? R.string.ingame_shop_state_in : p.status.equals("blocked") ? R.string.ingame_shop_state_out : R.string.ingame_shop_state_asks));
      }
      AlertDialog.Builder b = box(R.string.ingame_shop_people).setItems(rows, (d, i) -> person(all.get(i)))
          .setNegativeButton(android.R.string.cancel, null);
      // (DevJunior, 27.12.2026: "administrar el acceso 1 x 1 será muy mal para mí")
      final List<ShopClient.Person> wait = new java.util.ArrayList<>();
      for (ShopClient.Person p : all) if (!p.owner && p.status.equals("pending")) wait.add(p);
      if (wait.size() > 1) b.setPositiveButton(s(R.string.ingame_shop_approve_all, wait.size()), (d, w) ->
          run(s(R.string.ingame_shop_connecting), x -> {
            for (ShopClient.Person p : wait) { if (x.get()) break; client.setStatus(p.id, "approved"); }
            return "";
          }, x -> people(), this::people));
      show(b);
    }, null);
  }

  private void person(ShopClient.Person p) {
    AlertDialog.Builder b = new AlertDialog.Builder(activity).setTitle(p.name).setMessage(p.model)
        .setNeutralButton(android.R.string.cancel, (d, w) -> people());
    if (!p.status.equals("approved")) b.setPositiveButton(R.string.ingame_shop_approve, (d, w) -> set(p, "approved"));
    if (!p.status.equals("blocked")) b.setNegativeButton(p.status.equals("pending") ? R.string.ingame_shop_reject : R.string.ingame_shop_block,
        (d, w) -> set(p, "blocked"));
    show(b);
  }

  private void set(ShopClient.Person p, String status) {
    run(s(R.string.ingame_shop_connecting), x -> { client.setStatus(p.id, status); return ""; }, x -> people(), this::people);
  }

  private void withdraw(List<ShopCards.Card> mods) {
    String[] rows = new String[mods.size()];
    boolean[] on = new boolean[rows.length];
    for (int i = 0; i < rows.length; i++) rows[i] = mods.get(i).name + " v" + mods.get(i).version;
    show(box(R.string.ingame_shop_withdraw).setMultiChoiceItems(rows, on, (d, i, is) -> on[i] = is)
        .setPositiveButton(R.string.ingame_shop_remove, (d, w) -> run(s(R.string.ingame_shop_connecting), x -> {
          for (int i = 0; i < on.length && !x.get(); i++) if (on[i]) client.withdraw(mods.get(i).id);
          return "";
        }, x -> list(), null)).setNegativeButton(android.R.string.cancel, null));
  }

  /** One row of what can go up: the pack, and the shop's version of it (0: none). */
  static final class Up {
    ShopCards.Card card;  // the shop's one; null none
    final ShopPacks.Found found;
    final int there, version;
    Up(ShopPacks.Found found, int there) {
      this.found = found; this.there = there; this.version = found.plain ? there + 1 : found.pack.version;
    }
  }
  private static final long MAX_MOD = 4L << 30;  // (port/shop/worker.js)

  /** What to look through for mods, one after the other. */
  private interface Finder { int count(); String name(int i); List<ShopPacks.Found> at(int i, File work) throws IOException; }

  /** The picked .zip files, each a mod or a collection: read, the owner says which go up. */
  void publish(List<Uri> uris) {
    gather(new Finder() {
      @Override public int count() { return uris.size(); }
      @Override public String name(int i) { String n = ModStore.displayName(activity.getContentResolver(), uris.get(i)); return n == null ? "Mod" : n; }
      @Override public List<ShopPacks.Found> at(int i, File work) throws IOException {
        File zip = new File(work, "picked" + i + ".zip");
        try (InputStream in = activity.getContentResolver().openInputStream(uris.get(i)); OutputStream out = new FileOutputStream(zip)) {
          if (in == null) throw new IOException("the file cannot be read");
          ShopFile.copy(in, out);
        }
        return ShopPacks.find(zip, name(i), work);
      }
    });
  }

  /** The mods installed by hand on this phone (DevJunior, 26.12.2026: "todos los mods que tengo en mi teléfono"). */
  void publishHere() {
    File mods = host.mods();
    final List<File> packs = new ArrayList<>();
    File[] all = mods == null ? null : mods.listFiles();
    if (all != null) {
      java.util.Arrays.sort(all);
      for (File f : all) if (f.isDirectory() && !f.getName().startsWith(".")) packs.add(f);
    }
    if (packs.isEmpty()) { note(s(R.string.ingame_two_mods_none), null); return; }
    gather(new Finder() {
      @Override public int count() { return packs.size(); }
      @Override public String name(int i) { return packs.get(i).getName(); }
      @Override public List<ShopPacks.Found> at(int i, File work) throws IOException {
        List<ShopPacks.Found> one = new ArrayList<>();
        ShopPacks.Found f = ShopPacks.of(packs.get(i));
        if (f != null) one.add(f);
        return one;
      }
    });
  }

  private void gather(Finder finder) {
    File work = new File(activity.getNoBackupFilesDir(), "shop-publish");
    int[] same = {0};
    List<Up> cardsOnly = new ArrayList<>();  // as here, but the shop's card lacks what the pack says
    run(s(R.string.ingame_shop_reading), x -> {
      ModSwitch.delete(work);
      if (!work.mkdirs()) throw new IOException("cannot create " + work);
      List<Up> up = new ArrayList<>();
      try {
        me = client.me();  // (the file picker may have closed the shop that asked for it)
        Map<String, ShopCards.Card> there = new HashMap<>();
        for (ShopCards.Card m : client.mods()) there.put(m.id, m);
        java.util.Set<String> seen = new java.util.HashSet<>();
        for (int i = 0; i < finder.count() && !x.get(); i++) {
          progress(x, s(R.string.ingame_shop_reading) + "\n" + finder.name(i), i, finder.count());
          for (ShopPacks.Found f : finder.at(i, work)) {
            ShopPacks.Found g = f;
            ShopCards.Card m = there.get(f.pack.id);
            // a mod without a number that the shop knows by its name is a version of that one
            if (f.plain && m == null) for (ShopCards.Card o : there.values()) if (ShopPacks.id(o.name).equals(f.pack.id)) m = o;
            if (f.plain && m != null) g = f.as(ModPack.of(m.id, m.name, 0));
            if (!seen.add(g.pack.id)) continue;
            boolean old = m != null && (f.plain ? ShopPacks.part(g, m.version, work).sha.equals(m.sha) : m.version >= f.pack.version);
            Up u = new Up(g, m == null ? 0 : m.version);
            u.card = m;
            if (!old) { up.add(u); continue; }
            same[0]++;
            if (m.kind.isEmpty() || m.shots.isEmpty() && g.picture != null || m.details.isEmpty() && !g.pack.details.isEmpty()) cardsOnly.add(u);
          }
        }
        if (up.isEmpty() && same[0] == 0) throw new IOException(s(R.string.ingame_shop_no_packs));
      } finally {
        if (x.get() || closed || up.isEmpty() && cardsOnly.isEmpty()) ModSwitch.delete(work);
      }
      return up;
    }, up -> {
      if (!up.isEmpty()) choose(up, cardsOnly, same[0], work);
      else if (!cardsOnly.isEmpty()) send(up, cardsOnly, same[0], work);
      else note(s(R.string.ingame_shop_published, 0, same[0]), this::list);
    }, this::list);
  }

  /** What goes up, with its version; what takes an older one's place says so. */
  void choose(List<Up> up, List<Up> cardsOnly, int same, File work) {
    String[] rows = new String[up.size()];
    boolean[] on = new boolean[rows.length];
    for (int i = 0; i < rows.length; i++) {
      Up u = up.get(i);
      rows[i] = u.found.pack.name + (u.there == 0 ? " v" + u.version : "\n" + s(R.string.ingame_shop_update, u.there, u.version))
          + (u.found.bytes > 0 ? "  ·  " + size(u.found.bytes) : "");
      on[i] = true;
    }
    show(box(R.string.ingame_shop_publish).setCancelable(false).setMultiChoiceItems(rows, on, (d, i, is) -> on[i] = is)
        .setPositiveButton(R.string.ingame_shop_publish_go, (d, w) -> {
          List<Up> go = new ArrayList<>();
          for (int i = 0; i < on.length; i++) if (on[i]) go.add(up.get(i));
          send(go, cardsOnly, same, work);
        }).setNegativeButton(android.R.string.cancel, (d, w) -> { ModSwitch.delete(work); list(); }));
  }

  private void send(List<Up> go, List<Up> cardsOnly, int same, File work) {
    run(s(R.string.ingame_shop_connecting), x -> {
      List<String> failed = new ArrayList<>();
      int done = 0;
      try {
        for (int i = 0; i < go.size(); i++) {
          if (x.get()) return "";
          progress(x, (i + 1) + "/" + go.size() + "  " + go.get(i).found.pack.name, 0, 0);
          ShopPacks.Ready r = ShopPacks.part(go.get(i).found, go.get(i).version, work);
          final String text = (i + 1) + "/" + go.size() + "  " + r.name + " v" + r.version;
          final long all = r.zip.length();
          if (all > MAX_MOD) { failed.add(r.name + ": " + size(all) + " > " + size(MAX_MOD)); continue; }
          try {
            client.publish(r, at -> { progress(x, text + "\n" + size(at) + " / " + size(all), at, all); return !x.get(); });
          } catch (ShopClient.Refused e) {
            throw e;
          } catch (IOException e) {  // (one that did not go up leaves the others their turn)
            if (x.get()) return "";
            Log.w(TAG, "shop: " + r.id + ": " + e);
            failed.add(r.name + ": " + e.getMessage());
            if (failed.size() > 2) break;
            continue;
          }
          done++;
          Log.i(TAG, "shop: published " + r.id + " v" + r.version);
          card(go.get(i), failed);
        }
        for (int i = 0; i < cardsOnly.size() && !x.get(); i++) {
          progress(x, cardsOnly.get(i).found.pack.name, i, cardsOnly.size());
          card(cardsOnly.get(i), failed);
        }
      } finally {
        ModSwitch.delete(work);
      }
      String text = s(R.string.ingame_shop_published, done, same);
      return failed.isEmpty() ? text : text + "\n\n" + s(R.string.ingame_failed, android.text.TextUtils.join("\n", failed));
    }, text -> note(text, this::list), this::list);
  }

  /** The card of a pack that went up: the pack's own words and picture, else what the shop has, else the owner's name. */
  private void card(Up u, List<String> failed) {
    ShopPacks.Found f = u.found;
    boolean fresh = u.card == null || u.card.kind.isEmpty();
    try {
      if (fresh || !f.pack.kind.isEmpty()) {
        String author = !f.pack.author.isEmpty() ? f.pack.author : u.card != null && !u.card.author.isEmpty() ? u.card.author : f.plain && me != null ? me.name : "";
        client.words(f.pack.id, author, !f.pack.about.isEmpty() ? f.pack.about : u.card == null ? "" : u.card.about, f.kind,
            !f.pack.details.isEmpty() ? f.pack.details : u.card == null ? "" : u.card.details);
      }
      // (the pack's pictures take the page's places from the first on; without one in it the shop's stay)
      for (int i = 0; i < f.pictures.size() && i < ShopCards.SHOTS; i++) {
        byte[] raw = ShopPacks.picture(f, f.pictures.get(i)), jpeg = raw == null ? null : jpeg(raw), wide = raw == null ? null : wide(raw);
        if (wide != null) client.setPicture(f.pack.id, i + 1, wide);
        if (i == 0 && jpeg != null) client.setPicture(f.pack.id, 0, jpeg);
      }
    } catch (IOException | RuntimeException e) {
      Log.w(TAG, "shop: the card of " + f.pack.id + ": " + e);
      failed.add(f.pack.name + ": " + e.getMessage());
    }
  }
}
