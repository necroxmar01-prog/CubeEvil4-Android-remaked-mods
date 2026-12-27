package com.ast.re4decomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.SharedPreferences;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * The credits at the first start (wish of DevJunior, 04.12.2026: "un anuncio la primera vez que abran el juego …
 * Creditos para Andiweli por el port, y DevParalax por los mods, y se cierre con el botón aceptar … que ya no vuelva a
 * aparecer a menos que vuelvan a instalarlo"): a popup in the app menu's colours with one button, "Accept". Back, B or a
 * tap beside it do not close it; touch, A or Start accept it. Once accepted it is kept in the app's own preferences
 * with the installation's time (PackageInfo.lastUpdateTime): a new installation and (DevJunior, 05.12.2026: "cada
 * actualización debería de contar como la primera vez") every update show it again, also one with the same version
 * number (the test builds). Texts: strings_ingame.xml (the phone's language, English as the fallback).
 */
final class CreditsNotice {
  private CreditsNotice() {}

  private static final String PREFS = "credits_notice", SEEN = "accepted", SEEN_INSTALL = "accepted_install";
  private static final int PANEL = 0xff191f1c, BORDER = 0xff414b41, BUTTON = 0xff2d5233, BUTTON_EDGE = 0xff4f8a57;

  /** 1 when the credits have not been accepted since this installation or update yet. */
  static boolean due(Context c) {
    SharedPreferences p = prefs(c);
    return !p.getBoolean(SEEN, false) || p.getLong(SEEN_INSTALL, -1L) != installed(c);
  }

  /** Nobody has accepted them on this phone: a new installation (FirstSetup). */
  static boolean never(Context c) { return !prefs(c).getBoolean(SEEN, false); }

  /** When the app was installed or updated last (0 when not known: then only the first acceptance counts). */
  private static long installed(Context c) {
    try {
      return c.getPackageManager().getPackageInfo(c.getPackageName(), 0).lastUpdateTime;
    } catch (Exception e) {
      return 0L;
    }
  }

  /** Shows the credits over `activity`; `accepted` runs once the player accepted them. */
  static AlertDialog show(Activity activity, Runnable accepted) {
    float density = activity.getResources().getDisplayMetrics().density;
    LinearLayout box = new LinearLayout(activity);
    box.setOrientation(LinearLayout.VERTICAL);
    box.setPadding(dp(density, 24), dp(density, 22), dp(density, 24), dp(density, 18));
    TextView message = new TextView(activity);
    message.setText(R.string.ingame_credits_text);
    message.setTextSize(17); message.setTextColor(CoreMenu.INK); message.setLineSpacing(0, 1.1f);
    message.setGravity(Gravity.CENTER_HORIZONTAL); message.setTextAlignment(View.TEXT_ALIGNMENT_GRAVITY);
    LinearLayout.LayoutParams between = new LinearLayout.LayoutParams(-1, -2);
    between.setMargins(0, 0, 0, dp(density, 18));
    box.addView(message, between);
    final AlertDialog[] shown = new AlertDialog[1];
    Button ok = new Button(activity);
    ok.setText(R.string.ingame_credits_ok);
    ok.setAllCaps(false); ok.setTextSize(16); ok.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
    ok.setMinHeight(dp(density, 48)); ok.setMinimumHeight(dp(density, 48));
    ok.setPadding(dp(density, 28), dp(density, 8), dp(density, 28), dp(density, 8));
    StateListDrawable look = new StateListDrawable();
    look.addState(new int[] {android.R.attr.state_focused}, FocusLook.focused(activity));
    look.addState(new int[] {android.R.attr.state_pressed}, shape(density, BUTTON, CoreMenu.INK, 6));
    look.addState(new int[0], shape(density, BUTTON, BUTTON_EDGE, 6));
    ok.setBackground(look);
    ok.setTextColor(FocusLook.text(ColorStateList.valueOf(CoreMenu.INK)));
    ok.setOnClickListener(v -> {
      prefs(activity).edit().putBoolean(SEEN, true).putLong(SEEN_INSTALL, installed(activity)).apply();
      shown[0].dismiss();
      if (accepted != null) accepted.run();
    });
    LinearLayout.LayoutParams button = new LinearLayout.LayoutParams(-2, -2);
    button.gravity = Gravity.CENTER_HORIZONTAL;
    box.addView(ok, button);
    AlertDialog dialog = new AlertDialog.Builder(activity).setView(box).setCancelable(false).create();
    shown[0] = dialog;
    dialog.setCanceledOnTouchOutside(false);
    GradientDrawable frame = shape(density, PANEL, BORDER, 10);
    frame.setStroke(dp(density, 2), BORDER);
    dialog.getWindow().setBackgroundDrawable(frame);
    dialog.setOnKeyListener((d, key, event) -> {
      // A and Start: the one button; Back, B and the other buttons: nothing
      if (key == KeyEvent.KEYCODE_BUTTON_A || key == KeyEvent.KEYCODE_BUTTON_START) {
        if (event.getAction() == KeyEvent.ACTION_UP && !event.isCanceled()) ok.performClick();
        return true;
      }
      return key == KeyEvent.KEYCODE_BACK || key == KeyEvent.KEYCODE_ESCAPE || KeyEvent.isGamepadButton(key);
    });
    dialog.setOnShowListener(d -> ok.requestFocus());
    FocusLook.beforeShow(dialog);
    dialog.show();
    return dialog;
  }

  private static SharedPreferences prefs(Context c) {
    return c.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
  }

  private static int dp(float density, int n) {
    return Math.round(n * density);
  }

  private static GradientDrawable shape(float density, int fill, int stroke, int radius) {
    GradientDrawable d = new GradientDrawable();
    d.setColor(fill);
    d.setCornerRadius(dp(density, radius));
    d.setStroke(dp(density, 1), stroke);
    return d;
  }
}
