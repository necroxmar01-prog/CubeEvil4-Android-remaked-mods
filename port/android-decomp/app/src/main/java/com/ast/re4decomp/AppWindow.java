package com.ast.re4decomp;

import android.app.Activity;
import android.app.Dialog;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * A window of the app's own over the menu, the game or the start screen, in the menu's look: nearly the whole screen, dark, golden
 * where the focus is. The controller's B goes back, A presses, L1 / R1 and START are the window's. ShopScreen, CoopScreen.
 */
abstract class AppWindow extends Dialog {
  protected static final int PANEL = 0xff191f1c, SURFACE = 0xff222a25, BORDER = 0xff414b41, GREEN = 0xff24412c, GREEN_INK = 0xffa9d6ac;

  protected final Activity activity;
  protected final Handler main = new Handler(Looper.getMainLooper());
  protected boolean gone;

  AppWindow(Activity activity) {
    super(activity);
    this.activity = activity;
    requestWindowFeature(android.view.Window.FEATURE_NO_TITLE);
    setCanceledOnTouchOutside(false);
  }

  /** What has the focus when it opens. */
  protected abstract View first();
  /** The window is `w` pixels wide now. */
  protected void fitted(int w) { }
  /** L1 (-1), R1 (1). */
  protected void shoulder(int step) { }
  /** B: true when the window went back inside itself. */
  protected boolean back() { return false; }
  /** START: true when the window did something with it. */
  protected boolean start() { return false; }

  // ---- the window ----

  @Override protected void onStart() {
    super.onStart();
    if (getWindow() == null) return;
    getWindow().setBackgroundDrawableResource(android.R.color.transparent);
    getWindow().addFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND);
    getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_HIDDEN | WindowManager.LayoutParams.SOFT_INPUT_ADJUST_NOTHING);
    WindowManager.LayoutParams a = getWindow().getAttributes();
    a.dimAmount = .72f;
    getWindow().setAttributes(a);
    fit();
    activity.getWindow().getDecorView().addOnLayoutChangeListener(window);
    if (first() != null) first().requestFocus();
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
    fitted(w);
  }

  @Override public boolean dispatchKeyEvent(KeyEvent e) {
    int key = e.getKeyCode();
    boolean down = e.getAction() == KeyEvent.ACTION_DOWN && e.getRepeatCount() == 0;
    if (key == KeyEvent.KEYCODE_BUTTON_B || key == KeyEvent.KEYCODE_BACK || key == KeyEvent.KEYCODE_ESCAPE) {
      if (down && !back()) dismiss();
      return true;
    }
    if (key == KeyEvent.KEYCODE_BUTTON_L1 || key == KeyEvent.KEYCODE_BUTTON_R1) {
      if (down) shoulder(key == KeyEvent.KEYCODE_BUTTON_R1 ? 1 : -1);
      return true;
    }
    if (key == KeyEvent.KEYCODE_BUTTON_START && start()) return true;
    if (key == KeyEvent.KEYCODE_BUTTON_A) return super.dispatchKeyEvent(new KeyEvent(e.getDownTime(), e.getEventTime(), e.getAction(),
        KeyEvent.KEYCODE_DPAD_CENTER, e.getRepeatCount()));
    return super.dispatchKeyEvent(e);
  }

  // ---- the look ----

  protected String s(int id, Object... with) { return activity.getString(id, with); }
  protected int dp(int n) { return Math.round(n * activity.getResources().getDisplayMetrics().density); }
  protected LinearLayout column() { LinearLayout v = new LinearLayout(activity); v.setOrientation(LinearLayout.VERTICAL); return v; }
  protected LinearLayout row() { LinearLayout v = new LinearLayout(activity); v.setBaselineAligned(false); v.setGravity(Gravity.CENTER_VERTICAL); return v; }
  protected TextView text(String label, int size, int colour, boolean bold) {
    TextView v = new TextView(activity);
    v.setText(label);
    v.setTextSize(size);
    v.setTextColor(colour);
    if (bold) v.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
    return v;
  }
  protected GradientDrawable shape(int fill, int stroke, int radius) {
    GradientDrawable d = new GradientDrawable();
    d.setColor(fill);
    d.setCornerRadius(dp(radius));
    d.setStroke(dp(1), stroke);
    return d;
  }
  protected void look(View v, int radius) {
    StateListDrawable d = new StateListDrawable();
    GradientDrawable focus = FocusLook.focused(activity);
    focus.setCornerRadius(dp(radius));
    d.addState(new int[] {android.R.attr.state_focused}, v instanceof EditText ? shape(0xff2a332d, FocusLook.EDGE, radius) : focus);
    d.addState(new int[] {android.R.attr.state_pressed}, shape(CoreMenu.ACTIVE, CoreMenu.GOLD, radius));
    d.addState(new int[] {android.R.attr.state_selected}, shape(CoreMenu.ACTIVE, CoreMenu.GOLD, radius));
    d.addState(new int[0], shape(SURFACE, BORDER, radius));
    v.setBackground(d);
  }
  protected void round(Button b, int radius) { look(b, radius); b.setPadding(dp(11), dp(4), dp(11), dp(4)); }
  protected Button button(String label, int size, View.OnClickListener click) {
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
  protected void line(LinearLayout parent, int above, int below) {
    View v = new View(activity);
    v.setBackgroundColor(BORDER);
    LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(-1, dp(1));
    at.setMargins(0, dp(above), 0, dp(below));
    parent.addView(v, at);
  }
}
