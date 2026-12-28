package com.ast.re4decomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;
import android.widget.Toast;
import java.io.File;
import java.io.IOException;
import java.util.Locale;

/**
 * The app's own updates (DevJunior, 27.12.2026: "hay que hacerla actualizable la app", "una rama para todos y otra para
 * nosotros 2 solitos"): the mod library's server keeps the APKs (port/shop/app_build.sh, worker.js /v1/app) and names the
 * newest one for this phone, for the owner's our own branch, for everybody else what he gave out. Told once in the title and
 * by the menu's "Update"; the player says yes, then Android asks him itself. Android takes only an APK with our signature.
 */
final class AppNews {
  private static final String TAG = "RE4Update", LATER = "appNewsLater";
  private static final Handler MAIN = new Handler(Looper.getMainLooper());
  private static ShopClient.Build news;
  private static boolean asking, told;
  private static int state = AppUpdate.UNKNOWN;

  private AppNews() { }

  static int build(Context c) {
    try { return PhoneShare.build(c.getPackageManager().getPackageInfo(c.getPackageName(), PackageManager.GET_META_DATA)); }
    catch (PackageManager.NameNotFoundException e) { return 0; }
  }

  /** Asked in the background until there is an answer; without the internet nothing is said. A local build (0) never asks. */
  static void check(Context context, AppUpdate.Listener listener) {
    if (state != AppUpdate.UNKNOWN) { listener.checked(state); return; }
    final int mine = build(context);
    if (asking || mine == 0 || !ModShop.here()) return;
    asking = true;
    new Thread(() -> {
      ShopClient.Build b = null;
      int answer = AppUpdate.UNKNOWN;
      try {
        b = new ShopClient(BuildConfig.SHOP_URL).app();
        answer = b != null && b.build > mine ? AppUpdate.OLDER : AppUpdate.CURRENT;
        Log.i(TAG, "this is build " + mine + (answer == AppUpdate.OLDER ? ", there is " + b.build : ", up to date"));
      } catch (IOException | RuntimeException e) {
        Log.i(TAG, "no answer about updates: " + e);
      }
      final ShopClient.Build got = b;
      final int result = answer;
      MAIN.post(() -> {
        asking = false;
        state = result;
        news = result == AppUpdate.OLDER ? got : null;
        if (result != AppUpdate.UNKNOWN) listener.checked(result);
      });
    }, "app news").start();
  }

  /** In the title: once a start, and not again for a build put off. */
  static boolean tell(Activity activity) {
    if (told || news == null || activity.getSharedPreferences(CoreActivity.GAME_PREFS, Context.MODE_PRIVATE).getInt(LATER, 0) >= news.build) return false;
    told = true;
    open(activity);
    return true;
  }

  /** What is new, and the way to it. */
  static void open(Activity activity) {
    final ShopClient.Build b = news;
    if (b == null) return;
    told = true;
    String what = notes(b.notes, Locale.getDefault().getLanguage());
    Immersive.show(new AlertDialog.Builder(activity).setTitle(R.string.ingame_news_title)
        .setMessage(activity.getString(R.string.ingame_news_line, b.version, b.build, megabytes(b.size)) + (what.isEmpty() ? "" : "\n\n" + what))
        .setPositiveButton(R.string.ingame_update, (d, w) -> fetch(activity, b))
        .setNegativeButton(R.string.ingame_later, (d, w) -> activity.getSharedPreferences(CoreActivity.GAME_PREFS, Context.MODE_PRIVATE)
            .edit().putInt(LATER, b.build).apply()).create());
  }

  static String megabytes(long n) { return String.format(Locale.getDefault(), "%.1f MB", n / 1048576.0); }

  /** The notes' part in this language ("[es]" on a line of its own), else the English one, else all of it. */
  static String notes(String text, String language) {
    String english = null, all = text.replace("\r", "").trim();
    for (String part : ("\n" + all).split("\n(?=\\[[a-z]{2}\\]\n)")) {
      part = part.trim();
      if (part.length() < 4 || part.charAt(0) != '[' || part.charAt(3) != ']') continue;
      String said = part.substring(4).trim();
      if (part.startsWith("[" + language + "]")) return said;
      if (part.startsWith("[en]")) english = said;
    }
    return english == null ? all : english;
  }

  /** Down with a bar, checked, and into Android's own window. */
  static void fetch(Activity activity, ShopClient.Build b) {
    final boolean[] stop = {false};
    int pad = Math.round(20 * activity.getResources().getDisplayMetrics().density);
    LinearLayout box = new LinearLayout(activity);
    box.setOrientation(LinearLayout.VERTICAL);
    box.setPadding(pad, pad / 2, pad, 0);
    final ProgressBar bar = new ProgressBar(activity, null, android.R.attr.progressBarStyleHorizontal);
    bar.setMax(1000);
    final TextView line = new TextView(activity);
    box.addView(bar);
    box.addView(line);
    final AlertDialog shown = Immersive.show(new AlertDialog.Builder(activity).setTitle(R.string.ingame_news_title).setView(box).setCancelable(false)
        .setNegativeButton(android.R.string.cancel, (d, w) -> stop[0] = true).create());
    final File apk = new File(ReportProvider.folder(activity), PhoneShare.APK);
    new Thread(() -> {
      String why = null;
      final long[] last = {0};
      try {
        new ShopClient(BuildConfig.SHOP_URL).app(b, apk, at -> {
          long now = android.os.SystemClock.uptimeMillis();
          if (now - last[0] > 200 || at == b.size) {
            last[0] = now;
            MAIN.post(() -> { bar.setProgress((int) (at * 1000 / b.size)); line.setText(megabytes(at) + " / " + megabytes(b.size)); });
          }
          return !stop[0];
        });
        PackageInfo p = activity.getPackageManager().getPackageArchiveInfo(apk.getAbsolutePath(), PackageManager.GET_META_DATA);
        if (p == null || !activity.getPackageName().equals(p.packageName) || PhoneShare.build(p) != b.build) {
          ModStore.delete(apk);
          why = activity.getString(R.string.ingame_share_not_ours);
        }
      } catch (IOException | RuntimeException e) {
        Log.w(TAG, "the new app", e);
        why = stop[0] ? "" : activity.getString(R.string.ingame_failed, String.valueOf(e.getMessage()));
      }
      final String text = why;
      MAIN.post(() -> {
        if (activity.isFinishing() || activity.isDestroyed()) return;
        shown.dismiss();
        if (text == null) install(activity, apk);
        else if (!text.isEmpty()) Immersive.show(new AlertDialog.Builder(activity).setMessage(text).setPositiveButton(android.R.string.ok, null).create());
      });
    }, "app update").start();
  }

  static void install(Activity activity, File apk) {
    Intent i = new Intent(Intent.ACTION_VIEW).setDataAndType(ReportProvider.uri(activity, apk), ReportProvider.APK_TYPE)
        .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
    try { activity.startActivity(i); }
    catch (ActivityNotFoundException | SecurityException e) { Toast.makeText(activity, String.valueOf(e.getMessage()), Toast.LENGTH_LONG).show(); }
  }
}
