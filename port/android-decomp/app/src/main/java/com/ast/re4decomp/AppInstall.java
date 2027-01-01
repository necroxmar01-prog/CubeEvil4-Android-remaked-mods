package com.ast.re4decomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.PendingIntent;
import android.content.ActivityNotFoundException;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageInfo;
import android.content.pm.PackageInstaller;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import android.net.Uri;
import android.os.Build;
import android.provider.Settings;
import android.util.Log;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Collections;
import java.util.HashSet;
import java.util.Set;

/**
 * Puts a new version of the app over this one (DevJunior, 01.01.2027: "las actualizaciones no se instalan sobre la anterior y
 * queda expuesta el apk"). Until then the APK was opened like any file: Android offered other apps for it too (a file manager
 * could keep it), it stayed in the cache, and nobody heard why an installation failed. Now its bytes go straight into a session
 * of Android's installer: no other app gets to see the file, it is deleted at once, and the answer comes back here.
 */
final class AppInstall {
  private static final String TAG = "RE4Update", ANSWER = ".INSTALL_ANSWER";
  private static BroadcastReceiver waiting;
  private static boolean cleaned;

  private AppInstall() { }

  /** Where a new version waits while it is checked: the app's own folder, which no provider hands out. */
  static File file(Context c) {
    File dir = new File(c.getNoBackupFilesDir(), "update");
    if (!dir.isDirectory()) dir.mkdirs();
    return new File(dir, PhoneShare.APK);
  }

  /** Once at every start: nothing of a stopped update stays, nor what the versions before left in the reports' folder. */
  static void clean(Context c) {
    if (cleaned) return;
    cleaned = true;
    file(c).delete();
    new File(ReportProvider.folder(c), PhoneShare.APK).delete();
    try {
      PackageInstaller all = c.getPackageManager().getPackageInstaller();
      for (PackageInstaller.SessionInfo s : all.getMySessions()) all.abandonSession(s.getSessionId());
    } catch (RuntimeException e) { Log.i(TAG, "old sessions: " + e); }
  }

  /**
   * Asked before the download: may this app install at all? If not, what to do, and Android's page for it. (Android ends the
   * app when that switch is turned, so a download before it would be lost.)
   */
  static boolean allowed(Activity activity) {
    if (Build.VERSION.SDK_INT < 26 || activity.getPackageManager().canRequestPackageInstalls()) return true;
    Immersive.show(new AlertDialog.Builder(activity).setTitle(R.string.ingame_news_title).setMessage(R.string.ingame_news_allow)
        .setPositiveButton(android.R.string.ok, (d, w) -> {
          try {
            activity.startActivity(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:" + activity.getPackageName())));
          } catch (ActivityNotFoundException | SecurityException e) { say(activity, activity.getString(R.string.ingame_failed, String.valueOf(e.getMessage()))); }
        }).setNegativeButton(android.R.string.cancel, null).create());
    return false;
  }

  /** The certificates a package goes by, old ones included (our key took over from the first one); empty when Android does not say. */
  @SuppressWarnings("deprecation")
  static Set<String> keys(PackageInfo p, boolean history) {
    Signature[] s = null;
    if (p != null && Build.VERSION.SDK_INT >= 28 && p.signingInfo != null)
      s = history && !p.signingInfo.hasMultipleSigners() ? p.signingInfo.getSigningCertificateHistory() : p.signingInfo.getApkContentsSigners();
    else if (p != null) s = p.signatures;
    if (s == null) return Collections.emptySet();
    Set<String> out = new HashSet<>();
    for (Signature one : s) out.add(one.toCharsString());
    return out;
  }

  /** False only when both are known and the new one does not go by this one's key: Android will refuse it. */
  static boolean fits(Set<String> mine, Set<String> next) { return mine.isEmpty() || next.isEmpty() || next.containsAll(mine); }

  @SuppressWarnings("deprecation")
  private static int keyFlag() { return Build.VERSION.SDK_INT >= 28 ? PackageManager.GET_SIGNING_CERTIFICATES : PackageManager.GET_SIGNATURES; }

  private static boolean fits(Context c, File apk) {
    PackageManager m = c.getPackageManager();
    try {
      return fits(keys(m.getPackageInfo(c.getPackageName(), keyFlag()), false), keys(m.getPackageArchiveInfo(apk.getAbsolutePath(), keyFlag()), true));
    } catch (PackageManager.NameNotFoundException | RuntimeException e) { return true; }  // (Android looks itself)
  }

  /** The checked APK into Android's installer; off the main thread. The file is gone afterwards, whatever happens. */
  static void start(Activity activity, File apk) {
    new Thread(() -> {
      String why = null;
      try {
        if (!fits(activity, apk)) why = activity.getString(R.string.ingame_news_other_key);
        else commit(activity, apk);
      } catch (IOException | RuntimeException e) {
        Log.w(TAG, "the installation", e);
        why = activity.getString(R.string.ingame_failed, String.valueOf(e.getMessage()));
      } finally { apk.delete(); }
      if (why != null) { Log.w(TAG, "not installed: " + why); say(activity, why); }
    }, "app install").start();
  }

  private static void commit(Activity activity, File apk) throws IOException {
    Context app = activity.getApplicationContext();
    PackageInstaller all = app.getPackageManager().getPackageInstaller();
    PackageInstaller.SessionParams how = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
    how.setAppPackageName(app.getPackageName());
    how.setSize(apk.length());
    int id = all.createSession(how);
    boolean done = false;
    try (PackageInstaller.Session s = all.openSession(id)) {
      try (InputStream in = new FileInputStream(apk); OutputStream out = s.openWrite("app", 0, apk.length())) {
        byte[] buffer = new byte[1 << 16];
        for (int n; (n = in.read(buffer)) > 0;) out.write(buffer, 0, n);
        s.fsync(out);
      }
      listen(app, activity);
      int flags = PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0);  // (Android writes its answer into it)
      s.commit(PendingIntent.getBroadcast(app, id, new Intent(app.getPackageName() + ANSWER).setPackage(app.getPackageName()), flags).getIntentSender());
      done = true;
      Log.i(TAG, "handed to Android's installer, " + apk.length() + " bytes");
    } finally { if (!done) try { all.abandonSession(id); } catch (RuntimeException e) { Log.i(TAG, "session: " + e); } }
  }

  private static synchronized void listen(Context app, Activity activity) {
    if (waiting != null) app.unregisterReceiver(waiting);
    waiting = new BroadcastReceiver() {
      @Override public void onReceive(Context c, Intent i) { answer(activity, i); }
    };
    IntentFilter f = new IntentFilter(app.getPackageName() + ANSWER);
    if (Build.VERSION.SDK_INT >= 33) app.registerReceiver(waiting, f, Context.RECEIVER_NOT_EXPORTED);
    else app.registerReceiver(waiting, f);
  }

  /** Android's answer: its own question first, then how it went (when it went well, this app has ended already). */
  @SuppressWarnings("deprecation")
  private static void answer(Activity activity, Intent i) {
    int status = i.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
    String text = i.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE);
    Log.i(TAG, "Android's installer: " + status + " " + text);
    if (status == PackageInstaller.STATUS_PENDING_USER_ACTION) {
      Intent ask = i.getParcelableExtra(Intent.EXTRA_INTENT);
      if (ask == null) return;
      try { activity.startActivity(ask); } catch (ActivityNotFoundException | SecurityException e) { say(activity, activity.getString(R.string.ingame_failed, String.valueOf(e.getMessage()))); }
      return;
    }
    if (status == PackageInstaller.STATUS_SUCCESS || status == PackageInstaller.STATUS_FAILURE_ABORTED) return;
    say(activity, reason(activity, status, text));
  }

  static String reason(Context c, int status, String text) {
    if (status == PackageInstaller.STATUS_FAILURE_CONFLICT || text != null && text.contains("UPDATE_INCOMPATIBLE")) return c.getString(R.string.ingame_news_other_key);
    if (status == PackageInstaller.STATUS_FAILURE_STORAGE) return c.getString(R.string.ingame_news_room);
    if (status == PackageInstaller.STATUS_FAILURE_BLOCKED) return c.getString(R.string.ingame_news_blocked);
    return c.getString(R.string.ingame_failed, text == null ? "Android " + status : text);
  }

  private static void say(Activity activity, String text) {
    activity.runOnUiThread(() -> {
      if (activity.isFinishing() || activity.isDestroyed()) return;
      Immersive.show(new AlertDialog.Builder(activity).setTitle(R.string.ingame_news_title).setMessage(text).setPositiveButton(android.R.string.ok, null).create());
    });
  }
}
