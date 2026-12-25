package com.ast.re4decomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.text.InputType;
import android.util.Log;
import android.view.Gravity;
import android.view.WindowManager;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;
import android.widget.Toast;
import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * The start screen's "Phone to phone" (DevJunior, 25.12.2026): this app and the ticked mod packs to another phone on the same
 * Wi-Fi, or from one (ShareLink). On the start screen, as the game must not read packs that are being replaced. The player
 * confirms the app's installation in Android's own window; Android refuses an APK that is not signed as this one.
 */
final class PhoneShare {
  /** The APK's build number (the manifest's meta-data, -Pre4.build), 0 for a local build. */
  private static final String BUILD = "re4.build";
  private static final String APK = "CubeEvil4-update.apk";

  private final Activity activity;
  private final File mods;
  private final Runnable changed;
  private final Handler main = new Handler(Looper.getMainLooper());
  private volatile boolean stop;
  private ShareLink.Giver giver;
  private AlertDialog shown;
  private ProgressBar bar;
  private TextView line;

  PhoneShare(Activity activity, File gameRoot, Runnable changed) {
    this.activity = activity;
    mods = ModStore.dir(gameRoot);
    this.changed = changed;
  }

  private String s(int id, Object... with) { return activity.getString(id, with); }
  private int dp(int v) { return Math.round(v * activity.getResources().getDisplayMetrics().density); }
  private static String size(long n) { return n < 1 << 20 ? "< 1 MB" : String.format(Locale.getDefault(), "%,d MB", n >> 20); }

  /** The activity goes: whatever runs stops, nothing is shown any more. */
  void close() {
    stop = true;
    main.removeCallbacksAndMessages(null);
    closeGiver();
    if (shown != null) shown.dismiss();
    shown = null;
  }

  private void closeGiver() {
    ShareLink.Giver g = giver;
    giver = null;
    if (g != null) new Thread(() -> { try { g.close(); } catch (IOException ignored) { /* closed */ } }).start();
  }

  private void show(AlertDialog.Builder b) {
    if (shown != null) shown.dismiss();
    shown = b.create();
    shown.show();
  }

  private void hold(boolean on) {
    activity.setRequestedOrientation(on ? ActivityInfo.SCREEN_ORIENTATION_LOCKED : ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED);
    if (on) activity.getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    else activity.getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
  }

  private void note(String text) {
    hold(false);
    show(new AlertDialog.Builder(activity).setMessage(text).setPositiveButton(android.R.string.ok, null));
  }

  static int build(PackageInfo p) {
    Bundle b = p == null || p.applicationInfo == null ? null : p.applicationInfo.metaData;
    return b == null ? 0 : b.getInt(BUILD, 0);
  }

  private PackageInfo mine() {
    try { return activity.getPackageManager().getPackageInfo(activity.getPackageName(), PackageManager.GET_META_DATA); }
    catch (PackageManager.NameNotFoundException e) { return null; }
  }

  void start() {
    show(new AlertDialog.Builder(activity).setTitle(R.string.ingame_share).setMessage(R.string.ingame_share_help)
        .setPositiveButton(R.string.ingame_share_give, (d, w) -> chooseGiven())
        .setNegativeButton(R.string.ingame_share_take, (d, w) -> askCode())
        .setNeutralButton(android.R.string.cancel, null));
  }

  // ---- giving ----

  private void chooseGiven() {
    ShareLink.recover(mods);
    PackageInfo me = mine();
    // (an app installed in several parts is no single APK that could be given)
    boolean app = me != null && me.applicationInfo.splitSourceDirs == null;
    List<String> names = new ArrayList<>(), rows = new ArrayList<>();
    if (app) { names.add(null); rows.add(s(R.string.ingame_share_app, me.versionName, build(me))); }
    File[] all = mods.listFiles();
    if (all != null) {
      java.util.Arrays.sort(all);
      for (File f : all) if (f.isDirectory() && !f.getName().startsWith(".")) { names.add(f.getName()); rows.add(f.getName()); }
    }
    boolean[] on = new boolean[names.size()];
    for (int i = 0; i < on.length; i++) on[i] = names.get(i) == null || ModSwitch.isOn(new File(mods, names.get(i)));
    if (on.length == 0) { note(s(R.string.ingame_mods_none)); return; }
    show(new AlertDialog.Builder(activity).setTitle(R.string.ingame_share_choose)
        .setMultiChoiceItems(rows.toArray(new String[0]), on, (d, i, is) -> on[i] = is)
        .setPositiveButton(android.R.string.ok, (d, w) -> {
          File apk = null;
          List<String> packs = new ArrayList<>();
          for (int i = 0; i < on.length; i++) if (on[i]) { if (names.get(i) == null) apk = new File(me.applicationInfo.sourceDir); else packs.add(names.get(i)); }
          if (apk != null || !packs.isEmpty()) give(me, apk, packs);
        }).setNegativeButton(android.R.string.cancel, null));
  }

  private void give(PackageInfo me, File apk, List<String> packs) {
    progress(R.string.ingame_share_preparing);
    work(() -> {
      ShareLink.Offer o = ShareLink.offer(build(me), me == null || me.versionName == null ? "" : me.versionName, apk, mods, packs, this::step);
      String code = ShareLink.newCode();
      ShareLink.Giver g = new ShareLink.Giver(o, apk, mods, code, ShareLink.PORT);
      main.post(() -> {
        giver = g;
        if (stop) { closeGiver(); return; }
        LinearLayout box = box();
        TextView big = new TextView(activity);
        big.setText(ShareLink.showCode(code));
        big.setTextSize(36);
        big.setTypeface(android.graphics.Typeface.MONOSPACE, android.graphics.Typeface.BOLD);
        big.setGravity(Gravity.CENTER_HORIZONTAL);
        box.addView(big);
        line = new TextView(activity);
        box.addView(line);
        show(new AlertDialog.Builder(activity).setTitle(R.string.ingame_share_code).setView(box).setCancelable(false)
            .setNegativeButton(R.string.ingame_share_stop, (d, w) -> { closeGiver(); hold(false); }));
        watch(g);
      });
    });
  }

  private void watch(ShareLink.Giver g) {
    if (giver != g) return;
    if (g.shut()) { closeGiver(); note(s(R.string.ingame_share_guessed)); return; }
    line.setText(g.taking > 0 ? s(R.string.ingame_share_giving, size(g.given)) : g.finished > 0 ? s(R.string.ingame_share_given, g.finished)
        : s(R.string.ingame_share_waiting));
    main.postDelayed(() -> watch(g), 500);
  }

  // ---- taking ----

  private void askCode() {
    EditText in = new EditText(activity);
    in.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_CHARACTERS | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
    in.setSingleLine();
    in.setHint("ABCD-EFGH");
    LinearLayout box = box();
    box.addView(in);
    show(new AlertDialog.Builder(activity).setTitle(R.string.ingame_share_enter).setView(box)
        .setPositiveButton(android.R.string.ok, (d, w) -> {
          String code = ShareLink.cleanCode(in.getText().toString());
          if (code == null) note(s(R.string.ingame_share_no_code)); else look(code);
        }).setNegativeButton(android.R.string.cancel, null));
    shown.getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_VISIBLE);
  }

  private void look(String code) {
    progress(R.string.ingame_share_looking);
    work(() -> {
      ShareLink.Taker t = ShareLink.find(ShareLink.around(), ShareLink.PORT, code, (a, b) -> { bar(a, b); return !stop; });
      try {
        ShareLink.recover(mods);
        ShareLink.compare(t.offer, mods, this::step);
      } catch (IOException e) { t.close(); throw e; }
      main.post(() -> { if (stop) closeTaker(t); else chooseTaken(t); });
    });
  }

  private static void closeTaker(ShareLink.Taker t) {
    new Thread(() -> { try { t.close(); } catch (IOException ignored) { /* closed */ } }).start();
  }

  private void chooseTaken(ShareLink.Taker t) {
    List<String> names = new ArrayList<>(), rows = new ArrayList<>();
    if (t.offer.app != null && t.offer.build > build(mine())) {
      names.add(null);
      rows.add(s(R.string.ingame_share_app, t.offer.version, t.offer.build) + " · " + size(t.offer.app.size));
    }
    for (ShareLink.Pack p : t.offer.packs) {
      if (p.state == ShareLink.SAME) continue;
      names.add(p.name);
      rows.add(p.name + " · " + size(p.bytes()) + " · " + s(p.state == ShareLink.NEW ? R.string.ingame_share_new : R.string.ingame_share_replaces));
    }
    if (names.isEmpty()) { closeTaker(t); note(s(R.string.ingame_share_nothing)); return; }
    boolean[] on = new boolean[names.size()];
    java.util.Arrays.fill(on, true);
    show(new AlertDialog.Builder(activity).setTitle(R.string.ingame_share_offered).setCancelable(false)
        .setMultiChoiceItems(rows.toArray(new String[0]), on, (d, i, is) -> on[i] = is)
        .setPositiveButton(android.R.string.ok, (d, w) -> {
          boolean app = false;
          List<String> packs = new ArrayList<>();
          for (int i = 0; i < on.length; i++) if (on[i]) { if (names.get(i) == null) app = true; else packs.add(names.get(i)); }
          if (app || !packs.isEmpty()) take(t, app, packs); else { closeTaker(t); hold(false); }
        }).setNegativeButton(android.R.string.cancel, (d, w) -> { closeTaker(t); hold(false); }));
  }

  private void take(ShareLink.Taker t, boolean app, List<String> packs) {
    progress(R.string.ingame_share_taking);
    work(() -> {
      File apk = app ? new File(ReportProvider.folder(activity), APK) : null;
      List<String> off;
      try { off = t.take(packs, mods, apk, this::step); } finally { t.close(); }
      boolean good = apk != null && ours(apk, t.offer.build);
      Log.i("RE4Share", packs.size() + " packs taken, switched off " + off + (apk == null ? "" : good ? ", the app is here" : ", the app is not ours"));
      main.post(() -> {
        if (stop) return;
        changed.run();
        hold(false);
        StringBuilder text = new StringBuilder(s(R.string.ingame_share_done, packs.size()));
        if (!off.isEmpty()) text.append("\n\n").append(s(R.string.ingame_mods_others_off, String.join(", ", off)));
        if (apk != null) text.append("\n\n").append(s(good ? R.string.ingame_share_install_help : R.string.ingame_share_not_ours));
        AlertDialog.Builder b = new AlertDialog.Builder(activity).setMessage(text);
        if (good) b.setPositiveButton(R.string.ingame_share_install, (d, w) -> install(apk)).setNegativeButton(android.R.string.cancel, null);
        else b.setPositiveButton(android.R.string.ok, null);
        show(b);
      });
    });
  }

  /** The APK is this app and the build the other phone named (its signature: Android, when it installs it). */
  private boolean ours(File apk, int build) {
    PackageInfo p = activity.getPackageManager().getPackageArchiveInfo(apk.getAbsolutePath(), PackageManager.GET_META_DATA);
    if (p != null && activity.getPackageName().equals(p.packageName) && build(p) == build) return true;
    ModStore.delete(apk);
    return false;
  }

  private void install(File apk) {
    Intent i = new Intent(Intent.ACTION_VIEW).setDataAndType(ReportProvider.uri(activity, apk), ReportProvider.APK_TYPE)
        .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
    try { activity.startActivity(i); }
    catch (ActivityNotFoundException | SecurityException e) { Toast.makeText(activity, String.valueOf(e.getMessage()), Toast.LENGTH_LONG).show(); }
  }

  // ---- work and its progress ----

  private interface Job { void run() throws IOException; }

  private void work(Job job) {
    new Thread(() -> {
      String why;
      try { job.run(); return; }
      catch (ShareLink.Stopped e) { why = null; }
      catch (ShareLink.NotFound e) { why = s(e.seen ? R.string.ingame_share_wrong_code : R.string.ingame_share_not_found); }
      catch (ShareLink.NoRoom e) { why = s(R.string.ingame_two_mods_no_room); }
      catch (IOException | RuntimeException e) {
        Log.w("RE4Share", "phone to phone", e);
        why = s(R.string.ingame_share_failed, e.getMessage() == null ? e.getClass().getSimpleName() : e.getMessage());
      }
      final String text = why;
      main.post(() -> { if (text != null) note(text); else { hold(false); if (shown != null) shown.dismiss(); } });
    }, "phone share").start();
  }

  private LinearLayout box() {
    LinearLayout box = new LinearLayout(activity);
    box.setOrientation(LinearLayout.VERTICAL);
    box.setPadding(dp(20), dp(8), dp(20), 0);
    return box;
  }

  private void progress(int title) {
    stop = false;
    hold(true);
    LinearLayout box = box();
    bar = new ProgressBar(activity, null, android.R.attr.progressBarStyleHorizontal);
    bar.setMax(1000);
    box.addView(bar);
    line = new TextView(activity);
    box.addView(line);
    show(new AlertDialog.Builder(activity).setTitle(title).setView(box).setCancelable(false)
        .setNegativeButton(android.R.string.cancel, (d, w) -> stop = true));
  }

  private volatile long shownAt;

  private boolean bar(long done, long total) {
    long now = SystemClock.uptimeMillis();
    if (now - shownAt < 200 && done < total) return false;
    shownAt = now;
    main.post(() -> bar.setProgress(total > 0 ? (int) (done * 1000 / total) : 1000));
    return true;
  }

  private boolean step(long done, long total) {
    if (bar(done, total)) main.post(() -> line.setText(s(R.string.ingame_share_of, size(done), size(total))));
    return !stop;
  }
}
