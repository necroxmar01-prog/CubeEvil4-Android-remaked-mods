package com.ast.re4decomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Dialog;
import android.content.res.ColorStateList;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.os.Handler;
import android.os.Looper;
import android.text.Editable;
import android.text.InputType;
import android.text.TextUtils;
import android.text.TextWatcher;
import android.util.LruCache;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.view.inputmethod.EditorInfo;
import android.widget.AbsListView;
import android.widget.BaseAdapter;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.GridView;
import android.widget.HorizontalScrollView;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.IOException;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * The mod library as one window in the app menu's look, over the game or the start screen (DevJunior, 26.12.2026, his picture):
 * tabs, a search, an order, cards two a row with a picture and a button, the free space below. It only shows; ModShop does.
 * With a controller: the sticks and the pad move, A opens a card, B goes back, L1 / R1 change the tab.
 */
final class ShopScreen extends Dialog {
  interface Host {
    void open(ShopCards.Card card);
    void get(ShopCards.Card card);
    void getAll(List<ShopCards.Card> cards);
    void refresh();
    void manage();
    /** The card's picture, off the main thread; null none. */
    byte[] picture(ShopCards.Card card) throws IOException;
    /** "Back to the game": null on the start screen. */
    Runnable game();
    void closed();
  }

  private static final int PANEL = 0xff191f1c, SURFACE = 0xff222a25, BORDER = 0xff414b41, GREEN = 0xff24412c, GREEN_INK = 0xffa9d6ac;

  private final Activity activity;
  private final Host host;
  private final Handler main = new Handler(Looper.getMainLooper());
  private final ExecutorService pictures = Executors.newFixedThreadPool(2);
  private final LruCache<String, Bitmap> cache = new LruCache<String, Bitmap>(8 << 20) {
    @Override protected int sizeOf(String key, Bitmap b) { return b.getByteCount(); }
  };
  private final Set<String> asked = new HashSet<>();
  private final Button[] tabs = new Button[ShopCards.TABS];
  private final Button sort, many, manage;
  private final EditText search;
  private final TextView foot, empty;
  private final GridView grid;
  private final Cards adapter = new Cards();

  private List<ShopCards.Card> all = new ArrayList<>(), shown = new ArrayList<>();
  private Map<String, Integer> have = new HashMap<>();
  private Set<String> popular = new HashSet<>();
  private int tab, by;
  private boolean gone;

  ShopScreen(Activity activity, String version, Host host) {
    super(activity);
    this.activity = activity;
    this.host = host;
    requestWindowFeature(android.view.Window.FEATURE_NO_TITLE);
    LinearLayout root = column();
    root.setPadding(dp(14), dp(8), dp(14), dp(6));
    root.setBackground(shape(PANEL, BORDER, 10));

    LinearLayout head = row();
    Button back = button(s(R.string.ingame_return), 15, v -> dismiss());
    head.addView(back);
    TextView title = text(s(R.string.ingame_shop_title), 18, CoreMenu.INK, true);
    title.setMaxLines(2);
    title.setEllipsize(TextUtils.TruncateAt.END);
    title.setPadding(dp(12), 0, dp(10), 0);
    head.addView(title, new LinearLayout.LayoutParams(0, -2, 1));
    if (version != null) head.addView(text("v" + version, 13, CoreMenu.MUTED, false));
    if (host.game() != null) {
      LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(-2, -2);
      at.setMarginStart(dp(12));
      head.addView(button(s(R.string.ingame_back), 15, v -> { Runnable go = host.game(); dismiss(); if (go != null) go.run(); }), at);
    }
    root.addView(head, new LinearLayout.LayoutParams(-1, -2));
    line(root, 6, 6);

    LinearLayout chips = row();
    int[] names = {R.string.ingame_shop_tab_all, R.string.ingame_shop_kind_character, R.string.ingame_shop_kind_weapon,
        R.string.ingame_shop_kind_play, R.string.ingame_shop_kind_sound, R.string.ingame_shop_tab_mine};
    for (int i = 0; i < tabs.length; i++) {
      final int n = i;
      tabs[i] = button(s(names[i]), 13, v -> tab(n));
      round(tabs[i], 17);
      LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(-2, -2);
      at.setMarginEnd(dp(6));
      chips.addView(tabs[i], at);
    }
    HorizontalScrollView side = new HorizontalScrollView(activity);
    side.setHorizontalScrollBarEnabled(false);
    side.addView(chips);
    root.addView(side, new LinearLayout.LayoutParams(-1, -2));

    LinearLayout find = row();
    search = new EditText(activity);
    search.setHint("🔍  " + s(R.string.ingame_shop_search));
    search.setSingleLine(true);
    search.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
    search.setImeOptions(EditorInfo.IME_ACTION_SEARCH | EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_FLAG_NO_FULLSCREEN);
    search.setTextSize(14);
    search.setTextColor(CoreMenu.INK);
    search.setHintTextColor(CoreMenu.MUTED);
    search.setPadding(dp(12), dp(4), dp(12), dp(4));
    search.setMinHeight(dp(34));
    look(search, 6);
    search.addTextChangedListener(new TextWatcher() {
      @Override public void beforeTextChanged(CharSequence c, int a, int b, int d) { }
      @Override public void onTextChanged(CharSequence c, int a, int b, int d) { }
      @Override public void afterTextChanged(Editable e) { filter(true); }
    });
    find.addView(search, new LinearLayout.LayoutParams(0, -2, 1));
    sort = button("", 13, v -> askSort());
    LinearLayout.LayoutParams right = new LinearLayout.LayoutParams(-2, -2);
    right.setMarginStart(dp(10));
    find.addView(sort, right);
    LinearLayout.LayoutParams findAt = new LinearLayout.LayoutParams(-1, -2);
    findAt.setMargins(0, dp(6), 0, dp(6));
    root.addView(find, findAt);

    FrameLayout middle = new FrameLayout(activity);
    grid = new GridView(activity);
    grid.setNumColumns(2);
    grid.setHorizontalSpacing(dp(10));
    grid.setVerticalSpacing(dp(8));
    grid.setStretchMode(GridView.STRETCH_COLUMN_WIDTH);
    GradientDrawable ring = new GradientDrawable();
    ring.setColor(0);
    ring.setCornerRadius(dp(6));
    ring.setStroke(dp(FocusLook.EDGE_DP), FocusLook.EDGE);
    grid.setSelector(ring);
    grid.setDrawSelectorOnTop(true);
    grid.setAdapter(adapter);
    grid.setOnItemClickListener((p, v, i, id) -> host.open(shown.get(i)));
    grid.setId(View.generateViewId());
    middle.addView(grid, new FrameLayout.LayoutParams(-1, -1));
    empty = text("", 16, CoreMenu.MUTED, false);
    empty.setGravity(Gravity.CENTER);
    middle.addView(empty, new FrameLayout.LayoutParams(-1, -1));
    root.addView(middle, new LinearLayout.LayoutParams(-1, 0, 1));

    line(root, 4, 4);
    LinearLayout bottom = row();
    foot = text("", 13, CoreMenu.MUTED, false);
    foot.setMaxLines(2);
    bottom.addView(foot, new LinearLayout.LayoutParams(0, -2, 1));
    many = button("", 13, v -> host.getAll(todo()));
    manage = button(s(R.string.ingame_shop_manage), 13, v -> host.manage());
    for (Button b : new Button[] {many, manage, button("⟳ " + s(R.string.ingame_shop_refresh), 13, v -> host.refresh())}) {
      LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(-2, -2);
      at.setMarginStart(dp(8));
      bottom.addView(b, at);
    }
    root.addView(bottom, new LinearLayout.LayoutParams(-1, -2));
    setContentView(root);
    setCanceledOnTouchOutside(false);
    setOnDismissListener(d -> { gone = true; pictures.shutdownNow(); main.removeCallbacksAndMessages(null); host.closed(); });
    tab(ShopCards.ALL);
  }

  // ---- what it shows ----

  void show(List<ShopCards.Card> cards, Map<String, Integer> have, boolean owner, long free) {
    all = cards;
    this.have = have;
    popular = ShopCards.popular(cards);
    asked.clear();
    int here = 0;
    for (ShopCards.Card c : cards) if (have.containsKey(c.id)) here++;
    foot.setText(s(R.string.ingame_shop_foot, String.format(Locale.getDefault(), "%.1f GB", free / 1073741824.0), here));
    manage.setVisibility(owner ? View.VISIBLE : View.GONE);
    List<ShopCards.Card> todo = todo();
    many.setVisibility(todo.isEmpty() ? View.GONE : View.VISIBLE);
    many.setText(todo.isEmpty() ? "" : ShopCards.isUpdate(todo.get(0), have) ? s(R.string.ingame_shop_updates, todo.size()) : s(R.string.ingame_shop_all));
    filter(false);
    if (!isShowing()) Immersive.show(this);
  }

  /** The updates, or without any what is not here yet. */
  private List<ShopCards.Card> todo() {
    List<ShopCards.Card> updates = new ArrayList<>(), missing = new ArrayList<>();
    for (ShopCards.Card c : all) if (ShopCards.isUpdate(c, have)) updates.add(c); else if (!have.containsKey(c.id)) missing.add(c);
    return updates.isEmpty() ? missing : updates;
  }

  private void tab(int n) {
    tab = n;
    for (int i = 0; i < tabs.length; i++) tabs[i].setSelected(i == n);
    filter(true);
  }

  private static final int[] ORDERS = {R.string.ingame_shop_by_downloads, R.string.ingame_shop_by_date, R.string.ingame_shop_by_name, R.string.ingame_shop_by_size};
  private void askSort() {
    String[] rows = new String[ORDERS.length];
    for (int i = 0; i < rows.length; i++) rows[i] = s(ORDERS[i]);
    Immersive.show(new AlertDialog.Builder(activity).setTitle(R.string.ingame_shop_sort)
        .setSingleChoiceItems(rows, by, (d, i) -> { by = i; d.dismiss(); filter(true); }).create());
  }

  private void filter(boolean top) {
    sort.setText(s(R.string.ingame_shop_sort) + ": " + s(ORDERS[by]) + " ▾");
    shown = ShopCards.pick(all, tab, search.getText().toString(), by, have);
    adapter.notifyDataSetChanged();
    if (top && !shown.isEmpty()) grid.setSelection(0);
    empty.setText(all.isEmpty() ? R.string.ingame_shop_empty : R.string.ingame_shop_none);
    empty.setVisibility(shown.isEmpty() ? View.VISIBLE : View.GONE);
  }

  private static final class Row {
    ImageView picture;
    TextView letters, name, line, about, badge;
    Button get;
    ShopCards.Card card;
  }

  private final class Cards extends BaseAdapter {
    @Override public int getCount() { return shown.size(); }
    @Override public Object getItem(int i) { return shown.get(i); }
    @Override public long getItemId(int i) { return i; }

    @Override public View getView(int i, View old, ViewGroup parent) {
      View v = old == null ? card() : old;
      Row r = (Row) v.getTag();
      ShopCards.Card c = r.card = shown.get(i);
      r.name.setText(c.name);
      String line = size(c.size) + " · v" + c.version;
      r.line.setText(c.author.isEmpty() ? line : s(R.string.ingame_shop_by, c.author) + " · " + line);
      r.about.setText(c.about);
      r.about.setVisibility(c.about.isEmpty() ? View.GONE : View.VISIBLE);
      r.badge.setVisibility(popular.contains(c.id) ? View.VISIBLE : View.GONE);
      r.about.setMaxLines(popular.contains(c.id) ? 1 : 2);
      Integer here = have.get(c.id);
      r.get.setText(here == null ? s(R.string.ingame_shop_download) + "\n" + size(c.size)
          : here < c.version ? s(R.string.ingame_update) + "\nv" + here + " → v" + c.version : "✓ " + s(R.string.ingame_shop_here));
      r.get.setEnabled(here == null || here < c.version);
      r.letters.setText(letters(c.name));
      Bitmap b = c.picture.isEmpty() ? null : cache.get(c.picture);
      r.picture.setImageBitmap(b);
      r.letters.setVisibility(b == null ? View.VISIBLE : View.GONE);
      if (b == null && !c.picture.isEmpty()) load(c);
      v.setContentDescription(c.name + ", v" + c.version + ", " + size(c.size));
      return v;
    }

    private View card() {
      Row r = new Row();
      LinearLayout v = row();
      v.setPadding(dp(8), dp(6), dp(8), dp(6));
      v.setBackground(shape(SURFACE, BORDER, 6));
      v.setLayoutParams(new AbsListView.LayoutParams(-1, dp(88)));
      FrameLayout frame = new FrameLayout(activity);
      frame.setBackground(shape(0xff121614, BORDER, 6));
      frame.setPadding(dp(1), dp(1), dp(1), dp(1));
      r.letters = text("", 24, CoreMenu.GOLD, true);
      r.letters.setGravity(Gravity.CENTER);
      frame.addView(r.letters, new FrameLayout.LayoutParams(-1, -1));
      r.picture = new ImageView(activity);
      r.picture.setScaleType(ImageView.ScaleType.CENTER_CROP);
      frame.addView(r.picture, new FrameLayout.LayoutParams(-1, -1));
      v.addView(frame, new LinearLayout.LayoutParams(dp(74), dp(74)));
      LinearLayout col = column();
      r.name = text("", 14, CoreMenu.INK, true);
      r.name.setMaxLines(2);
      r.name.setEllipsize(TextUtils.TruncateAt.END);
      r.line = text("", 11, CoreMenu.MUTED, false);
      r.line.setSingleLine(true);
      r.line.setEllipsize(TextUtils.TruncateAt.END);
      r.about = text("", 12, 0xffd0d4c8, false);
      r.about.setEllipsize(TextUtils.TruncateAt.END);
      r.badge = text(s(R.string.ingame_shop_popular), 10, GREEN_INK, false);
      r.badge.setPadding(dp(8), dp(1), dp(8), dp(1));
      r.badge.setBackground(shape(GREEN, GREEN, 9));
      col.addView(r.name); col.addView(r.line); col.addView(r.about);
      col.addView(r.badge, new LinearLayout.LayoutParams(-2, -2));
      LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(0, -2, 1);
      at.setMargins(dp(10), 0, dp(8), 0);
      v.addView(col, at);
      r.get = button("", 13, b -> host.get(r.card));
      r.get.setFocusable(false);  // (the controller's A opens the card, which has the same button)
      r.get.setMaxLines(2);
      r.get.setPadding(dp(8), dp(4), dp(8), dp(4));
      StateListDrawable look = new StateListDrawable();
      look.addState(new int[] {-android.R.attr.state_enabled}, shape(SURFACE, BORDER, 6));
      look.addState(new int[] {android.R.attr.state_pressed}, shape(FocusLook.FILL, CoreMenu.GOLD, 6));
      look.addState(new int[0], shape(CoreMenu.ACTIVE, 0xff6d6843, 6));
      r.get.setBackground(look);
      v.addView(r.get, new LinearLayout.LayoutParams(dp(104), -2));
      v.setTag(r);
      return v;
    }
  }

  private void load(ShopCards.Card c) {
    if (gone || !asked.add(c.picture)) return;
    pictures.execute(() -> {
      Bitmap b = null;
      try {
        byte[] data = host.picture(c);
        if (data != null) b = BitmapFactory.decodeByteArray(data, 0, data.length);
      } catch (IOException | RuntimeException e) {
        android.util.Log.w("RE4Shop", "shop: no picture of " + c.id + ": " + e);
      }
      final Bitmap got = b;
      if (got != null) main.post(() -> { if (!gone) { cache.put(c.picture, got); adapter.notifyDataSetChanged(); } });
    });
  }

  /** "Leon RPD Clasico" to "LR": in place of a picture. */
  static String letters(String name) {
    StringBuilder b = new StringBuilder();
    for (String w : name.trim().split("[\\s_-]+")) if (!w.isEmpty() && b.codePointCount(0, b.length()) < 2) b.appendCodePoint(Character.toUpperCase(w.codePointAt(0)));
    return b.toString();
  }

  // ---- the window ----

  @Override protected void onStart() {
    super.onStart();
    if (getWindow() == null) return;
    getWindow().setBackgroundDrawableResource(android.R.color.transparent);
    getWindow().addFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND);
    getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_HIDDEN | WindowManager.LayoutParams.SOFT_INPUT_ADJUST_NOTHING);
    WindowManager.LayoutParams a = getWindow().getAttributes();
    a.dimAmount = .72f;
    a.alpha = .96f;
    getWindow().setAttributes(a);
    fit();
    activity.getWindow().getDecorView().addOnLayoutChangeListener(window);
    tabs[tab].requestFocus();
  }
  @Override protected void onStop() {
    activity.getWindow().getDecorView().removeOnLayoutChangeListener(window);
    super.onStop();
  }
  private final View.OnLayoutChangeListener window = (v, l, t, r, b, ol, ot, or, ob) -> {
    if (r - l != or - ol || b - t != ob - ot) main.post(this::fit);
  };
  private void fit() {
    if (gone || getWindow() == null) return;
    View decor = activity.getWindow().getDecorView();
    android.util.DisplayMetrics m = activity.getResources().getDisplayMetrics();
    int w = decor.getWidth() > 0 ? decor.getWidth() : m.widthPixels, h = decor.getHeight() > 0 ? decor.getHeight() : m.heightPixels;
    int[] cut = Cutout.safe(decor);
    w = Math.min(dp(1100), Math.round((w - cut[0] - cut[2]) * .97f));
    h = Math.min(dp(760), Math.round((h - cut[1] - cut[3]) * .96f));
    getWindow().setLayout(w, h);
    grid.setNumColumns(w >= dp(640) ? 2 : 1);
  }

  @Override public boolean dispatchKeyEvent(KeyEvent e) {
    int key = e.getKeyCode();
    boolean down = e.getAction() == KeyEvent.ACTION_DOWN && e.getRepeatCount() == 0;
    if (key == KeyEvent.KEYCODE_BUTTON_B || key == KeyEvent.KEYCODE_BACK || key == KeyEvent.KEYCODE_ESCAPE) {
      if (down) dismiss();
      return true;
    }
    if (key == KeyEvent.KEYCODE_BUTTON_L1 || key == KeyEvent.KEYCODE_BUTTON_R1) {
      if (down) {
        tab((tab + (key == KeyEvent.KEYCODE_BUTTON_R1 ? 1 : tabs.length - 1)) % tabs.length);
        tabs[tab].requestFocus();
      }
      return true;
    }
    if (key == KeyEvent.KEYCODE_BUTTON_A) return super.dispatchKeyEvent(new KeyEvent(e.getDownTime(), e.getEventTime(), e.getAction(),
        KeyEvent.KEYCODE_DPAD_CENTER, e.getRepeatCount()));
    return super.dispatchKeyEvent(e);
  }

  // ---- the look ----

  private String s(int id, Object... with) { return activity.getString(id, with); }
  private int dp(int n) { return Math.round(n * activity.getResources().getDisplayMetrics().density); }
  static String size(long n) { return n < 1 << 20 ? Math.max(1, n >> 10) + " KB" : String.format(Locale.getDefault(), n < 10 << 20 ? "%.1f MB" : "%.0f MB", n / 1048576.0); }
  private LinearLayout column() { LinearLayout v = new LinearLayout(activity); v.setOrientation(LinearLayout.VERTICAL); return v; }
  private LinearLayout row() { LinearLayout v = new LinearLayout(activity); v.setBaselineAligned(false); v.setGravity(Gravity.CENTER_VERTICAL); return v; }
  private TextView text(String label, int size, int colour, boolean bold) {
    TextView v = new TextView(activity);
    v.setText(label);
    v.setTextSize(size);
    v.setTextColor(colour);
    if (bold) v.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
    return v;
  }
  private GradientDrawable shape(int fill, int stroke, int radius) {
    GradientDrawable d = new GradientDrawable();
    d.setColor(fill);
    d.setCornerRadius(dp(radius));
    d.setStroke(dp(1), stroke);
    return d;
  }
  private void look(View v, int radius) {
    StateListDrawable d = new StateListDrawable();
    GradientDrawable focus = FocusLook.focused(activity);
    focus.setCornerRadius(dp(radius));
    d.addState(new int[] {android.R.attr.state_focused}, v instanceof EditText ? shape(0xff2a332d, FocusLook.EDGE, radius) : focus);
    d.addState(new int[] {android.R.attr.state_pressed}, shape(CoreMenu.ACTIVE, CoreMenu.GOLD, radius));
    d.addState(new int[] {android.R.attr.state_selected}, shape(CoreMenu.ACTIVE, CoreMenu.GOLD, radius));
    d.addState(new int[0], shape(SURFACE, BORDER, radius));
    v.setBackground(d);
  }
  private void round(Button b, int radius) { look(b, radius); b.setPadding(dp(14), dp(4), dp(14), dp(4)); }
  private Button button(String label, int size, View.OnClickListener click) {
    Button b = new Button(activity);
    look(b, 6);
    b.setText(label);
    b.setAllCaps(false);
    b.setTextSize(size);
    b.setTextColor(new ColorStateList(new int[][] {new int[] {-android.R.attr.state_enabled}, new int[] {android.R.attr.state_selected}, new int[0]},
        new int[] {CoreMenu.MUTED, CoreMenu.GOLD, CoreMenu.INK}));
    b.setPadding(dp(12), dp(4), dp(12), dp(4));
    b.setMinHeight(dp(34)); b.setMinimumHeight(dp(34));
    b.setMinWidth(0); b.setMinimumWidth(0);
    b.setStateListAnimator(null);
    b.setId(View.generateViewId());
    b.setOnClickListener(click);
    return b;
  }
  private void line(LinearLayout parent, int above, int below) {
    View v = new View(activity);
    v.setBackgroundColor(BORDER);
    LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(-1, dp(1));
    at.setMargins(0, dp(above), 0, dp(below));
    parent.addView(v, at);
  }
}
