package com.ast.re4decomp;

import android.content.Context;
import android.os.Build;
import android.util.Log;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.View;
import com.ast.retrotouch.RetroTouchAdapter;
import com.ast.retrotouch.RetroTouchButtonShape;
import com.ast.retrotouch.RetroTouchButtonStyle;
import com.ast.retrotouch.RetroTouchControl;
import com.ast.retrotouch.RetroTouchLayout;
import com.ast.retrotouch.RetroTouchMode;
import com.ast.retrotouch.RetroTouchStickListener;
import com.ast.retrotouch.RetroTouchStickTouchListener;
import com.ast.retrotouch.RetroTouchView;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * RetroTouch (app/libs/retrotouch.aar; an update replaces the file) above the
 * game's picture: the touch controls of the core mode, mapped by CoreTouch.
 * Shown by the menu's setting "Touch Controls" (TouchShowRule: Auto, Force,
 * Suppress; decision of the project owner, 21.10.2026) and the controllers
 * connected (built-in, USB and Bluetooth, counted as RetroTouchControllers
 * counts them). The log names each device counted as a controller.
 * RetroTouch's gear at the top right opens its editor (move, resize, save the
 * layout); the game stands meanwhile. Everything here runs on the UI thread.
 *
 * Four skins (TouchStyle: RE, GC, PS2, XBOX; wish of the project owner, 17.11.2026; RetroTouch 1.0.0-beta.13's
 * RetroTouchSkin): the editor's style button goes through them and shows their names, the app menu (Controls ->
 * Button style) offers all four (look(), setLook); RetroTouch keeps the choice (button_skin_cubeevil4, in the player's
 * backup). A player of the old GC style (RetroTouch's LABELS, 0.99.6 .. 1.0) gets the GC skin, a new player RE.
 */
final class TouchControls implements CoreTouch.Host {
  interface Host {
    /** MENU went down or up: the app's SELECT; `finger` false when RetroTouch let it go itself (no menu then). */
    void select(boolean down, boolean finger);
    /** RetroTouch's editor opened or closed. */
    void editing(boolean on);
    /** The controller changed: to the core. */
    void send();
    /** R3 of the touch controls went down or up: the graphics capture. */
    void r3(boolean down);
    /** ROLL went down or up: the dodge key (tapped the dodge, held the crouch). */
    void dodge(boolean down);
    /** HIT: the fists' next blow. */
    void melee();
    /** DUCK: the crouch. */
    void crouch();
    /** A zoom button (the editor's + or -) went down or up: 1 in, -1 out (CoreBridge.zoom while held). */
    void zoom(int direction, boolean down);
  }

  /** The key of the saved layout (RetroTouch keeps the player's layout under it). */
  static final String LAYOUT_ID = "cubeevil4";
  /** RetroTouch's keys of the style (before skins) and of the skin chosen, in TouchLayoutFile.PREFS. */
  static final String STYLE_KEY = "button_style_" + LAYOUT_ID, SKIN_KEY = "button_skin_" + LAYOUT_ID;

  private final RetroTouchView view;
  private final CoreTouch touch;
  private final CoreInput input;
  private final Host host;
  private final int[] where = new int[2];
  private final TouchShowRule rule = new TouchShowRule();
  private boolean shown, editing, quiet, first = true;
  // L's and R's width over height in the ICONS style on this screen (TouchStyle.shoulderAspect); `reshape`: to
  // build the layout again with it once the editor closes
  private float shoulder = TouchStyle.SHOULDER_ASPECT;
  private boolean reshape;
  // the camera cutout's safe insets {left, top, right, bottom} and the view's size (the whole window since 0.99.17):
  // the default layout lies in the safe area, a layout of before 0.99.17 is written for the camera's side (TouchFrame)
  private final int[] safe = new int[4];
  private int width, height;
  // the devices counted as controllers at the last update, for the log
  private String devices = "";

  // a PC or a Chromebook (ChromeOS runs Android apps in ARC): "Suppress" hides the controls there (TouchShowRule.counts)
  private final boolean pc;

  /** mode: the menu's setting (TouchShowRule.AUTO, FORCE, SUPPRESS). */
  TouchControls(Context context, CoreInput input, int mode, Host host) {
    this.host = host;
    this.input = input;
    pc = pcDevice(context);
    rule.setMode(mode);
    touch = new CoreTouch(input, this);
    view = new RetroTouchView(context);
    // the game's surface keeps the focus (the controller's keys)
    view.setFocusable(false);
    // shown by the controllers present, not hidden for a while by their keys
    view.setAutoHideOnController(false);
    // RE's style without skins (the base of the RE skin)
    view.setAvailableButtonStyles(RetroTouchButtonStyle.ICONS);
    view.setDefaultButtonStyle(TouchStyle.DEFAULT_BUTTON_STYLE);
    // the move stick, the C stick, the aim and the knife stick in one layout (RetroTouch 1.0.0-beta.12; before it two)
    view.setMaxSticks(CoreTouch.MAX_STICKS);
    // the actions with RE's labels and icons (every skin sets its own content on top), the C, aim and knife sticks as
    // analog sticks of their own (RetroTouch's stick action)
    for (int i = 0; i < CoreTouch.ACTIONS.length; i++) {
      String action = CoreTouch.ACTIONS[i];
      if (CoreTouch.isStick(action)) view.registerStickAction(action, CoreTouch.LABELS[i], null, TouchStyle.icon(action));
      else view.registerAction(action, CoreTouch.LABELS[i], null, TouchStyle.icon(action));
    }
    view.setDefaultColors(TouchStyle.COLOURS);
    registerSkins();
    view.setDefaultSkin(TouchStyle.IDS[TouchStyle.DEFAULT_LOOK]);
    // the old GC style becomes the GC skin (before the layout: RetroTouch reads the saved skin with it)
    migrateOldGc(prefs());
    addMoves(prefs());
    view.setGameplayLayout(layout(shoulder));
    Log.i(CoreActivity.TAG, "touch controls: skin " + view.getSkin());
    view.setSkinListener(skin -> Log.i(CoreActivity.TAG, "touch controls: skin " + skin + " (editor)"));
    // L and R as wide as the screen has room for next to the gear (4:3); the layouts for the view's size (TouchFrame)
    view.addOnLayoutChangeListener((v, left, top, right, bottom, oldLeft, oldTop, oldRight, oldBottom) -> {
      float aspect = TouchStyle.shoulderAspect(right - left, bottom - top, v.getResources().getDisplayMetrics().density);
      final boolean sized = right - left != width || bottom - top != height;
      if (aspect == shoulder && !sized) return;
      shoulder = aspect;
      width = right - left;
      height = bottom - top;
      if (editing) reshape = true;
      else reshape();
    });
    view.setMode(RetroTouchMode.OFF);  // hidden until update() decides
    view.setListener(new Listener() {
      @Override public void onStick(String action, float x, float y) {
        touch.stick(action, x, y);
        host.send();
      }

      // a finger on a stick and off it again (RetroTouch 1.0.0-beta.12): the aim and knife sticks hold R and L
      @Override public void onStickDown(String action) {
        touch.stickDown(action);
        host.send();
      }

      @Override public void onStickUp(String action) {
        touch.stickUp(action);
        host.send();
      }

      @Override public void onAction(String action, boolean pressed) {
        touch.action(action, pressed);
        host.send();
      }

      @Override public void onMove(float x, float y) {
        touch.move(x, y);
        host.send();
      }

      @Override public void onLook(float dx, float dy) {
        touch.look(dx, dy);
        host.send();
      }

      @Override public void onEditorStateChanged(boolean on) {
        editing = on;
        touch.reset();
        // RetroTouch saved its layout as it closed: an old layout the player changed is the whole window's now, the
        // default saved as it is follows the camera again (TouchFrame)
        if (!on) {
          final String what = TouchFrame.afterEditor(prefs(), windowDefaults().toJson());
          if (!what.isEmpty()) Log.i(CoreActivity.TAG, "touch controls: " + what);
        }
        if (!on && reshape) reshape();
        Log.i(CoreActivity.TAG, "touch controls: editor " + (on ? "open, the game stands" : "closed"));
        host.editing(on);
        host.send();
      }
    });
    update();
  }

  /** RetroTouch's callbacks, those of its sticks other than the move stick (the C, aim and knife sticks) and the
   *  fingers on its sticks (RetroTouch calls the last on a listener that implements RetroTouchStickTouchListener). */
  private abstract static class Listener extends RetroTouchAdapter
      implements RetroTouchStickListener, RetroTouchStickTouchListener {}

  /** The four skins for L's and R's width on this screen (the same IDs again: RetroTouch replaces them in place). */
  private void registerSkins() {
    for (com.ast.retrotouch.RetroTouchSkin skin : TouchStyle.skins(shoulder)) view.registerSkin(skin);
  }

  /**
   * A player of the old GC style (RetroTouch's style LABELS, saved before skins) without a skin chosen yet: the GC skin
   * (written before RetroTouch reads its key, or set at once when the layout is already loaded). True when it did.
   */
  static boolean migrateOldGc(android.content.SharedPreferences p) {
    if (p.contains(SKIN_KEY) || !"LABELS".equals(p.getString(STYLE_KEY, null))) return false;
    p.edit().putString(SKIN_KEY, TouchStyle.IDS[TouchStyle.GC]).apply();
    Log.i(CoreActivity.TAG, "touch controls: the old GC style becomes the GC skin");
    return true;
  }

  /** The skin shown (TouchStyle.RE .. XBOX; the app menu's "Button style"). */
  int look() { return TouchStyle.look(view.getSkin()); }

  /** The app menu's "Button style": a skin at once (RetroTouch saves the choice). */
  void setLook(int which) {
    view.setSkin(TouchStyle.IDS[TouchStyle.valid(which)]);
    Log.i(CoreActivity.TAG, "touch controls: skin " + view.getSkin() + " (app menu)");
  }

  /** The default layout again with L's and R's aspect for this screen (the saved layout read again with it). */
  private void reshape() {
    reshape = false;
    frame();
    quietly(() -> view.setGameplayLayout(layout(shoulder, width, height, safe)));
    registerSkins();
    touch.reset();
    Log.i(CoreActivity.TAG, "touch controls: L and R " + shoulder + " times as wide as high (RE, GC)");
  }

  /**
   * The camera cutout's safe insets {left, top, right, bottom} of the window (CoreActivity, at each change: laid out,
   * turned by 180 degrees): the layouts again for the camera's side (TouchFrame), after the editor when it is open.
   */
  void setSafeInsets(int[] insets) {
    if (java.util.Arrays.equals(insets, safe)) return;
    System.arraycopy(insets, 0, safe, 0, 4);
    // RetroTouch 1.0.0-beta.11: its editor's bar, the "DRAG / Selected" line and the gear's default place keep clear of
    // the camera; the controls and their saved places are not touched
    view.setSafeInsets(safe[0], safe[1], safe[2], safe[3]);
    if (width <= 0 || height <= 0) return;  // the first layout does it
    if (editing) reshape = true;
    else reshape();
  }

  /** The safe insets the layouts follow now. */
  int[] safeInsets() { return safe.clone(); }

  /**
   * A layout saved before 0.99.17 kept once as the safe area's, and written for the camera's side now (TouchFrame);
   * RetroTouch reads it with the next setGameplayLayout.
   */
  private void frame() {
    if (width <= 0 || height <= 0) return;
    final android.content.SharedPreferences p = prefs();
    if (TouchFrame.migrate(p)) Log.i(CoreActivity.TAG, "touch controls: the layout saved before 0.99.17 kept as it was");
    if (TouchFrame.legacyApply(p, width, height, safe)) {
      Log.i(CoreActivity.TAG, "touch controls: the layout of before 0.99.17 at its places for the camera "
          + Cutout.side(safe) + " (" + width + "x" + height + ")");
      android.content.SharedPreferences.Editor e = p.edit();  // (written again from the old one, without them)
      for (Added a : ADDED) e.remove(a.key);
      e.apply();
    }
    addMoves(p);
  }

  /** A button of the mods that a layout of the player's own gets once: `key` is set when it was put in (taken out in the
   *  editor it stays out), `places` are tried in order, the first free of the other controls. */
  private static final class Added {
    final String action, key;
    final float size;
    final float[][] places;

    Added(String action, String key, float size, float[][] places) {
      this.action = action;
      this.key = key;
      this.size = size;
      this.places = places;
    }
  }

  private static final Added[] ADDED = {
      new Added(CoreTouch.DODGE, "cubeevil4_dodge_added", 0.10f, new float[][] {{0.69f, 0.68f}, {0.66f, 0.72f},
          {0.69f, 0.58f}, {0.60f, 0.76f}, {0.70f, 0.44f}, {0.58f, 0.60f}, {0.92f, 0.88f}, {0.56f, 0.88f}, {0.42f, 0.72f}}),
      new Added(CoreTouch.SLASH, "cubeevil4_slash_added", 0.11f, new float[][] {{0.915f, 0.89f}, {0.955f, 0.87f},
          {0.70f, 0.52f}, {0.69f, 0.32f}, {0.60f, 0.86f}, {0.58f, 0.56f}, {0.60f, 0.40f}, {0.56f, 0.74f}, {0.44f, 0.60f}}),
      new Added(CoreTouch.MELEE, "cubeevil4_melee_added", 0.105f, new float[][] {{0.68f, 0.49f}, {0.955f, 0.87f},
          {0.69f, 0.32f}, {0.70f, 0.52f}, {0.60f, 0.40f}, {0.58f, 0.56f}, {0.60f, 0.86f}, {0.56f, 0.24f}, {0.44f, 0.76f}}),
      new Added(CoreTouch.CROUCH, "cubeevil4_crouch_added", 0.08f, new float[][] {{0.585f, 0.74f}, {0.60f, 0.56f},
          {0.62f, 0.44f}, {0.56f, 0.88f}, {0.58f, 0.30f}, {0.42f, 0.80f}, {0.42f, 0.62f}, {0.34f, 0.56f}}),
  };

  /** The mods' buttons (ADDED) into a layout saved before there were any, each once. True when one was added. */
  static boolean addMoves(android.content.SharedPreferences p) {
    boolean any = false;
    for (Added a : ADDED) any |= add(p, a);
    return any;
  }

  private static boolean add(android.content.SharedPreferences p, Added a) {
    if (p.getBoolean(a.key, false)) return false;
    final String saved = TouchLayoutFile.saved(p);
    if (saved == null) return false;  // the default layout has it
    final String name = CoreTouch.label(a.action);
    try {
      final List<RetroTouchControl> all = new ArrayList<>(RetroTouchLayout.fromJson(saved).getControls());
      int buttons = 0;
      for (RetroTouchControl c : all) {
        if (a.action.equals(c.getActionId())) {
          p.edit().putBoolean(a.key, true).apply();
          return false;
        }
        if (c.getType() == RetroTouchControl.Type.BUTTON) buttons++;
      }
      final float wide = 16f / 9f;  // shares of the height; the narrower screens' width counts
      for (float[] at : a.places) {
        boolean free = buttons < RetroTouchLayout.MAX_BUTTONS;
        for (RetroTouchControl c : all) {
          if (c.getType() == RetroTouchControl.Type.LOOK_ZONE) continue;
          final double way = Math.hypot((c.getX() - at[0]) * wide, c.getY() - at[1]);
          free &= way > (Math.max(c.getWidth(), c.getHeight()) + a.size) * 0.5f;
        }
        if (!free) continue;
        all.add(RetroTouchControl.button(a.action, a.action, name, at[0], at[1], a.size));
        p.edit().putString(TouchLayoutFile.KEY, new RetroTouchLayout(LAYOUT_ID, all).toJson())
            .putBoolean(a.key, true).apply();
        Log.i(CoreActivity.TAG, "touch controls: " + name + " added to the player's layout at " + at[0] + ", " + at[1]);
        return true;
      }
      Log.i(CoreActivity.TAG, "touch controls: no free place for " + name + " in the player's layout (the editor has it)");
    } catch (org.json.JSONException | RuntimeException e) {
      Log.w(CoreActivity.TAG, "touch controls: " + name + " not added: " + e);
    }
    p.edit().putBoolean(a.key, true).apply();
    return false;
  }

  /** RetroTouch's preferences (TouchLayoutFile.PREFS). */
  private android.content.SharedPreferences prefs() {
    return view.getContext().getSharedPreferences(TouchLayoutFile.PREFS, Context.MODE_PRIVATE);
  }

  /** The default layout of this window: laid into the safe area of the camera's side now (what RESET gives). */
  RetroTouchLayout windowDefaults() { return layout(shoulder, width, height, safe); }

  /** The default layout in a safe area (the whole layout without insets): the centres move with the safe area. */
  static RetroTouchLayout layout(float shoulder, int width, int height, int[] safe) {
    if (!TouchFrame.moves(width, height, safe)) return layout(shoulder);
    List<RetroTouchControl> controls = new ArrayList<>();
    for (CoreTouch.Control c : CoreTouch.LAYOUT) {
      final float x = (float) TouchFrame.place(c.x, width, safe[0], safe[2]);
      final float y = (float) TouchFrame.place(c.y, height, safe[1], safe[3]);
      if (c.kind == CoreTouch.LOOK) {
        // the look zone: the same part of the safe area (its edge at the camera's strip)
        controls.add(RetroTouchControl.lookZone(c.id, x, y, (float) TouchFrame.extent(c.width, width, safe[0], safe[2]),
            (float) TouchFrame.extent(c.height, height, safe[1], safe[3])));
      } else {
        // round and shaped controls: their size (RetroTouch: the smaller of width x the view's width and height x its
        // height) is the height's in landscape, the same in both frames
        controls.add(control(c, x, y, shoulder));
      }
    }
    return new RetroTouchLayout(LAYOUT_ID, controls);
  }

  /**
   * The default layout. L, R, START and MENU carry their width over height (the skins' looks set their own), Z none
   * (its skin's counts). Shape and aspect are not part of
   * a saved layout: RetroTouch takes them from here by the control's id at every load.
   */
  private static RetroTouchLayout layout(float shoulder) {
    List<RetroTouchControl> controls = new ArrayList<>();
    for (CoreTouch.Control c : CoreTouch.LAYOUT) {
      if (c.kind == CoreTouch.LOOK) controls.add(RetroTouchControl.lookZone(c.id, c.x, c.y, c.width, c.height));
      else controls.add(control(c, c.x, c.y, shoulder));
    }
    return new RetroTouchLayout(LAYOUT_ID, controls);
  }

  /** A stick, a D-pad or a button of the default layout with its centre at x, y. */
  private static RetroTouchControl control(CoreTouch.Control c, float x, float y, float shoulder) {
    switch (c.kind) {
      case CoreTouch.STICK:
        return RetroTouchControl.moveStick(c.id, x, y, c.width);
      case CoreTouch.DPAD:
        return RetroTouchControl.dPad(c.id, x, y, c.width);
      default:
        return RetroTouchControl.button(c.id, c.action, CoreTouch.label(c.action), x, y, c.width, null,
            RetroTouchButtonShape.AUTO, TouchStyle.aspect(c.action, shoulder));
    }
  }

  /** The app's own layout, RetroTouch's "reset" (TouchLayoutFile: is the saved one the player's own?). */
  static RetroTouchLayout defaultLayout() { return layout(TouchStyle.SHOULDER_ASPECT); }

  /**
   * The saved layout again (after an import, TouchLayoutFile.apply): RetroTouch reads it from its preferences when it
   * shows a layout, now when the controls are shown, else the next time they are.
   */
  void reloadSaved() {
    frame();
    quietly(() -> view.setGameplayLayout(layout(shoulder, width, height, safe)));
    // the skin again too (a settings import brings the player's skin, or the style of a backup of before skins)
    final android.content.SharedPreferences p = prefs();
    migrateOldGc(p);
    view.setSkin(p.getString(SKIN_KEY, TouchStyle.IDS[TouchStyle.DEFAULT_LOOK]));
    touch.reset();
    Log.i(CoreActivity.TAG, "touch controls: the saved layout read again (" + (shown ? "shown" : "hidden") + ")");
  }

  /** A PC or a Chromebook: Android's "android.hardware.type.pc" (ChromeOS, desktop modes) or ChromeOS's ARC. */
  static boolean pcDevice(Context c) {
    try {
      android.content.pm.PackageManager pm = c.getPackageManager();
      return pm != null && (pm.hasSystemFeature("android.hardware.type.pc") || pm.hasSystemFeature("org.chromium.arc")
          || pm.hasSystemFeature("org.chromium.arc.device_management"));
    } catch (RuntimeException e) {
      return false;
    }
  }

  /** The keyboards (with letters) and mice or touchpads connected, one description each; "" when there is none. */
  static String keyboardMouseDevices() {
    StringBuilder out = new StringBuilder();
    for (int id : InputDevice.getDeviceIds()) {
      InputDevice d = InputDevice.getDevice(id);
      if (d == null) continue;
      final boolean touchpad = !d.isVirtual()
          && (d.getSources() & InputDevice.SOURCE_TOUCHPAD) == InputDevice.SOURCE_TOUCHPAD;
      if (!CoreActivity.keyboardDevice(d) && !CoreActivity.mouseDevice(d) && !touchpad) continue;
      if (out.length() > 0) out.append(", ");
      out.append(String.format(Locale.ROOT, "device %d \"%s\" sources 0x%x", id, d.getName(), d.getSources()));
    }
    return out.toString();
  }

  View view() { return view; }

  boolean shown() { return shown; }

  /**
   * The gamepads and joysticks connected (built-in, USB, Bluetooth), by RetroTouchControllers'
   * rule (the sources GAMEPAD or JOYSTICK), one description each; "" when there is none.
   */
  static String controllerDevices() {
    StringBuilder out = new StringBuilder();
    for (int id : InputDevice.getDeviceIds()) {
      InputDevice d = InputDevice.getDevice(id);
      if (d == null) continue;
      int sources = d.getSources();
      if ((sources & InputDevice.SOURCE_GAMEPAD) != InputDevice.SOURCE_GAMEPAD
          && (sources & InputDevice.SOURCE_JOYSTICK) != InputDevice.SOURCE_JOYSTICK) continue;
      if (out.length() > 0) out.append(", ");
      out.append(String.format(Locale.ROOT, "device %d \"%s\" vendor %04x product %04x sources 0x%x%s%s",
          id, d.getName(), d.getVendorId(), d.getProductId(), sources, d.isVirtual() ? " virtual" : "",
          Build.VERSION.SDK_INT < 29 ? "" : d.isExternal() ? " external" : " built-in"));
    }
    return out.toString();
  }

  /** The menu's setting "Touch Controls": TouchShowRule.AUTO, FORCE or SUPPRESS. */
  void setMode(int mode) {
    rule.setMode(mode);
    Log.i(CoreActivity.TAG, "touch controls: setting " + TouchShowRule.name(rule.mode()));
    update();
  }

  /** The menu's switch "Latch L and R": a tap keeps L or R pressed until the next tap (off: held while touched). */
  void setLatch(boolean on) { touch.setLatch(on); }

  /** The menu's switch "Latch B": a tap keeps B (run) pressed until the next tap (off: held while touched). */
  void setLatchB(boolean on) { touch.setLatchB(on); }

  /**
   * Shown or hidden by the controllers present, the setting and the last touch (twice a second,
   * when a device changes, after a touch or a controller's use).
   */
  void update() {
    meleeButton();
    String pads = controllerDevices();
    // (1.1.1) with "Suppress" a keyboard, a mouse or a Chromebook count too (TouchShowRule.counts)
    String others = rule.mode() == TouchShowRule.SUPPRESS ? keyboardMouseDevices() : "";
    String now = pads + (others.isEmpty() ? "" : (pads.isEmpty() ? "" : ", ") + others) + (pc ? " (a PC / Chromebook)" : "");
    boolean controller = TouchShowRule.counts(rule.mode(), !pads.isEmpty(), !others.isEmpty(), pc);
    boolean want = rule.shown(controller);
    boolean change = want != shown || first;
    if (!change && now.equals(devices)) return;
    first = false;
    devices = now;
    if (change) {
      shown = want;
      quietly(() -> view.setMode(want ? inTitle ? RetroTouchMode.NAVIGATION : RetroTouchMode.GAMEPLAY : RetroTouchMode.OFF));
      touch.reset();
    }
    String why = TouchShowRule.name(rule.mode()) + ", " + (!controller ? "no controller"
        : (pads.isEmpty() ? "a keyboard, a mouse or a PC (Suppress)" : "a controller is connected")
            + (rule.touched() && want ? ", the screen was touched" : "") + ": " + now);
    Log.i(CoreActivity.TAG, "touch controls " + (want ? "shown" : "hidden") + " (" + why + ")");
    if (change) host.send();
  }

  private boolean inTitle, withCard;
  /** What the title's menu takes: the moves, A, B, START and the app's menu. */
  private static final java.util.List<String> TITLE = java.util.Arrays.asList(CoreTouch.A, CoreTouch.B, CoreTouch.START, CoreTouch.MENU);
  /** The list of saved games takes two more: X deletes, Y tells more. */
  private static final java.util.List<String> CARD = java.util.Arrays.asList(CoreTouch.A, CoreTouch.B, CoreTouch.X, CoreTouch.Y, CoreTouch.START, CoreTouch.MENU);

  /**
   * The title's menu shows (DevJunior, 27.12.2026): of the player's own layout only what it takes, where he put it; the
   * others come back with the game (RetroTouch's second layout, never saved by itself).
   */
  void setTitle(boolean on) { setTitle(on, false); }
  void setTitle(boolean on, boolean card) {
    if ((on == inTitle && (!on || card == withCard)) || editing) return;
    if (on && inTitle) setTitle(false);  // (the few are taken from the player's whole layout, not from the other few)
    if (on) {
      if (!shown) return;
      List<RetroTouchControl> kept = new ArrayList<>();
      for (RetroTouchControl c : view.getCurrentLayout().getControls()) {
        if (c.getType() == RetroTouchControl.Type.BUTTON ? (card ? CARD : TITLE).contains(c.getActionId()) : c.getType() != RetroTouchControl.Type.LOOK_ZONE) kept.add(c.copy());
      }
      view.setNavigationLayout(new RetroTouchLayout(LAYOUT_ID + (card ? "card" : "title"), kept));
    }
    inTitle = on;
    withCard = card;
    view.setEditButtonVisible(!on);  // (its editor is for the whole layout)
    if (!shown) return;
    quietly(() -> view.setMode(on ? RetroTouchMode.NAVIGATION : RetroTouchMode.GAMEPLAY));
    touch.reset();
    host.send();
  }

  /** A controller's button or stick was used: hidden again (unless no controller or Force). */
  void controllerUsed() {
    if (rule.controller()) update();
  }

  /** Nothing held (the app's menu, focus lost, pause): RetroTouch forgets its fingers too. */
  void reset() {
    drags.clear();
    touch.reset();
    quietly(view::resetInputState);
  }

  private void quietly(Runnable r) {
    quiet = true;
    try {
      r.run();
    } finally {
      quiet = false;
    }
  }

  @Override public void select(boolean down) { host.select(down, !quiet); }

  @Override public void latched(String action, boolean on) { view.setActionLatched(action, on); }

  @Override public void r3(boolean down) { host.r3(down); }

  @Override public void reload() { CoreBridge.requestReload(); }
  @Override public void jog() { CoreBridge.toggleJog(); }
  @Override public void dodge(boolean down) { host.dodge(down); }
  @Override public void melee() { host.melee(); }
  @Override public void crouch() { host.crouch(); }
  @Override public void zoom(int direction, boolean down) { host.zoom(direction, down); }

  /** SLASH holds L this long: a tap for the game (at most 8 of its frames), at least two of them. */
  private static final long SLASH_MS = 90;

  @Override public void slashing() {
    view.postDelayed(() -> {
      touch.slashEnd();
      host.send();
    }, SLASH_MS);
  }

  /** HIT in the layout shown: the taps of L are the blade's (CoreInput.touchMelee). */
  private void meleeButton() {
    boolean has = false;
    if (shown) {
      for (RetroTouchControl c : view.getCurrentLayout().getControls()) has |= CoreTouch.MELEE.equals(c.getActionId());
    }
    input.touchMelee(has);
  }

  /** Before the window's touch event goes to the views (CoreActivity.dispatchTouchEvent). */
  void before(MotionEvent e) {
    if (shown) touch.beginEvent();
  }

  /** After it went through them: which finger looks, which stopped. */
  void after(MotionEvent e) {
    if (!shown) {
      // hidden by a controller: the end of a touch shows them (the next one plays)
      if (e.getActionMasked() == MotionEvent.ACTION_UP && rule.touch()) update();
      return;
    }
    int i = e.getActionIndex();
    switch (e.getActionMasked()) {
      case MotionEvent.ACTION_DOWN:
      case MotionEvent.ACTION_POINTER_DOWN:
        touch.fingerDown(e.getPointerId(i), inLookZone(e.getX(i), e.getY(i)));
        if (onDragButton(e.getX(i), e.getY(i))) drags.put(e.getPointerId(i), new float[] {e.getX(i), e.getY(i), 0});
        break;
      case MotionEvent.ACTION_MOVE:
        drag(e);
        break;
      case MotionEvent.ACTION_UP:
      case MotionEvent.ACTION_POINTER_UP:
        boolean looked = touch.looking();
        drags.remove(e.getPointerId(i));
        touch.fingerUp(e.getPointerId(i));
        if (looked) host.send();
        break;
      case MotionEvent.ACTION_CANCEL:
        drags.clear();
        touch.cancel();
        host.send();
        break;
      default:
        break;
    }
  }

  // the fingers holding a button in the look zone: where each was last (window pixels) and whether it looks already
  private final android.util.SparseArray<float[]> drags = new android.util.SparseArray<>();
  /** This way of a finger on a button (share of the view's shorter side) before it looks too: a tap never does. */
  private static final float DRAG_SLOP = 0.05f;

  /** The fingers that hold a button and slide: they turn the camera or the aim as in the look zone (CoreTouch.dragLook). */
  private void drag(MotionEvent e) {
    if (editing || drags.size() == 0) return;
    final float side = Math.min(view.getWidth(), view.getHeight());
    if (side <= 0) return;
    boolean moved = false;
    for (int i = 0; i < e.getPointerCount(); i++) {
      final float[] d = drags.get(e.getPointerId(i));
      if (d == null) continue;
      final float dx = (e.getX(i) - d[0]) / side, dy = (e.getY(i) - d[1]) / side;
      if (d[2] == 0) {
        if (Math.hypot(dx, dy) < DRAG_SLOP) continue;
        d[2] = 1;
        touch.dragLook(e.getPointerId(i));
      } else if (dx != 0 || dy != 0) {
        touch.look(dx, dy);
        moved = true;
      }
      d[0] = e.getX(i);
      d[1] = e.getY(i);
    }
    if (moved) host.send();
  }

  /** A point on a button of the look zone whose finger may look too: not the sticks, the D-pad, MENU or START. */
  private boolean onDragButton(float x, float y) {
    if (!inLookZone(x, y)) return false;
    view.getLocationInWindow(where);
    x -= where[0];
    y -= where[1];
    final int w = view.getWidth(), h = view.getHeight();
    for (RetroTouchControl c : view.getCurrentLayout().getControls()) {
      if (c.getType() != RetroTouchControl.Type.BUTTON || CoreTouch.isStick(c.getActionId())
          || CoreTouch.MENU.equals(c.getActionId()) || CoreTouch.START.equals(c.getActionId())) continue;
      final float half = Math.min(c.getWidth() * w, c.getHeight() * h) * 0.6f;
      if (Math.abs(x - c.getX() * w) <= half && Math.abs(y - c.getY() * h) <= half) return true;
    }
    return false;
  }

  /**
   * A point of the window on a shown control other than a look zone, or anywhere while the layout
   * is edited: a tap there is no tap on the picture (CoreActivity.watchTap).
   */
  boolean onControl(float x, float y) {
    if (!shown) return false;
    if (editing || view.getWidth() <= 0) return true;
    view.getLocationInWindow(where);
    x -= where[0];
    y -= where[1];
    int w = view.getWidth(), h = view.getHeight();
    for (RetroTouchControl c : view.getCurrentLayout().getControls()) {
      if (c.getType() == RetroTouchControl.Type.LOOK_ZONE) continue;
      float halfW = c.getWidth() * w * 0.5f, halfH = c.getHeight() * h * 0.5f;
      float cx = c.getX() * w, cy = c.getY() * h;
      if (x >= cx - halfW && x <= cx + halfW && y >= cy - halfH && y <= cy + halfH) return true;
    }
    return false;
  }

  /**
   * (1.1.7) The shown controls other than look zones as drawn, in the window's pixels (a square of the smaller of the
   * control's width and height: RetroTouch's round buttons and sticks); none while hidden or edited. The quick weapon
   * switch's label keeps clear of them (QuickWeaponLabel.avoid).
   */
  java.util.List<android.graphics.RectF> shownControls() {
    java.util.List<android.graphics.RectF> out = new ArrayList<>();
    if (!shown || editing || view.getWidth() <= 0) return out;
    view.getLocationInWindow(where);
    int w = view.getWidth(), h = view.getHeight();
    for (RetroTouchControl c : view.getCurrentLayout().getControls()) {
      if (c.getType() == RetroTouchControl.Type.LOOK_ZONE) continue;
      float half = Math.min(c.getWidth() * w, c.getHeight() * h) * 0.5f;
      float cx = where[0] + c.getX() * w, cy = where[1] + c.getY() * h;
      out.add(new android.graphics.RectF(cx - half, cy - half, cx + half, cy + half));
    }
    return out;
  }

  /** A point of the window inside a look zone of the current layout (as RetroTouch tests it). */
  private boolean inLookZone(float x, float y) {
    if (editing || view.getWidth() <= 0) return false;
    view.getLocationInWindow(where);
    x -= where[0];
    y -= where[1];
    int w = view.getWidth(), h = view.getHeight();
    for (RetroTouchControl c : view.getCurrentLayout().getControls()) {
      if (c.getType() != RetroTouchControl.Type.LOOK_ZONE) continue;
      float halfW = c.getWidth() * w * 0.5f, halfH = c.getHeight() * h * 0.5f;
      float cx = c.getX() * w, cy = c.getY() * h;
      if (x >= cx - halfW && x <= cx + halfW && y >= cy - halfH && y <= cy + halfH) return true;
    }
    return false;
  }
}
