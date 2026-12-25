package com.ast.re4decomp;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Application;
import android.content.DialogInterface;
import android.os.Looper;
import android.view.View;
import android.view.ViewGroup;
import android.widget.TextView;
import java.io.File;
import java.net.InetAddress;
import java.nio.file.Files;
import java.util.Collections;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.Shadows;
import org.robolectric.annotation.Config;
import org.robolectric.shadows.ShadowAlertDialog;

/** The start screen's "Phone to phone": its windows open one after another, and what one gives arrives. */
@RunWith(RobolectricTestRunner.class)
@Config(sdk = 33, application = Application.class)
public class PhoneShareTest {
  private static AlertDialog dialog() { return ShadowAlertDialog.getLatestAlertDialog(); }

  private static void click(int button) {
    dialog().getButton(button).performClick();
    Shadows.shadowOf(Looper.getMainLooper()).idle();
  }

  /** The first text in the dialog's own view that is a code. */
  private static String code(View v) {
    if (v instanceof TextView) return ShareLink.cleanCode(((TextView) v).getText().toString());
    if (v instanceof ViewGroup) {
      for (int i = 0; i < ((ViewGroup) v).getChildCount(); i++) {
        String c = code(((ViewGroup) v).getChildAt(i));
        if (c != null) return c;
      }
    }
    return null;
  }

  @Test public void givesAndRefusesBadCodes() throws Exception {
    File dir = Files.createTempDirectory("phoneshare").toFile(), pack = new File(dir, "game/mods/Skin/em");
    assertTrue(pack.mkdirs());
    Files.write(new File(pack, "pl00.drs").toPath(), "a skin".getBytes("UTF-8"));
    Activity activity = Robolectric.buildActivity(Activity.class).setup().get();
    PhoneShare share = new PhoneShare(activity, new File(dir, "game"), () -> {});

    share.start();
    click(DialogInterface.BUTTON_NEGATIVE);  // take
    click(DialogInterface.BUTTON_POSITIVE);  // without a code
    assertEquals(activity.getString(R.string.ingame_share_no_code), Shadows.shadowOf(dialog()).getMessage().toString());

    share.start();
    click(DialogInterface.BUTTON_POSITIVE);  // give
    android.widget.ListView list = dialog().getListView();
    assertEquals(2, list.getCount());  // the app and the pack
    list.performItemClick(list.getChildAt(0), 0, 0);  // without the app (a test has no APK)
    click(DialogInterface.BUTTON_POSITIVE);
    String code = null;
    for (int i = 0; i < 200 && code == null; i++) {
      Thread.sleep(50);
      Shadows.shadowOf(Looper.getMainLooper()).idle();
      code = code(dialog().getWindow().getDecorView());
    }
    assertTrue("no code", code != null);
    File mods = new File(dir, "taken");
    try (ShareLink.Taker t = ShareLink.find(Collections.singletonList(InetAddress.getByName("127.0.0.1")), ShareLink.PORT, code, null)) {
      assertTrue(t.offer.app == null);
      t.take(Collections.singletonList("Skin"), mods, null, null);
    }
    assertTrue(new File(mods, "Skin/em/pl00.drs").isFile());
    click(DialogInterface.BUTTON_NEGATIVE);  // stop
    share.close();
  }
}
