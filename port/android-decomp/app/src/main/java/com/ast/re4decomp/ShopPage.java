package com.ast.re4decomp;

import android.graphics.Bitmap;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.LayerDrawable;
import android.graphics.drawable.StateListDrawable;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.util.ArrayList;
import java.util.Date;
import java.util.List;

/**
 * One mod's page inside the library's window (DevJunior, 26.12.2026, his picture: "una interfaz para cada mod, su descripción e
 * imágen"): its pictures on the left, what it is and its button on the right. The button downloads at once and shows how far it
 * is, no question and no box over the window. The owner's phone edits the text and the pictures here. Nothing is said that the
 * owner did not write.
 */
final class ShopPage {
  private final ShopScreen w;
  private final ShopScreen.Host host;
  final LinearLayout root;
  private final LinearLayout left, right, thumbs;
  private final ImageView picture;
  private final TextView letters, kind, title, line, state, said, story;
  final Button list, get;
  private final Button remove, edit, restart;
  private ShopCards.Card card;
  private boolean owner;
  private List<Integer> places = new ArrayList<>();
  private int at;

  ShopPage(ShopScreen window, ShopScreen.Host host) {
    w = window;
    this.host = host;
    root = w.row();
    root.setGravity(Gravity.TOP);
    left = w.column();
    list = w.button("←  " + w.s(R.string.ingame_shop_page_back), 13, v -> w.closePage());
    left.addView(list, new LinearLayout.LayoutParams(-2, -2));
    FrameLayout frame = new FrameLayout(w.getContext());
    frame.setBackground(w.shape(0xff121614, AppWindow.BORDER, 6));
    frame.setPadding(w.dp(1), w.dp(1), w.dp(1), w.dp(1));
    letters = w.text("", 44, CoreMenu.GOLD, true);
    letters.setGravity(Gravity.CENTER);
    frame.addView(letters, new FrameLayout.LayoutParams(-1, -1));
    picture = new ImageView(w.getContext());
    picture.setScaleType(ImageView.ScaleType.FIT_CENTER);
    frame.addView(picture, new FrameLayout.LayoutParams(-1, -1));
    LinearLayout.LayoutParams big = new LinearLayout.LayoutParams(-1, 0, 1);
    big.setMargins(0, w.dp(6), 0, w.dp(6));
    left.addView(frame, big);
    thumbs = w.row();
    left.addView(thumbs, new LinearLayout.LayoutParams(-1, -2));
    kind = w.text("", 12, CoreMenu.MUTED, false);
    kind.setPadding(w.dp(10), w.dp(3), w.dp(10), w.dp(3));
    kind.setBackground(w.shape(AppWindow.SURFACE, AppWindow.BORDER, 6));
    LinearLayout.LayoutParams kindAt = new LinearLayout.LayoutParams(-2, -2);
    kindAt.topMargin = w.dp(6);
    left.addView(kind, kindAt);

    right = w.column();
    title = w.text("", 20, CoreMenu.GOLD, true);
    line = w.text("", 12, CoreMenu.MUTED, false);
    right.addView(title);
    right.addView(line);
    LinearLayout act = w.row();
    get = w.button("", 15, v -> w.press(card));
    StateListDrawable look = new StateListDrawable();
    GradientDrawable focus = new GradientDrawable();
    focus.setColor(0);
    focus.setCornerRadius(w.dp(6));
    focus.setStroke(w.dp(FocusLook.EDGE_DP), FocusLook.EDGE);
    look.addState(new int[] {-android.R.attr.state_enabled}, w.shape(AppWindow.SURFACE, AppWindow.BORDER, 6));
    look.addState(new int[] {android.R.attr.state_focused}, new LayerDrawable(new android.graphics.drawable.Drawable[] {w.shape(CoreMenu.ACTIVE, CoreMenu.GOLD, 6), focus}));
    look.addState(new int[] {android.R.attr.state_pressed}, w.shape(FocusLook.FILL, CoreMenu.GOLD, 6));
    look.addState(new int[0], w.shape(CoreMenu.ACTIVE, CoreMenu.GOLD, 6));
    get.setBackground(look);
    act.addView(get);
    restart = w.button(w.s(R.string.ingame_restart), 13, v -> host.restart());
    remove = w.button(w.s(R.string.ingame_shop_remove), 13, v -> host.remove(card));
    edit = w.button(w.s(R.string.ingame_shop_edit), 13, v -> host.edit(card));
    for (Button b : new Button[] {restart, remove, edit}) {
      LinearLayout.LayoutParams on = new LinearLayout.LayoutParams(-2, -2);
      on.setMarginStart(w.dp(8));
      act.addView(b, on);
    }
    state = w.text("", 13, CoreMenu.MUTED, false);
    state.setPadding(w.dp(12), 0, 0, 0);
    act.addView(state, new LinearLayout.LayoutParams(0, -2, 1));
    LinearLayout.LayoutParams actAt = new LinearLayout.LayoutParams(-1, -2);
    actAt.setMargins(0, w.dp(8), 0, w.dp(6));
    right.addView(act, actAt);
    said = w.text("", 13, CoreMenu.GOLD, false);
    said.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
    said.setMaxLines(4);
    said.setEllipsize(TextUtils.TruncateAt.END);
    right.addView(said);
    TextView heading = w.text(w.s(R.string.ingame_shop_story), 15, CoreMenu.INK, true);
    heading.setPadding(0, w.dp(4), 0, w.dp(2));
    right.addView(heading);
    ScrollView scroll = new ScrollView(w.getContext());
    story = w.text("", 14, 0xffd0d4c8, false);
    story.setLineSpacing(0, 1.12f);
    scroll.addView(story);
    right.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));
    fitted(true);
  }

  /** The pictures beside the text, or on an upright screen above it. */
  void fitted(boolean beside) {
    root.removeAllViews();
    root.setOrientation(beside ? LinearLayout.HORIZONTAL : LinearLayout.VERTICAL);
    LinearLayout.LayoutParams a = beside ? new LinearLayout.LayoutParams(0, -1, .46f) : new LinearLayout.LayoutParams(-1, 0, 1);
    LinearLayout.LayoutParams b = beside ? new LinearLayout.LayoutParams(0, -1, 1) : new LinearLayout.LayoutParams(-1, 0, 1.3f);
    if (beside) b.setMarginStart(w.dp(16)); else b.topMargin = w.dp(8);
    root.addView(left, a);
    root.addView(right, b);
  }

  ShopCards.Card card() { return card; }

  void show(ShopCards.Card c, Integer have, boolean owner) {
    boolean other = card == null || !card.id.equals(c.id);
    card = c;
    this.owner = owner;
    places = ShopCards.places(c);
    if (other) at = 0;
    at = Math.min(at, Math.max(0, places.size() - 1));
    title.setText(c.name);
    StringBuilder b = new StringBuilder("v" + c.version + "  ·  " + ShopScreen.size(c.size));
    if (!c.author.isEmpty()) b.append("  ·  ").append(w.s(R.string.ingame_shop_by, c.author));
    b.append("  ·  ").append(w.s(R.string.ingame_shop_downloads, c.downloads));
    if (c.updated > 0) b.append("  ·  ").append(w.s(R.string.ingame_shop_updated, java.text.DateFormat.getDateInstance(java.text.DateFormat.MEDIUM).format(new Date(c.updated * 1000))));
    line.setText(b);
    String text = ShopCards.story(c);
    story.setText(text.isEmpty() ? w.s(R.string.ingame_shop_no_story) : text);
    int[] names = {R.string.ingame_shop_kind_character, R.string.ingame_shop_kind_weapon, R.string.ingame_shop_kind_play, R.string.ingame_shop_kind_sound};
    int k = java.util.Arrays.asList(ShopCards.KINDS).indexOf(c.kind);
    kind.setVisibility(k < 0 ? View.GONE : View.VISIBLE);
    if (k >= 0) kind.setText(names[k]);
    letters.setText(ShopScreen.letters(c.name));
    remove.setVisibility(have != null ? View.VISIBLE : View.GONE);
    edit.setVisibility(owner ? View.VISIBLE : View.GONE);
    state.setText(have == null ? w.s(R.string.ingame_shop_absent) : w.s(R.string.ingame_shop_here) + (have > 0 ? " (v" + have + ")" : ""));
    pictures();
    work(have);
  }

  /** The button and the line under it: what is being loaded, what came of it. */
  void work(Integer have) {
    if (card == null) return;
    get.setText(w.label(card, true));
    get.setEnabled(w.pressable(card));
    boolean busy = w.busy();
    remove.setEnabled(!busy);
    edit.setEnabled(!busy);
    String text = w.said();
    said.setText(text);
    said.setVisibility(text.isEmpty() ? View.GONE : View.VISIBLE);
    restart.setVisibility(w.restartDue() ? View.VISIBLE : View.GONE);
  }

  /** L1, R1: the picture before, the next. */
  void turn(int by) {
    if (places.size() < 2) return;
    at = (at + by + places.size()) % places.size();
    pictures();
  }

  void pictures() {
    if (card == null) return;
    Bitmap now = places.isEmpty() ? null : w.bitmap(card, places.get(at));
    picture.setImageBitmap(now);
    letters.setVisibility(now == null ? View.VISIBLE : View.GONE);
    // (rebuilding them would lose the focus of the one just pressed)
    int held = -1;
    for (int i = 0; i < thumbs.getChildCount(); i++) if (thumbs.getChildAt(i).isFocused()) held = i;
    thumbs.removeAllViews();
    if (places.size() > 1 || owner) for (int i = 0; i < places.size(); i++) {
      final int n = i;
      ImageView v = new ImageView(w.getContext());
      v.setScaleType(ImageView.ScaleType.CENTER_CROP);
      v.setImageBitmap(w.bitmap(card, places.get(i)));
      v.setPadding(w.dp(2), w.dp(2), w.dp(2), w.dp(2));
      v.setContentDescription(w.s(R.string.ingame_shop_picture) + " " + (i + 1));
      tile(v, i == at, x -> { at = n; pictures(); });
    }
    if (owner) {
      if (ShopCards.free(card) != 0) sign("+", R.string.ingame_shop_picture_add, v -> host.addPicture(card));
      if (!places.isEmpty() && places.get(at) != 0) sign("✕", R.string.ingame_shop_picture_drop, v -> host.dropPicture(card, places.get(at)));
    }
    thumbs.setVisibility(thumbs.getChildCount() == 0 ? View.GONE : View.VISIBLE);
    if (held >= 0 && thumbs.getChildCount() > 0) thumbs.getChildAt(Math.min(held, thumbs.getChildCount() - 1)).requestFocus();
  }

  private void sign(String sign, int says, View.OnClickListener click) {
    TextView v = w.text(sign, 18, CoreMenu.INK, true);
    v.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
    v.setGravity(Gravity.CENTER);
    v.setContentDescription(w.s(says));
    tile(v, false, click);
  }

  private void tile(View v, boolean chosen, View.OnClickListener click) {
    w.look(v, 6);
    v.setSelected(chosen);
    v.setFocusable(true);
    v.setOnClickListener(click);
    LinearLayout.LayoutParams a = new LinearLayout.LayoutParams(0, w.dp(38), 1);
    a.setMarginEnd(w.dp(5));
    thumbs.addView(v, a);
  }
}
