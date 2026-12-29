package com.ast.re4decomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.res.ColorStateList;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.text.Editable;
import android.text.InputType;
import android.text.TextUtils;
import android.text.TextWatcher;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.inputmethod.EditorInfo;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.ImageButton;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.Switch;
import android.widget.TextView;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.RejectedExecutionException;

/**
 * The installed mods in a window of their own (DevJunior, 26.12.2026, his picture): tabs with how many are on and off, a search, a
 * kind, an order; a row a mod with its picture, its state, a switch, what else it has to choose and a bin; below the free space
 * and what brings or removes mods. Switching asks nothing: "Restart" waits below until one wants it. With a controller: the pad
 * moves, A presses, B goes back, L1 / R1 change the tab.
 */
final class ModsScreen extends AppWindow {
  interface Host {
    /** The installed packs; called off the main thread. */
    List<ModList.Row> rows();
    long free();
    /** The library's picture of a pack that has none of its own, null none; off the main thread, it may ask the network. */
    byte[] libraryPicture(ModList.Row row);
    /** On or off; the packs switched off for it, null when it failed. */
    String[] turn(String folder, boolean on);
    /** Its weapons or its songs (the menu's own boxes); refresh() afterwards. */
    void choose(ModList.Row row);
    boolean remove(String folder);
    void removeAll();
    void add(int how);
    void songs();
    /** The library; null when this app has none. */
    Runnable library();
    void restart();
    void game();
    void closed();
  }
  static final int ZIP = 0, FOLDER = 1, FOLDERS = 2;

  private static final int BACK = 0xff0f1417, LINE = 0xff181e21, EDGE = 0xff2b3337, GOLD = 0xffc9a25a, DARK = 0xff17130a,
      ON_FILL = 0xff16301f, ON_EDGE = 0xff2f6b45, ON_INK = 0xff7fd39b, RED_FILL = 0xff331a1b, RED_EDGE = 0xff70302f, RED_INK = 0xfff08a84;

  private final Host host;
  private final ExecutorService work = Executors.newSingleThreadExecutor();
  private final Map<String, Bitmap> pictures = new HashMap<>();
  private final Button[] tabs = new Button[3];
  private final Button kind, sort, again;
  private final EditText search;
  private final TextView foot, empty, chip;
  private final LinearLayout list;
  private List<ModList.Row> all = new ArrayList<>();
  private int tab, by, kindAt = -1;
  private String told = "", space = "";
  private boolean due, read;

  ModsScreen(Activity activity, String version, Host host) {
    super(activity);
    this.host = host;
    LinearLayout root = column();
    root.setPadding(dp(14), dp(10), dp(14), dp(8));
    root.setBackground(shape(BACK, EDGE, 12));

    LinearLayout head = row();
    head.addView(plain("←  " + s(R.string.ingame_return), 14, v -> dismiss()));
    TextView title = text(s(R.string.ingame_mods_title), 20, CoreMenu.INK, true);
    title.setSingleLine(true);
    title.setEllipsize(TextUtils.TruncateAt.END);
    title.setPadding(dp(14), 0, dp(10), 0);
    head.addView(title, new LinearLayout.LayoutParams(-2, -2));
    chip = text("", 11, GOLD, false);
    chip.setPadding(dp(9), dp(2), dp(9), dp(2));
    chip.setBackground(shape(0xff241f14, 0xff6a5630, 10));
    head.addView(chip);
    head.addView(new View(activity), new LinearLayout.LayoutParams(0, 1, 1));
    if (version != null) {
      TextView v = text("v" + version, 12, CoreMenu.MUTED, false);
      v.setPadding(0, 0, dp(12), 0);
      head.addView(v);
    }
    head.addView(golden(s(R.string.ingame_back), 14, v -> { dismiss(); host.game(); }));
    root.addView(head, new LinearLayout.LayoutParams(-1, -2));
    rule(root, 8, 8);

    LinearLayout bar = row();
    LinearLayout group = row();
    group.setBackground(shape(0xff12181b, EDGE, 7));
    group.setPadding(dp(2), dp(2), dp(2), dp(2));
    for (int i = 0; i < tabs.length; i++) {
      final int n = i;
      tabs[i] = plain("", 12, v -> tab(n));
      StateListDrawable d = new StateListDrawable();
      d.addState(new int[] {android.R.attr.state_focused}, ring(0xff2b3337));
      d.addState(new int[] {android.R.attr.state_selected}, shape(0xff2e373b, 0xff3d484d, 5));
      d.addState(new int[0], shape(0, 0, 5));
      tabs[i].setBackground(d);
      tabs[i].setMinHeight(dp(30)); tabs[i].setMinimumHeight(dp(30));
      group.addView(tabs[i]);
    }
    bar.addView(group);
    search = new EditText(activity);
    search.setHint("🔍  " + s(R.string.ingame_shop_search));
    search.setSingleLine(true);
    search.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
    search.setImeOptions(EditorInfo.IME_ACTION_SEARCH | EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_FLAG_NO_FULLSCREEN);
    search.setTextSize(13);
    search.setTextColor(CoreMenu.INK);
    search.setHintTextColor(CoreMenu.MUTED);
    search.setPadding(dp(10), dp(4), dp(10), dp(4));
    search.setMinHeight(dp(34));
    look(search, 6);
    search.addTextChangedListener(new TextWatcher() {
      @Override public void beforeTextChanged(CharSequence c, int a, int b, int d) { }
      @Override public void onTextChanged(CharSequence c, int a, int b, int d) { }
      @Override public void afterTextChanged(Editable e) { fill(); }
    });
    bar.addView(search, after(new LinearLayout.LayoutParams(0, -2, 1), 10));
    kind = plain("", 12, v -> askKind());
    sort = plain("", 12, v -> askSort());
    bar.addView(kind, after(new LinearLayout.LayoutParams(-2, -2), 8));
    bar.addView(sort, after(new LinearLayout.LayoutParams(-2, -2), 8));
    root.addView(bar, new LinearLayout.LayoutParams(-1, -2));

    FrameLayout middle = new FrameLayout(activity);
    ScrollView scroll = new ScrollView(activity);
    scroll.setFillViewport(true);
    list = column();
    list.setPadding(0, dp(8), 0, dp(4));
    scroll.addView(list, new ViewGroup.LayoutParams(-1, -2));
    middle.addView(scroll, new FrameLayout.LayoutParams(-1, -1));
    empty = text("…", 16, CoreMenu.MUTED, false);
    empty.setGravity(Gravity.CENTER);
    middle.addView(empty, new FrameLayout.LayoutParams(-1, -1));
    root.addView(middle, new LinearLayout.LayoutParams(-1, 0, 1));

    rule(root, 2, 8);
    LinearLayout bottom = row();
    foot = text("", 12, CoreMenu.MUTED, false);
    foot.setMaxLines(2);
    foot.setEllipsize(TextUtils.TruncateAt.END);
    foot.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
    bottom.addView(foot, new LinearLayout.LayoutParams(0, -2, 1));
    again = golden(s(R.string.ingame_restart), 12, v -> { dismiss(); host.restart(); });
    again.setVisibility(View.GONE);
    LinearLayout acts = row();
    acts.addView(again, after(new LinearLayout.LayoutParams(-2, -2), 0));
    acts.addView(plain("＋ " + s(R.string.ingame_mods_add), 12, v -> askAdd()), after(new LinearLayout.LayoutParams(-2, -2), 8));
    acts.addView(plain("♪ " + s(R.string.ingame_mus_songs), 12, v -> host.songs()), after(new LinearLayout.LayoutParams(-2, -2), 8));
    acts.addView(red(s(R.string.ingame_mods_remove), 12, v -> askRemoveAll()), after(new LinearLayout.LayoutParams(-2, -2), 8));
    if (host.library() != null) {
      acts.addView(golden("⬇ " + s(R.string.ingame_shop), 12, v -> { Runnable go = host.library(); if (go != null) go.run(); }), after(new LinearLayout.LayoutParams(-2, -2), 8));
    }
    HorizontalScrollView slide = new HorizontalScrollView(activity);
    slide.setHorizontalScrollBarEnabled(false);
    slide.addView(acts);
    bottom.addView(slide, after(new LinearLayout.LayoutParams(-2, -2), 10));
    root.addView(bottom, new LinearLayout.LayoutParams(-1, -2));

    setContentView(root);
    setOnDismissListener(d -> { gone = true; work.shutdownNow(); main.removeCallbacksAndMessages(null); host.closed(); });
    marks();
  }

  // ---- what it shows ----

  /** The packs read anew (after something came, went or was switched). */
  void refresh() {
    off(() -> {
      List<ModList.Row> rows = host.rows();
      long free = host.free();
      main.post(() -> {
        if (gone) return;
        all = rows;
        read = true;
        space = s(R.string.ingame_shop_foot, String.format(Locale.getDefault(), "%.1f GB", free / 1073741824.0), rows.size());
        fill();
        List<ModList.Row> bare = new ArrayList<>();
        for (ModList.Row r : rows) if (!pictures.containsKey(key(r))) { if (r.picture != null) load(r); else { pictures.put(key(r), null); bare.add(r); } }
        if (!bare.isEmpty()) new Thread(() -> {  // (not on `work`: a slow network must not hold the switches)
          for (ModList.Row r : bare) { if (gone) return; byte[] data = host.libraryPicture(r); if (data != null) shown(key(r), decode(data)); }
        }, "mods-library-pictures").start();
      });
    });
  }

  /** Something counts from the next start. */
  void due(String line) {
    due = true;
    told = line;
    marks();
  }

  private void off(Runnable what) {
    try { work.execute(what); } catch (RejectedExecutionException closed) { /* the window went */ }
  }

  private static String key(ModList.Row r) { return r.picture == null ? "library|" + r.folder : r.picture.getPath() + "|" + r.picture.lastModified(); }

  private void load(ModList.Row r) {
    final String key = key(r);
    pictures.put(key, null);
    off(() -> {
      Bitmap got = null;
      try (InputStream in = ShopFile.open(r.picture)) {
        ByteArrayOutputStream b = new ByteArrayOutputStream();
        ShopFile.copy(in, b);
        got = decode(b.toByteArray());
      } catch (IOException | RuntimeException e) {
        android.util.Log.w("RE4Mods", "mods: no picture of " + r.folder + ": " + e);
      }
      shown(key, got);
    });
  }

  private Bitmap decode(byte[] data) {
    BitmapFactory.Options o = new BitmapFactory.Options();
    o.inJustDecodeBounds = true;
    BitmapFactory.decodeByteArray(data, 0, data.length, o);
    o.inSampleSize = Math.max(1, Integer.highestOneBit(Math.max(1, Math.min(o.outWidth / dp(84), o.outHeight / dp(48)))));
    o.inJustDecodeBounds = false;
    o.inPreferredConfig = Bitmap.Config.RGB_565;
    return BitmapFactory.decodeByteArray(data, 0, data.length, o);
  }

  private void shown(String key, Bitmap b) {
    if (b != null) main.post(() -> {
      if (gone) return;
      pictures.put(key, b);
      View v = list.findViewWithTag(key);
      if (!(v instanceof ImageView)) return;
      ((ImageView) v).setImageBitmap(b);
      ((ViewGroup) v.getParent()).getChildAt(0).setVisibility(View.GONE);  // the letters below it
    });
  }

  private void marks() {
    int[] names = {R.string.ingame_shop_tab_all, R.string.ingame_mods_tab_on, R.string.ingame_mods_tab_off};
    for (int i = 0; i < tabs.length; i++) {
      tabs[i].setText(s(names[i]) + (read ? " (" + ModList.count(all, i) + ")" : ""));
      tabs[i].setSelected(i == tab);
    }
    chip.setText("●  " + s(R.string.ingame_mods_in_use, ModList.count(all, ModList.ON), all.size()));
    chip.setVisibility(read ? View.VISIBLE : View.GONE);
    kind.setText(s(R.string.ingame_mods_filter, kindAt < 0 ? s(R.string.ingame_shop_tab_all) : s(KIND_NAMES[kindAt])) + " ▾");
    sort.setText(s(R.string.ingame_shop_sort) + ": " + s(ORDERS[by]) + " ▾");
    foot.setText(told.isEmpty() ? space : told);
    foot.setTextColor(told.isEmpty() ? CoreMenu.MUTED : GOLD);
    again.setVisibility(due ? View.VISIBLE : View.GONE);
  }

  private void fill() {
    marks();
    if (!read) return;
    View focus = getCurrentFocus();
    Object at = focus == null ? null : focus.getTag(R.id.mods_row);
    list.removeAllViews();
    List<ModList.Row> shown = ModList.pick(all, tab, kindAt < 0 ? "" : ShopCards.KINDS[kindAt], search.getText().toString(), by);
    for (ModList.Row r : shown) list.addView(card(r), below());
    empty.setText(all.isEmpty() ? R.string.ingame_mods_none : R.string.ingame_shop_none);
    empty.setVisibility(shown.isEmpty() ? View.VISIBLE : View.GONE);
    if (at != null) {  // the same button of the same mod keeps the focus
      View v = find(list, at);
      if (v != null) v.requestFocus(); else tabs[tab].requestFocus();
    }
  }

  private static View find(ViewGroup in, Object tag) {
    for (int i = 0; i < in.getChildCount(); i++) {
      View v = in.getChildAt(i);
      if (tag.equals(v.getTag(R.id.mods_row))) return v;
      if (v instanceof ViewGroup) { View f = find((ViewGroup) v, tag); if (f != null) return f; }
    }
    return null;
  }

  private void tab(int n) { tab = n; fill(); }

  // ---- a row ----

  private View card(ModList.Row r) {
    boolean active = r.active();
    LinearLayout v = row();
    v.setPadding(dp(8), dp(6), dp(8), dp(6));
    StateListDrawable back = new StateListDrawable();
    back.addState(new int[] {android.R.attr.state_focused}, ring(0xff211e15));
    back.addState(new int[] {android.R.attr.state_pressed}, shape(0xff211e15, GOLD, 8));
    back.addState(new int[0], shape(LINE, EDGE, 8));
    v.setBackground(back);
    v.setFocusable(true);
    v.setTag(R.id.mods_row, r.folder + "|row");
    v.setId(View.generateViewId());
    v.setOnClickListener(x -> { if (r.choices()) host.choose(r); else turn(r, !r.on); });

    FrameLayout frame = new FrameLayout(activity);
    frame.setBackground(shape(0xff0b0f11, EDGE, 6));
    frame.setPadding(dp(1), dp(1), dp(1), dp(1));
    TextView letters = text(r.songs > 0 && r.picture == null ? "♪" : ShopScreen.letters(r.name), 18, GOLD, true);
    letters.setGravity(Gravity.CENTER);
    frame.addView(letters, new FrameLayout.LayoutParams(-1, -1));
    {
      ImageView p = new ImageView(activity);
      p.setScaleType(ImageView.ScaleType.CENTER_CROP);
      p.setTag(key(r));
      p.setImageBitmap(pictures.get(key(r)));
      p.setAlpha(active ? 1f : .55f);
      if (pictures.get(key(r)) != null) letters.setVisibility(View.GONE);
      frame.addView(p, new FrameLayout.LayoutParams(-1, -1));
    }
    v.addView(frame, new LinearLayout.LayoutParams(dp(84), dp(48)));

    LinearLayout words = column();
    LinearLayout first = row();
    TextView name = text(r.name, 15, active ? CoreMenu.INK : CoreMenu.MUTED, true);
    name.setSingleLine(true);
    name.setEllipsize(TextUtils.TruncateAt.END);
    first.addView(name, new LinearLayout.LayoutParams(-2, -2));
    TextView state = text((active ? "● " : "○ ") + s(active ? R.string.ingame_on : R.string.ingame_off).toUpperCase(Locale.getDefault()), 9, active ? ON_INK : CoreMenu.MUTED, true);
    state.setPadding(dp(7), dp(1), dp(7), dp(1));
    state.setSingleLine(true);
    state.setBackground(active ? shape(ON_FILL, ON_EDGE, 9) : shape(0xff1d2326, 0xff3a4449, 9));
    first.addView(state, after(new LinearLayout.LayoutParams(-2, -2), 8));
    words.addView(first);
    TextView line = text(line(r), 11, CoreMenu.MUTED, false);
    line.setSingleLine(true);
    line.setEllipsize(TextUtils.TruncateAt.END);
    words.addView(line);
    LinearLayout.LayoutParams mid = new LinearLayout.LayoutParams(0, -2, 1);
    mid.setMargins(dp(12), 0, dp(10), 0);
    v.addView(words, mid);

    if (!r.weapons) {
      Switch turn = new Switch(activity);
      int[][] states = {new int[] {android.R.attr.state_checked}, new int[0]};
      turn.setThumbTintList(new ColorStateList(states, new int[] {0xfff6efdf, 0xff9aa5a9}));
      // (the theme's own track is three quarters transparent: on or off would hardly show)
      StateListDrawable track = new StateListDrawable();
      track.addState(states[0], track(GOLD));
      track.addState(states[1], track(0xff3a4449));
      turn.setTrackTintList(null);
      turn.setTrackDrawable(track);
      turn.setChecked(r.on);
      StateListDrawable d = new StateListDrawable();
      d.addState(new int[] {android.R.attr.state_focused}, ring(0));
      d.addState(new int[0], shape(0, 0, 6));
      turn.setBackground(d);
      turn.setPadding(dp(4), dp(4), dp(4), dp(4));
      turn.setContentDescription(r.name);
      turn.setTag(R.id.mods_row, r.folder + "|turn");
      turn.setId(View.generateViewId());
      turn.setOnCheckedChangeListener((b, on) -> turn(r, on));
      v.addView(turn, after(new LinearLayout.LayoutParams(-2, dp(36)), 0));
    }
    Button set = plain(r.choices() ? "⚙  " + s(R.string.ingame_mods_configure) : s(R.string.ingame_mods_details), 12, x -> { if (r.choices()) host.choose(r); else details(r); });
    set.setTag(R.id.mods_row, r.folder + "|set");
    v.addView(set, after(new LinearLayout.LayoutParams(-2, -2), 8));
    ImageButton bin = new ImageButton(activity);
    StateListDrawable d = new StateListDrawable();
    d.addState(new int[] {android.R.attr.state_focused}, ring(RED_FILL));
    d.addState(new int[] {android.R.attr.state_pressed}, shape(RED_EDGE, RED_INK, 6));
    d.addState(new int[0], shape(RED_FILL, RED_EDGE, 6));
    bin.setBackground(d);
    bin.setImageResource(R.drawable.ic_trash);
    bin.setScaleType(ImageView.ScaleType.CENTER_INSIDE);
    bin.setPadding(dp(6), dp(6), dp(6), dp(6));
    bin.setContentDescription(s(R.string.ingame_mod_remove_one, r.name));
    bin.setTag(R.id.mods_row, r.folder + "|bin");
    bin.setId(View.generateViewId());
    bin.setOnClickListener(x -> askRemove(r));
    v.addView(bin, after(new LinearLayout.LayoutParams(dp(36), dp(34)), 8));
    return v;
  }

  private String line(ModList.Row r) {
    List<String> out = new ArrayList<>();
    if (r.models > 1) out.add(s(R.string.ingame_mod_weapon_count, r.used, r.models));
    else if (r.songs > 0) out.add(s(R.string.ingame_mus_pack_songs, r.songs));
    if (r.version > 0) out.add("v" + r.version);
    for (int i = 0; i < ShopCards.KINDS.length; i++) if (ShopCards.KINDS[i].equals(r.kind)) out.add(s(KIND_NAMES[i]));
    out.add(ShopScreen.size(r.bytes));
    if (!r.author.isEmpty()) out.add(s(R.string.ingame_shop_by, r.author));
    return TextUtils.join("  ·  ", out);
  }

  // ---- what one does ----

  private void turn(ModList.Row r, boolean on) {
    if (r.on == on) return;
    String[] others = host.turn(r.folder, on);
    if (others != null) {
      r.on = on;
      due(others.length > 0 ? s(R.string.ingame_mods_others_off, TextUtils.join(", ", others)) : s(R.string.ingame_mods_changed));
    }
    refresh();
  }

  private void details(ModList.Row r) {
    String text = (r.about.isEmpty() ? "" : r.about + "\n\n") + line(r) + "\n" + r.folder;
    Immersive.show(new AlertDialog.Builder(activity).setTitle(r.name).setMessage(text).setPositiveButton(android.R.string.ok, null).create());
  }

  private void askRemove(ModList.Row r) {
    AlertDialog d = new AlertDialog.Builder(activity).setTitle(s(R.string.ingame_mod_remove_one, r.name))
        .setMessage(s(R.string.ingame_mod_remove_one_text, r.name)).setNegativeButton(R.string.ingame_cancel, null)
        .setPositiveButton(R.string.ingame_mod_delete, (x, w) -> { host.remove(r.folder); due(s(R.string.ingame_mods_changed)); refresh(); }).create();
    d.setOnShowListener(x -> d.getButton(AlertDialog.BUTTON_NEGATIVE).requestFocus());
    Immersive.show(d);
  }

  private void askRemoveAll() {
    if (all.isEmpty()) return;
    AlertDialog d = new AlertDialog.Builder(activity).setTitle(R.string.ingame_mods_remove).setMessage(R.string.ingame_mods_remove_text)
        .setNegativeButton(R.string.ingame_cancel, null).setPositiveButton(R.string.ingame_restart, (x, w) -> { dismiss(); host.removeAll(); }).create();
    d.setOnShowListener(x -> d.getButton(AlertDialog.BUTTON_NEGATIVE).requestFocus());
    Immersive.show(d);
  }

  private void askAdd() {
    String[] rows = {s(R.string.ingame_mod_add_zip), s(R.string.ingame_mod_add), s(R.string.ingame_mod_add_all)};
    Immersive.show(new AlertDialog.Builder(activity).setTitle(R.string.ingame_mods_add).setItems(rows, (d, i) -> host.add(i)).create());
  }

  private static final int[] KIND_NAMES = {R.string.ingame_shop_kind_character, R.string.ingame_shop_kind_weapon, R.string.ingame_shop_kind_play, R.string.ingame_shop_kind_sound};
  private static final int[] ORDERS = {R.string.ingame_shop_by_name, R.string.ingame_shop_by_date, R.string.ingame_mods_by_size};

  private void askKind() {
    String[] rows = new String[KIND_NAMES.length + 1];
    rows[0] = s(R.string.ingame_shop_tab_all);
    for (int i = 0; i < KIND_NAMES.length; i++) rows[i + 1] = s(KIND_NAMES[i]);
    Immersive.show(new AlertDialog.Builder(activity).setSingleChoiceItems(rows, kindAt + 1, (d, i) -> { kindAt = i - 1; d.dismiss(); fill(); }).create());
  }

  private void askSort() {
    String[] rows = new String[ORDERS.length];
    for (int i = 0; i < rows.length; i++) rows[i] = s(ORDERS[i]);
    Immersive.show(new AlertDialog.Builder(activity).setTitle(R.string.ingame_shop_sort)
        .setSingleChoiceItems(rows, by, (d, i) -> { by = i; d.dismiss(); fill(); }).create());
  }

  // ---- the look: darker than the other windows, gold for what leads on ----

  private GradientDrawable ring(int fill) {
    GradientDrawable d = new GradientDrawable();
    d.setColor(fill);
    d.setCornerRadius(dp(7));
    d.setStroke(dp(2), GOLD);
    return d;
  }
  private GradientDrawable track(int fill) { GradientDrawable d = shape(fill, fill, 10); d.setSize(dp(40), dp(20)); return d; }
  private Button plain(String label, int size, View.OnClickListener click) { return tinted(label, size, 0xff1b2225, 0xff39444a, CoreMenu.INK, click); }
  private Button golden(String label, int size, View.OnClickListener click) { return tinted(label, size, GOLD, 0xffe0bd7a, DARK, click); }
  private Button red(String label, int size, View.OnClickListener click) { return tinted(label, size, RED_FILL, RED_EDGE, RED_INK, click); }
  private Button tinted(String label, int size, int fill, int edge, int ink, View.OnClickListener click) {
    Button b = button(label, size, click);
    StateListDrawable d = new StateListDrawable();
    GradientDrawable focus = ring(fill);
    if (fill == GOLD) focus.setStroke(dp(2), 0xfffff4dc);
    d.addState(new int[] {android.R.attr.state_focused}, focus);
    d.addState(new int[] {android.R.attr.state_pressed}, shape(edge, GOLD, 7));
    d.addState(new int[0], shape(fill, edge, 7));
    b.setBackground(d);
    b.setTextColor(ink);
    b.setSingleLine(true);
    b.setPadding(dp(12), dp(4), dp(12), dp(4));
    return b;
  }
  private LinearLayout.LayoutParams after(LinearLayout.LayoutParams at, int gap) { at.setMarginStart(dp(gap)); return at; }
  private LinearLayout.LayoutParams below() { LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(-1, dp(62)); at.setMargins(0, 0, 0, dp(6)); return at; }
  private void rule(LinearLayout in, int above, int under) {
    View v = new View(activity);
    v.setBackgroundColor(EDGE);
    LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(-1, dp(1));
    at.setMargins(0, dp(above), 0, dp(under));
    in.addView(v, at);
  }

  // ---- the window ----

  @Override protected View first() { return tabs[tab]; }
  @Override protected void fitted(int w) {
    // (a narrow window: the tabs and the search matter more than what the lists already say)
    sort.setVisibility(w >= dp(700) ? View.VISIBLE : View.GONE);
  }
  @Override protected void shoulder(int step) { tab((tab + step + tabs.length) % tabs.length); tabs[tab].requestFocus(); }
}
