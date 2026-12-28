package com.ast.re4decomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.text.Editable;
import android.text.InputType;
import android.text.TextUtils;
import android.text.TextWatcher;
import android.util.LruCache;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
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
 * With a controller: the sticks and the pad move, A opens a card's page (ShopPage), B goes back, L1 / R1 change the tab or the
 * page's picture. A download shows in the button itself and in the line below; nothing opens over the window for it.
 */
final class ShopScreen extends AppWindow {
  interface Host {
    /** The download that runs: stopped. */
    void stop();
    void remove(ShopCards.Card card);
    void edit(ShopCards.Card card);
    void addPicture(ShopCards.Card card);
    void dropPicture(ShopCards.Card card, int place);
    /** The game anew, so that what came or went counts. */
    void restart();
    void get(ShopCards.Card card);
    void getAll(List<ShopCards.Card> cards);
    void refresh();
    void manage();
    /** The title held for three seconds: the owner's key (an open library asks nobody anything, so there is no other place). */
    void owner();
    /** A picture of the card, off the main thread; `place` as in ShopCards.places. */
    byte[] picture(ShopCards.Card card, int place) throws IOException;
    /** "Back to the game": null on the start screen. */
    Runnable game();
    void closed();
  }

  private final Host host;
  private final ExecutorService pictures = Executors.newFixedThreadPool(2);
  private final LruCache<String, Bitmap> cache = new LruCache<String, Bitmap>(24 << 20) {
    @Override protected int sizeOf(String key, Bitmap b) { return b.getByteCount(); }
  };
  private final Set<String> asked = new HashSet<>();
  private final Button[] tabs = new Button[ShopCards.TABS];
  private final Button sort, many, manage, again;
  private final EditText search;
  private final TextView foot, empty;
  private final GridView grid;
  private final Cards adapter = new Cards();

  private List<ShopCards.Card> all = new ArrayList<>(), shown = new ArrayList<>();
  private Map<String, Integer> have = new HashMap<>();
  private Set<String> popular = new HashSet<>();
  private int tab, by;
  private final HorizontalScrollView side;
  private final LinearLayout find;
  private final ShopPage page;
  private boolean owner;
  // what goes on: the mod being loaded ("" none), its part of a thousand (-1 not known), the line for all of it
  private String loading = "", told = "", free = "";
  private int part;
  private boolean restartDue;

  ShopScreen(Activity activity, String version, Host host) {
    super(activity);
    this.host = host;
    LinearLayout root = column();
    root.setPadding(dp(14), dp(8), dp(14), dp(6));
    root.setBackground(shape(PANEL, BORDER, 10));

    LinearLayout head = row();
    Button back = button(s(R.string.ingame_return), 15, v -> { if (!back()) dismiss(); });
    head.addView(back);
    TextView title = text(s(R.string.ingame_shop_title), 18, CoreMenu.INK, true);
    title.setMaxLines(2);
    title.setEllipsize(TextUtils.TruncateAt.END);
    title.setPadding(dp(12), 0, dp(10), 0);
    final Runnable key = () -> { if (title.isAttachedToWindow()) host.owner(); };
    title.setOnTouchListener((v, e) -> {
      int what = e.getActionMasked();
      if (what == android.view.MotionEvent.ACTION_DOWN) main.postDelayed(key, ModShop.HOLD_MS);
      if (what == android.view.MotionEvent.ACTION_UP || what == android.view.MotionEvent.ACTION_CANCEL) main.removeCallbacks(key);
      return true;
    });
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
    side = new HorizontalScrollView(activity);
    side.setHorizontalScrollBarEnabled(false);
    side.addView(chips);
    root.addView(side, new LinearLayout.LayoutParams(-1, -2));

    find = row();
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
    grid.setOnItemClickListener((p, v, i, id) -> open(shown.get(i)));
    grid.setId(View.generateViewId());
    middle.addView(grid, new FrameLayout.LayoutParams(-1, -1));
    empty = text("", 16, CoreMenu.MUTED, false);
    empty.setGravity(Gravity.CENTER);
    middle.addView(empty, new FrameLayout.LayoutParams(-1, -1));
    page = new ShopPage(this, host);
    page.root.setVisibility(View.GONE);
    middle.addView(page.root, new FrameLayout.LayoutParams(-1, -1));
    root.addView(middle, new LinearLayout.LayoutParams(-1, 0, 1));

    line(root, 4, 4);
    LinearLayout bottom = row();
    foot = text("", 13, CoreMenu.MUTED, false);
    foot.setMaxLines(2);
    foot.setEllipsize(TextUtils.TruncateAt.END);
    foot.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
    again = button(s(R.string.ingame_restart), 13, v -> host.restart());
    again.setVisibility(View.GONE);
    bottom.addView(foot, new LinearLayout.LayoutParams(0, -2, 1));
    many = button("", 13, v -> host.getAll(todo()));
    manage = button(s(R.string.ingame_shop_manage), 13, v -> host.manage());
    for (Button b : new Button[] {again, many, manage, button("⟳ " + s(R.string.ingame_shop_refresh), 13, v -> { if (!busy()) host.refresh(); })}) {
      LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(-2, -2);
      at.setMarginStart(dp(8));
      bottom.addView(b, at);
    }
    root.addView(bottom, new LinearLayout.LayoutParams(-1, -2));
    setContentView(root);
    setOnDismissListener(d -> { gone = true; pictures.shutdownNow(); main.removeCallbacksAndMessages(null); host.closed(); });
    tab(ShopCards.ALL);
  }

  // ---- what it shows ----

  void show(List<ShopCards.Card> cards, Map<String, Integer> have, boolean owner, long free) {
    all = cards;
    this.have = have;
    this.owner = owner;
    popular = ShopCards.popular(cards);
    asked.clear();
    ShopCards.Card open = page.card();
    int here = 0;
    for (ShopCards.Card c : cards) if (have.containsKey(c.id)) here++;
    this.free = s(R.string.ingame_shop_foot, String.format(Locale.getDefault(), "%.1f GB", free / 1073741824.0), here);
    manage.setVisibility(owner ? View.VISIBLE : View.GONE);
    List<ShopCards.Card> todo = todo();
    many.setVisibility(todo.isEmpty() ? View.GONE : View.VISIBLE);
    many.setText(todo.isEmpty() ? "" : ShopCards.isUpdate(todo.get(0), have) ? s(R.string.ingame_shop_updates, todo.size()) : s(R.string.ingame_shop_all));
    filter(false);
    if (page.root.getVisibility() == View.VISIBLE && open != null) {
      ShopCards.Card now = null;
      for (ShopCards.Card c : cards) if (c.id.equals(open.id)) now = c;
      if (now == null) closePage(); else page.show(now, have.get(now.id), owner);
    }
    works();
    if (!isShowing()) Immersive.show(this);
  }

  // ---- a mod's page ----

  void open(ShopCards.Card c) {
    if (loading.isEmpty() && !restartDue) told = "";
    page.show(c, have.get(c.id), owner);
    paged(true);
    works();
    (page.get.isEnabled() ? page.get : page.list).requestFocus();
  }

  void closePage() {
    if (page.root.getVisibility() != View.VISIBLE) return;
    paged(false);
    works();
    int i = shown.indexOf(page.card());
    grid.requestFocus();
    if (i >= 0) grid.setSelection(i);
  }

  private void paged(boolean on) {
    page.root.setVisibility(on ? View.VISIBLE : View.GONE);
    for (View v : new View[] {side, find, grid}) v.setVisibility(on ? View.GONE : View.VISIBLE);
    empty.setVisibility(!on && shown.isEmpty() ? View.VISIBLE : View.GONE);
  }

  // ---- what goes on ----

  /** `id` is being loaded, `thousandth` of it (-1 not known); `line` says it for all. */
  void loading(String id, int thousandth, String line) {
    loading = id;
    part = thousandth;
    told = line;
    works();
  }

  /** What came of it ("" nothing to say); `restart` it counts from the next start. */
  void tell(String text, boolean restart) {
    loading = "";
    told = text;
    restartDue |= restart;
    works();
  }

  /** Something counts from the next start, from before this window too. */
  void due() { restartDue = true; works(); }

  private void works() {
    boolean paged = page.root.getVisibility() == View.VISIBLE;
    foot.setText(told.isEmpty() || paged ? free : told);
    foot.setTextColor(told.isEmpty() || paged ? CoreMenu.MUTED : CoreMenu.GOLD);
    again.setVisibility(restartDue && !paged ? View.VISIBLE : View.GONE);
    many.setEnabled(!busy());
    manage.setEnabled(!busy());
    if (paged) page.work(have.get(page.card().id));
    // (only the buttons: a list drawn anew ten times a second would jump under the finger)
    for (int i = 0; i < grid.getChildCount(); i++) {
      Row r = (Row) grid.getChildAt(i).getTag();
      if (r != null && r.card != null) buttonOf(r);
    }
  }

  boolean busy() { return !loading.isEmpty(); }
  boolean restartDue() { return restartDue; }
  String said() { return told; }

  /** On the button: load, bring up to date, how far it is, here already. */
  String label(ShopCards.Card c, boolean wide) {
    String gap = wide ? "  " : "\n";
    if (loading.equals(c.id)) return (part < 0 ? "…" : part / 10 + " %") + gap + "✕ " + s(R.string.ingame_cancel);
    Integer here = have.get(c.id);
    return here == null ? (wide ? "⬇  " : "") + s(R.string.ingame_shop_download) + gap + (wide ? "(" + size(c.size) + ")" : size(c.size))
        : here < c.version ? s(R.string.ingame_update) + gap + (here > 0 ? "v" + here + " " : "") + "→ v" + c.version : "✓ " + s(R.string.ingame_shop_here);
  }

  boolean pressable(ShopCards.Card c) {
    if (busy()) return loading.equals(c.id);
    Integer here = have.get(c.id);
    return here == null || here < c.version;
  }

  void press(ShopCards.Card c) {
    if (!pressable(c)) return;
    if (loading.equals(c.id)) host.stop(); else host.get(c);
  }

  private void buttonOf(Row r) {
    r.get.setText(label(r.card, false));
    r.get.setEnabled(pressable(r.card));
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
    empty.setVisibility(shown.isEmpty() && page.root.getVisibility() != View.VISIBLE ? View.VISIBLE : View.GONE);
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
      buttonOf(r);
      r.letters.setText(letters(c.name));
      Bitmap b = bitmap(c, 0);
      r.picture.setImageBitmap(b);
      r.letters.setVisibility(b == null ? View.VISIBLE : View.GONE);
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
      r.get = button("", 13, b -> press(r.card));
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

  /** The picture if it is here; else null, and it is fetched and shown once it came. */
  Bitmap bitmap(ShopCards.Card c, int place) {
    String name = ShopCards.picture(c, place);
    if (name.isEmpty()) return null;
    Bitmap b = cache.get(name);
    if (b == null) load(c, place, name);
    return b;
  }

  private void load(ShopCards.Card c, int place, String name) {
    if (gone || !asked.add(name)) return;
    pictures.execute(() -> {
      Bitmap b = null;
      try {
        byte[] data = host.picture(c, place);
        BitmapFactory.Options o = new BitmapFactory.Options();
        o.inPreferredConfig = Bitmap.Config.RGB_565;  // (JPEGs: half the memory)
        if (data != null) b = BitmapFactory.decodeByteArray(data, 0, data.length, o);
      } catch (IOException | RuntimeException e) {
        android.util.Log.w("RE4Shop", "shop: no picture of " + c.id + ": " + e);
      }
      final Bitmap got = b;
      if (got != null) main.post(() -> { if (!gone) { cache.put(name, got); asked.remove(name); adapter.notifyDataSetChanged(); page.pictures(); } });
    });
  }

  /** "Leon RPD Clasico" to "LR": in place of a picture. */
  static String letters(String name) {
    StringBuilder b = new StringBuilder();
    for (String w : name.trim().split("[\\s_-]+")) if (!w.isEmpty() && b.codePointCount(0, b.length()) < 2) b.appendCodePoint(Character.toUpperCase(w.codePointAt(0)));
    return b.toString();
  }

  static String size(long n) { return n < 1 << 20 ? Math.max(1, n >> 10) + " KB" : String.format(Locale.getDefault(), n < 10 << 20 ? "%.1f MB" : "%.0f MB", n / 1048576.0); }

  // ---- the window ----

  @Override protected boolean back() {
    if (page.root.getVisibility() != View.VISIBLE) return false;
    closePage();
    return true;
  }
  @Override protected View first() { return tabs[tab]; }
  @Override protected void fitted(int w) { grid.setNumColumns(w >= dp(640) ? 2 : 1); page.fitted(w >= dp(600)); }
  @Override protected void shoulder(int step) {
    if (page.root.getVisibility() == View.VISIBLE) { page.turn(step); return; }
    tab((tab + step + tabs.length) % tabs.length);
    tabs[tab].requestFocus();
  }
}
