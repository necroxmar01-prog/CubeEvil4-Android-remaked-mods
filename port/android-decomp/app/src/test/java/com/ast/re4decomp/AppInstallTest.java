package com.ast.re4decomp;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertTrue;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Application;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInstaller;
import android.net.Uri;
import android.os.Looper;
import android.provider.Settings;
import java.io.File;
import java.io.FileNotFoundException;
import java.nio.file.Files;
import java.util.Arrays;
import java.util.Collections;
import java.util.HashSet;
import java.util.Set;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.Shadows;
import org.robolectric.annotation.Config;
import org.robolectric.shadows.ShadowAlertDialog;

/** An update goes into Android's installer, never to another app, and no file of it stays. */
@RunWith(RobolectricTestRunner.class)
@Config(sdk = 33, application = Application.class)
public class AppInstallTest {
  private static Set<String> set(String... s) { return new HashSet<>(Arrays.asList(s)); }

  private static File update(Context c) throws Exception {
    File apk = AppInstall.file(c);
    Files.write(apk.toPath(), new byte[300000]);
    return apk;
  }

  @Test public void ourKeyTookOverFromTheFirst() {
    assertTrue(AppInstall.fits(set("own"), set("first", "own")));
    assertTrue(AppInstall.fits(set("first"), set("first", "own")));
    assertFalse(AppInstall.fits(set("other"), set("first", "own")));
    assertTrue("unknown: Android decides", AppInstall.fits(Collections.emptySet(), set("own")));
  }

  @Test public void handedToTheInstallerAndGone() throws Exception {
    Activity a = Robolectric.buildActivity(Activity.class).setup().get();
    File apk = update(a);
    AppInstall.start(a, apk);
    PackageInstaller all = a.getPackageManager().getPackageInstaller();
    for (int i = 0; i < 100 && (apk.exists() || all.getMySessions().isEmpty()); i++) Thread.sleep(50);
    assertFalse("the file stays", apk.exists());
    assertFalse("no session", all.getMySessions().isEmpty());
    Intent i = Shadows.shadowOf(a).peekNextStartedActivity();
    assertTrue("given to another app: " + i, i == null || !Intent.ACTION_VIEW.equals(i.getAction()));
  }

  @Test public void noFileOfAnUpdateIsHandedOut() throws Exception {
    Context c = RuntimeEnvironment.getApplication();
    Files.write(new File(ReportProvider.folder(c), PhoneShare.APK).toPath(), new byte[10]);
    ReportProvider p = Robolectric.buildContentProvider(ReportProvider.class).create(c.getPackageName() + ".report").get();
    boolean refused = false;
    try { p.openFile(Uri.parse("content://" + c.getPackageName() + ".report/" + PhoneShare.APK), "r"); } catch (FileNotFoundException e) { refused = true; }
    assertTrue(refused);
    update(c);
    AppInstall.clean(c);
    assertFalse(new File(ReportProvider.folder(c), PhoneShare.APK).exists());
    assertFalse(AppInstall.file(c).exists());
  }

  @Test public void askedBeforeTheDownload() {
    Activity a = Robolectric.buildActivity(Activity.class).setup().get();
    Shadows.shadowOf(a.getPackageManager()).setCanRequestPackageInstalls(false);
    assertFalse(AppInstall.allowed(a));
    AlertDialog d = ShadowAlertDialog.getLatestAlertDialog();
    assertNotNull(d);
    d.getButton(AlertDialog.BUTTON_POSITIVE).performClick();
    Shadows.shadowOf(Looper.getMainLooper()).idle();
    assertEquals(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Shadows.shadowOf(a).getNextStartedActivity().getAction());
    Shadows.shadowOf(a.getPackageManager()).setCanRequestPackageInstalls(true);
    assertTrue(AppInstall.allowed(a));
  }

  @Test public void theReasonIsSaid() {
    Context c = RuntimeEnvironment.getApplication();
    assertEquals(c.getString(R.string.ingame_news_other_key), AppInstall.reason(c, PackageInstaller.STATUS_FAILURE_CONFLICT, null));
    assertEquals(c.getString(R.string.ingame_news_other_key), AppInstall.reason(c, PackageInstaller.STATUS_FAILURE, "INSTALL_FAILED_UPDATE_INCOMPATIBLE: x"));
    assertEquals(c.getString(R.string.ingame_news_room), AppInstall.reason(c, PackageInstaller.STATUS_FAILURE_STORAGE, null));
    assertTrue(AppInstall.reason(c, PackageInstaller.STATUS_FAILURE, "why").contains("why"));
  }
}
