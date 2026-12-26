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
 * ShopKeys.folder). The owner's phone also has the people and the publishing of a .zip. The server: port/shop. On the start
 * screen, as the game must not read packs that are being replaced.
 */
final class ModShop {
  private static final String TAG = "RE4Shop";

  private final Activity activity;
  private final Runnable changed, pick;
  private final ShopClient client = new ShopClient(BuildConfig.SHOP_URL);
  private final Handler main = new Handler(Looper.getMainLooper());
  private volatile boolean closed;
  private AtomicBoolean stop = new AtomicBoolean();
  private AlertDialog shown;
  private ProgressBar bar;
  private TextView line;
  private ShopClient.Person me;

  /** This build knows a shop. */
  static boolean here() { return BuildConfig.SHOP_URL.startsWith("https://"); }

  /** `pick` opens the file picker for publish(). */
  ModShop(Activity activity, Runnable changed, Runnable pick) {
    this.activity = activity; this.changed = changed; this.pick = pick;
  }

  private String s(int id, Object... with) { return activity.getString(id, with); }
  private int dp(int v) { return Math.round(v * activity.getResources().getDisplayMetrics().density); }
  private static String size(long n) { return String.format(Locale.getDefault(), "%.1f MB", n / 1048576.0); }

  void close() {
    closed = true;
    stop.set(true);
    main.removeCallbacksAndMessages(null);
    if (shown != null) shown.dismiss();
    shown = null;
    awake(false);
  }

  /** The screen stays on and as it is turned (a turn would build the screen, and with it this shop, anew). */
  private void awake(boolean on) {
    activity.setRequestedOrientation(on ? android.content.pm.ActivityInfo.SCREEN_ORIENTATION_LOCKED
        : android.content.pm.ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED);
    if (on) activity.getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    else activity.getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
  }

  private void show(AlertDialog.Builder b) {
    if (closed) return;
    if (shown != null) shown.dismiss();
    shown = b.create();
    shown.show();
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
    run(s(R.string.ingame_shop_connecting), x -> { ShopClient.Person p = client.me(); return new ShopClient.Person[] {p}; }, got -> {
      me = got[0];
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
    show(box(R.string.ingame_shop).setMessage(R.string.ingame_shop_ask).setView(framed(name))
        .setPositiveButton(R.string.ingame_shop_request, (d, w) -> request(name.getText().toString().trim(), this::waiting))
        .setNeutralButton(R.string.ingame_shop_owner, (d, w) -> askOwnerKey(name.getText().toString().trim()))
        .setNegativeButton(android.R.string.cancel, null));
  }

  private void request(String name, Runnable then) {
    if (name.isEmpty()) { askName(); return; }
    String maker = Build.MANUFACTURER == null ? "" : Build.MANUFACTURER, model = Build.MODEL == null ? "" : Build.MODEL;
    String phone = model.toLowerCase(Locale.ROOT).startsWith(maker.toLowerCase(Locale.ROOT)) ? model : maker + " " + model;
    run(s(R.string.ingame_shop_connecting), x -> client.ask(name, phone), p -> {
      me = p;
      if (p.status.equals("approved")) list(); else then.run();
    }, null);
  }

  private void waiting() {
    show(box(R.string.ingame_shop).setMessage(R.string.ingame_shop_waiting)
        .setPositiveButton(R.string.ingame_shop_check, (d, w) -> start())
        .setNeutralButton(R.string.ingame_shop_owner, (d, w) -> askOwnerKey(""))
        .setNegativeButton(android.R.string.ok, null));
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

  // ---- the list ----

  /** The versions here: the pack's id to its version (game/mods and the shop's). */
  private static Map<String, Integer> installed() {
    Map<String, Integer> out = new HashMap<>();
    File shop = ModSwitch.shop;
    File[] all = shop == null ? null : ModSwitch.all(shop);
    if (all != null) for (File f : all) {
      if (!f.isDirectory() || f.getName().startsWith(".")) continue;
      ModPack p = ModPack.read(f);
      if (p != null) out.merge(p.id, p.version, Math::max);
    }
    return out;
  }

  private void list() {
    run(s(R.string.ingame_shop_connecting), x -> { ModPack.recover(ModSwitch.shop); return client.mods(); }, this::list, null);
  }

  private void list(List<ShopClient.Mod> mods) {
    Map<String, Integer> have = installed();
    List<ShopClient.Mod> todo = new ArrayList<>(), updates = new ArrayList<>();
    String[] rows = new String[mods.size()];
    for (int i = 0; i < rows.length; i++) {
      ShopClient.Mod m = mods.get(i);
      Integer v = have.get(m.id);
      String state = v == null ? size(m.size) : v < m.version ? s(R.string.ingame_shop_update, v, m.version) : "✓ " + s(R.string.ingame_shop_here);
      rows[i] = m.name + "  v" + m.version + "\n" + state;
      if (v == null || v < m.version) todo.add(m);
      if (v != null && v < m.version) updates.add(m);
    }
    AlertDialog.Builder b = new AlertDialog.Builder(activity).setTitle(updates.isEmpty() ? s(R.string.ingame_shop)
        : s(R.string.ingame_shop_updates, updates.size())).setNegativeButton(android.R.string.cancel, null);
    if (rows.length == 0) b.setMessage(R.string.ingame_shop_empty); else b.setItems(rows, (d, i) -> chosen(mods.get(i), have.get(mods.get(i).id), mods));
    List<ShopClient.Mod> many = updates.isEmpty() ? todo : updates;
    if (!many.isEmpty()) b.setPositiveButton(updates.isEmpty() ? R.string.ingame_shop_all : R.string.ingame_shop_update_all, (d, w) -> askMany(many, mods));
    if (me != null && me.owner) b.setNeutralButton(R.string.ingame_shop_manage, (d, w) -> manage(mods));
    show(b);
  }

  private void askMany(List<ShopClient.Mod> many, List<ShopClient.Mod> all) {
    long n = 0;
    for (ShopClient.Mod m : many) n += m.size;
    show(box(R.string.ingame_shop).setMessage(s(R.string.ingame_shop_many, many.size(), size(n)))
        .setPositiveButton(R.string.ingame_shop_download, (d, w) -> download(many))
        .setNegativeButton(android.R.string.cancel, (d, w) -> list(all)));
  }

  private void chosen(ShopClient.Mod m, Integer have, List<ShopClient.Mod> all) {
    AlertDialog.Builder b = new AlertDialog.Builder(activity).setTitle(m.name + " v" + m.version)
        .setMessage(size(m.size) + (have == null ? "" : "\n" + s(R.string.ingame_shop_here) + ": v" + have))
        .setNegativeButton(android.R.string.cancel, (d, w) -> list(all));
    if (have == null || have < m.version) {
      List<ShopClient.Mod> one = new ArrayList<>();
      one.add(m);
      b.setPositiveButton(R.string.ingame_shop_download, (d, w) -> download(one));
    }
    if (have != null) b.setNeutralButton(R.string.ingame_shop_remove, (d, w) -> {
      File[] packs = ModSwitch.all(ModSwitch.shop);
      if (packs != null) for (File f : packs) {
        ModPack p = f.isDirectory() && !f.getName().startsWith(".") ? ModPack.read(f) : null;
        if (p != null && p.id.equals(m.id)) ModSwitch.delete(f);
      }
      changed.run();
      list(all);
    });
    show(b);
  }

  private void download(List<ShopClient.Mod> many) {
    run(s(R.string.ingame_shop_connecting), x -> {
      byte[] key = ShopKeys.fileKey(activity);
      Map<String, Integer> have = installed();
      List<String> off = new ArrayList<>(), failed = new ArrayList<>();
      int done = 0;
      for (int i = 0; i < many.size() && !x.get(); i++) {
        ShopClient.Mod m = many.get(i);
        if (ModSwitch.shop.getParentFile().getUsableSpace() < m.size * 3 + (64 << 20)) throw new IOException(s(R.string.ingame_shop_no_room));
        final String text = (many.size() > 1 ? (i + 1) + "/" + many.size() + "  " : "") + m.name;
        final long[] last = {0};
        try {
          ModPack.Done d = client.download(m, ModSwitch.shop, key, many.size() > 1 || have.containsKey(m.id), at -> {
            long now = SystemClock.uptimeMillis();
            if (now - last[0] > 150) { last[0] = now; progress(x, text + "\n" + size(at) + " / " + size(m.size), at, m.size); }
            return !x.get();
          });
          done++;
          off.addAll(d.switchedOff);
          if (d.how == ModPack.Done.How.ADDED && !ModSwitch.isOn(ModSwitch.pack(ModSwitch.shop, d.name))) off.add(d.name);
          Log.i(TAG, "shop: " + d.label() + " " + d.how);
        } catch (InterruptedIOException e) {
          if (x.get()) return "";
          throw e;
        } catch (ShopClient.Refused e) {
          throw e;  // (blocked meanwhile: nothing more)
        } catch (IOException e) {
          Log.w(TAG, "shop: " + m.id + ": " + e);
          failed.add(m.name + ": " + e.getMessage());
          if (failed.size() > 2) break;
        }
      }
      String text = s(R.string.ingame_shop_done, done);
      if (!off.isEmpty()) text += "\n\n" + s(R.string.ingame_shop_off, android.text.TextUtils.join(", ", off));
      if (!failed.isEmpty()) text += "\n\n" + s(R.string.ingame_failed, android.text.TextUtils.join("\n", failed));
      return text;
    }, text -> { changed.run(); note(text, this::list); }, this::list);
  }

  // ---- the owner ----

  private void manage(List<ShopClient.Mod> mods) {
    show(box(R.string.ingame_shop_manage).setItems(new String[] {s(R.string.ingame_shop_people), s(R.string.ingame_shop_publish),
        s(R.string.ingame_shop_withdraw)}, (d, i) -> {
          if (i == 0) people();
          else if (i == 1) {
            show(box(R.string.ingame_shop_publish).setMessage(R.string.ingame_shop_publish_help)
                .setPositiveButton(android.R.string.ok, (e, w) -> {
                  try { pick.run(); } catch (ActivityNotFoundException x) { note(s(R.string.data_folder_no_picker), null); }
                }).setNegativeButton(android.R.string.cancel, (e, w) -> list(mods)));
          } else withdraw(mods);
        }).setNegativeButton(android.R.string.cancel, (d, w) -> list(mods)));
  }

  private void people() {
    run(s(R.string.ingame_shop_connecting), x -> client.people(), all -> {
      String[] rows = new String[all.size()];
      for (int i = 0; i < rows.length; i++) {
        ShopClient.Person p = all.get(i);
        rows[i] = p.name + "  ·  " + p.model + "\n" + (p.owner ? s(R.string.ingame_shop_owner) : s(p.status.equals("approved")
            ? R.string.ingame_shop_state_in : p.status.equals("blocked") ? R.string.ingame_shop_state_out : R.string.ingame_shop_state_asks));
      }
      show(box(R.string.ingame_shop_people).setItems(rows, (d, i) -> person(all.get(i)))
          .setNegativeButton(android.R.string.cancel, (d, w) -> list()));
    }, this::list);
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

  private void withdraw(List<ShopClient.Mod> mods) {
    String[] rows = new String[mods.size()];
    boolean[] on = new boolean[rows.length];
    for (int i = 0; i < rows.length; i++) rows[i] = mods.get(i).name + " v" + mods.get(i).version;
    show(box(R.string.ingame_shop_withdraw).setMultiChoiceItems(rows, on, (d, i, is) -> on[i] = is)
        .setPositiveButton(R.string.ingame_shop_remove, (d, w) -> run(s(R.string.ingame_shop_connecting), x -> {
          for (int i = 0; i < on.length && !x.get(); i++) if (on[i]) client.withdraw(mods.get(i).id);
          return "";
        }, x -> list(), this::list)).setNegativeButton(android.R.string.cancel, (d, w) -> list(mods)));
  }

  /** One row of what can go up: the pack, and the shop's version of it (0: none). */
  static final class Up {
    final ShopPacks.Found found;
    final int there, version;
    Up(ShopPacks.Found found, int there) {
      this.found = found; this.there = there; this.version = found.plain ? there + 1 : found.pack.version;
    }
  }
  private static final long MAX_MOD = 95L << 20;  // (port/shop/worker.js)

  /** The picked .zip files, each a mod or a collection: read, the owner says which go up. */
  void publish(List<Uri> uris) {
    File work = new File(activity.getNoBackupFilesDir(), "shop-publish");
    int[] same = {0};
    run(s(R.string.ingame_shop_reading), x -> {
      ModSwitch.delete(work);
      if (!work.mkdirs()) throw new IOException("cannot create " + work);
      List<Up> up = new ArrayList<>();
      try {
        me = client.me();  // (the file picker may have closed the shop that asked for it)
        Map<String, ShopClient.Mod> there = new HashMap<>();
        for (ShopClient.Mod m : client.mods()) there.put(m.id, m);
        java.util.Set<String> seen = new java.util.HashSet<>();
        for (int i = 0; i < uris.size() && !x.get(); i++) {
          File zip = new File(work, "picked" + i + ".zip");
          try (InputStream in = activity.getContentResolver().openInputStream(uris.get(i)); OutputStream out = new FileOutputStream(zip)) {
            if (in == null) throw new IOException("the file cannot be read");
            ShopFile.copy(in, out);
          }
          String name = ModStore.displayName(activity.getContentResolver(), uris.get(i));
          for (ShopPacks.Found f : ShopPacks.find(zip, name == null ? "Mod" : name, work)) {
            ShopPacks.Found g = f;
            ShopClient.Mod m = there.get(f.pack.id);
            // a mod without a number that the shop knows by its name is a version of that one
            if (f.plain && m == null) for (ShopClient.Mod o : there.values()) if (ShopPacks.id(o.name).equals(f.pack.id)) m = o;
            if (f.plain && m != null) g = new ShopPacks.Found(f.zip, f.root, f.folder, ModPack.of(m.id, m.name, 0), true);
            if (!seen.add(g.pack.id)) continue;
            boolean old = m != null && (f.plain ? ShopPacks.part(g, m.version, work).sha.equals(m.sha) : m.version >= f.pack.version);
            if (old) same[0]++; else up.add(new Up(g, m == null ? 0 : m.version));
          }
        }
        if (up.isEmpty() && same[0] == 0) throw new IOException(s(R.string.ingame_shop_no_packs));
      } finally {
        if (x.get() || closed || up.isEmpty()) ModSwitch.delete(work);
      }
      return up;
    }, up -> {
      if (up.isEmpty()) note(s(R.string.ingame_shop_published, 0, same[0]), this::list);
      else choose(up, same[0], work);
    }, this::list);
  }

  /** What goes up, with its version; what takes an older one's place says so. */
  void choose(List<Up> up, int same, File work) {
    String[] rows = new String[up.size()];
    boolean[] on = new boolean[rows.length];
    for (int i = 0; i < rows.length; i++) {
      Up u = up.get(i);
      rows[i] = u.found.pack.name + (u.there == 0 ? " v" + u.version : "\n" + s(R.string.ingame_shop_update, u.there, u.version));
      on[i] = true;
    }
    show(box(R.string.ingame_shop_publish).setCancelable(false).setMultiChoiceItems(rows, on, (d, i, is) -> on[i] = is)
        .setPositiveButton(R.string.ingame_shop_publish_go, (d, w) -> {
          List<Up> go = new ArrayList<>();
          for (int i = 0; i < on.length; i++) if (on[i]) go.add(up.get(i));
          send(go, same, work);
        }).setNegativeButton(android.R.string.cancel, (d, w) -> { ModSwitch.delete(work); list(); }));
  }

  private void send(List<Up> go, int same, File work) {
    run(s(R.string.ingame_shop_connecting), x -> {
      List<String> failed = new ArrayList<>();
      int done = 0;
      try {
        for (int i = 0; i < go.size(); i++) {
          if (x.get()) return "";
          ShopPacks.Ready r = ShopPacks.part(go.get(i).found, go.get(i).version, work);
          final String text = (i + 1) + "/" + go.size() + "  " + r.name + " v" + r.version;
          final long all = r.zip.length();
          if (all > MAX_MOD) { failed.add(r.name + ": " + size(all) + " > " + size(MAX_MOD)); continue; }
          client.publish(r, at -> { progress(x, text + "\n" + size(at) + " / " + size(all), at, all); return !x.get(); });
          done++;
          Log.i(TAG, "shop: published " + r.id + " v" + r.version);
        }
      } finally {
        ModSwitch.delete(work);
      }
      String text = s(R.string.ingame_shop_published, done, same);
      return failed.isEmpty() ? text : text + "\n\n" + s(R.string.ingame_failed, android.text.TextUtils.join("\n", failed));
    }, text -> note(text, this::list), this::list);
  }
}
