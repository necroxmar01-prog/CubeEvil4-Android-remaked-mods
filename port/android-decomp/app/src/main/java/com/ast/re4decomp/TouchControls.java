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
 * CUBE (DevJunior, 27.12.2026) is drawn by the app itself (GlassScene) and has a layout of its own (swapSet).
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
  // the CUBE style's drawing over it (RetroTouch, unseen, still takes the fingers; its editor shows itself)
  private final GlassScene scene = new GlassScene();
  // a view for each control: one that changes is drawn again alone, one that only fades is not drawn again at all (until
  // 27.12.2026 every move of the thumb drew all of them, over the whole screen)
  private final android.widget.FrameLayout glass;
  private final List<Pane> panes = new ArrayList<>();
  private final java.util.Map<String, Long> until = new java.util.HashMap<>();
  private int level = GlassFade.FAINT;
  private boolean ticking;
  private float alpha = 1f;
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
    glass = new android.widget.FrameLayout(context);
    glass.setClipChildren(false);
    level = level(context.getSharedPreferences(CoreActivity.INPUT_PREFS, Context.MODE_PRIVATE));
    simple = simple(context.getSharedPreferences(CoreActivity.INPUT_PREFS, Context.MODE_PRIVATE));
    glass.setFocusable(false);
    glass.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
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
    firstLook(prefs());
    swapSet(prefs(), set());
    if (!cube()) addMoves(prefs());
    view.setGameplayLayout(layout(defaults(), shoulder));
    Log.i(CoreActivity.TAG, "touch controls: skin " + view.getSkin());
    view.setSkinListener(skin -> Log.i(CoreActivity.TAG, "touch controls: skin " + skin + " (editor)"));
    glassState();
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
        if (pressed) scene.held.add(action); else scene.held.remove(action);
        until.put(action, android.os.SystemClock.uptimeMillis() + GlassFade.LINGER);
        refresh();
        host.send();
      }

      @Override public void onMove(float x, float y) {
        touch.move(x, y);
        scene.stickX = x;
        scene.stickY = y;
        until.put("", android.os.SystemClock.uptimeMillis() + GlassFade.LINGER);
        refresh();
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
        if (!on && (swapSet(prefs(), set()) || reshape)) reshape();  // (its style button may have changed the style)
        glassState();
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

  // ------------------------------------------------------------------ the CUBE style (DevJunior's drawing, 27.12.2026)

  /** Whose layout RetroTouch's keys hold: "cube" the CUBE style's, else that of the other styles. */
  static final String SET_KEY = TouchLayoutFile.KEY + "_set";
  private static final String[] SET = {TouchLayoutFile.KEY, TouchLayoutFile.EDITOR_KEY, TouchFrame.SAFE, TouchFrame.SAFE_EDITOR,
      TouchFrame.WROTE, TouchFrame.WROTE_EDITOR};

  /** The CUBE style is chosen. */
  private boolean cube() {
    return TouchStyle.look(prefs().getString(SKIN_KEY, TouchStyle.IDS[TouchStyle.DEFAULT_LOOK])) == TouchStyle.CUBE;
  }

  /** The menu's "Controls" of the CUBE style (31.12.2026): the few buttons with letters (the default), or all with their names. */
  static final String SIMPLE = "touchSimple";

  static boolean simple(android.content.SharedPreferences input) { return input.getBoolean(SIMPLE, true); }

  private boolean simple;

  /** The few buttons show in play. */
  boolean few() { return shown && simple && cube(); }

  /** Whose layout belongs to the style chosen: "cube" with all its buttons, "few" with the letters, "" the other styles. */
  private String set() { return !cube() ? "" : simple ? "few" : "cube"; }

  void setSimple(boolean on) {
    if (on == simple) return;
    simple = on;
    if (swapSet(prefs(), set())) reshape();
    glassState();
    meleeButton();
  }

  /** Who arranged his buttons before there was CUBE and never chose a style keeps RE and his arrangement. */
  static void firstLook(android.content.SharedPreferences p) {
    if (p.contains(SKIN_KEY) || p.contains(SET_KEY) || p.getString(TouchLayoutFile.KEY, null) == null) return;
    p.edit().putString(SKIN_KEY, TouchStyle.IDS[TouchStyle.RE]).commit();
  }

  /**
   * CUBE has other buttons at other places: its layout and that of the other styles are kept apart, each comes back as the
   * player left it. True when they changed places (RetroTouch must read its layout again).
   */
  static boolean swapSet(android.content.SharedPreferences p, String is) {
    final String was = p.getString(SET_KEY, "");
    if (was.equals(is)) return false;
    final android.content.SharedPreferences.Editor e = p.edit().putString(SET_KEY, is);
    for (String key : SET) {
      final String mine = p.getString(key, null), other = p.getString(key + "_of_" + is, null);
      if (mine != null) e.putString(key + "_of_" + was, mine); else e.remove(key + "_of_" + was);
      if (other != null) e.putString(key, other); else e.remove(key);
      e.remove(key + "_of_" + is);
    }
    e.commit();
    Log.i(CoreActivity.TAG, "touch controls: the layout of " + ("few".equals(is) ? "the CUBE style's few buttons" : "cube".equals(is) ? "the CUBE style" : "the other styles"));
    return true;
  }

  /** The default layout of the style chosen. */
  private CoreTouch.Control[] defaults() { return !cube() ? CoreTouch.LAYOUT : simple ? CoreTouch.SIMPLE_LAYOUT : CoreTouch.GLASS_LAYOUT; }

  /** What CUBE is drawn on, over view() (CoreActivity). */
  View glass() { return glass; }

  /** The recording mode: nothing drawn, the fingers still taken. */
  void setAlpha(float a) {
    alpha = a;
    glassState();
  }

  /** Photo mode: nothing there. */
  void setHidden(boolean hidden) {
    view.setVisibility(hidden ? View.GONE : View.VISIBLE);
    glass.setVisibility(hidden ? View.GONE : View.VISIBLE);
  }

  /** The menu's "Buttons on screen" (GlassFade.ALL, FAINT; 2 was "Few" for a few hours); before 28.12.2026 a switch. */
  static final String LEVEL = "touchButtons", CLEAN = "touchClean";

  static int level(android.content.SharedPreferences p) {
    return p.getInt(LEVEL, p.getBoolean(CLEAN, true) ? GlassFade.FAINT : GlassFade.ALL) == GlassFade.ALL ? GlassFade.ALL : GlassFade.FAINT;
  }

  void setLevel(int to) {
    level = to;
    build();
  }

  private boolean glassOn() { return shown && !editing && TouchStyle.look(view.getSkin()) == TouchStyle.CUBE; }

  private void glassState() {
    final boolean on = glassOn();
    touch.setSimple(simple && cube() && !inTitle && shows == CoreTouch.PLAY);  // (also when the style was changed)
    view.setAlpha(on ? 0f : alpha);
    view.setWillNotDraw(on);  // (unseen: nothing to draw)
    glass.setAlpha(on ? alpha : 0f);
    build();
    if (on && !ticking) {
      ticking = true;
      glass.postDelayed(tick, TICK);
    }
  }

  private static final long TICK = 150;
  /** Lets the controls go faint again a while after their use, seven times a second while they show. */
  private final Runnable tick = new Runnable() {
    @Override public void run() {
      ticking = glassOn() && glass.isAttachedToWindow();
      if (!ticking) return;
      refresh();
      glass.postDelayed(this, TICK);
    }
  };

  /** One control's (or, without a spot, the gear's) view, as large as its drawing. */
  private final class Pane extends View {
    final GlassScene.Spot spot;
    final float left, top, size;
    String state = "";
    float to = 1f;

    Pane(Context context, GlassScene.Spot spot, float x, float y, float r, float size) {
      super(context);
      this.spot = spot;
      this.size = size;
      final float side = r * 1.24f + 2, up = r * 1.06f + 2, down = r * 1.06f + 2 + (spot != null && spot.kind == CoreTouch.BUTTON ? size * 1.7f : 0);
      left = (float) Math.floor(x - side);
      top = (float) Math.floor(y - up);
      final android.widget.FrameLayout.LayoutParams at = new android.widget.FrameLayout.LayoutParams(
          (int) Math.ceil(side * 2) + 1, (int) Math.ceil(up + down) + 1, android.view.Gravity.LEFT | android.view.Gravity.TOP);
      at.leftMargin = (int) left;
      at.topMargin = (int) top;
      setLayoutParams(at);
      setLayerType(LAYER_TYPE_HARDWARE, null);  // (its strength is a matter of the layer: no drawing)
      setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
    }

    @Override protected void onDraw(android.graphics.Canvas c) {
      c.translate(-left, -top);
      if (spot == null) scene.drawGear(c);
      else scene.draw(c, spot, size, TouchControls.this::glassName);
    }
  }

  /** The views for the layout shown now. */
  private void build() {
    glass.removeAllViews();
    panes.clear();
    final int w = view.getWidth(), h = view.getHeight();
    if (w <= 0 || h <= 0 || !glassOn()) return;
    final float size = GlassScene.nameSize(h);
    for (RetroTouchControl k : view.getCurrentLayout().getControls()) {
      if (k.getType() == RetroTouchControl.Type.LOOK_ZONE) continue;
      final boolean pad = k.getType() == RetroTouchControl.Type.D_PAD, button = k.getType() == RetroTouchControl.Type.BUTTON;
      final String action = k.getActionId() == null || !button && !CoreTouch.isStick(k.getActionId()) ? "" : k.getActionId();
      final int kind = pad ? CoreTouch.DPAD : !button || CoreTouch.isStick(action) ? CoreTouch.STICK : CoreTouch.BUTTON;
      final float x = k.getX() * w, y = k.getY() * h, r = Math.min(k.getWidth() * w, k.getHeight() * h) * 0.5f;
      add(new Pane(glass.getContext(), new GlassScene.Spot(kind, action, x, y, r,
          k.getOpacity() / (kind == CoreTouch.STICK ? 0.45f : 0.58f)), x, y, r, size));
    }
    gear(w, h);
    if (scene.gearR > 0) add(new Pane(glass.getContext(), null, scene.gearX, scene.gearY, scene.gearR, size));
    for (Pane p : panes) p.to = -1;  // (at once as it should be, not from whole to weak)
    built = true;
    refresh();
    built = false;
  }
  private boolean built;

  private void add(Pane p) {
    panes.add(p);
    glass.addView(p);
  }

  /** Each control as it is now: drawn again when its look changed, stronger or weaker as GlassFade says. */
  private void refresh() {
    if (panes.isEmpty()) return;
    scene.aiming = input.touchHeld(CoreInput.GC_L | CoreInput.GC_R);
    scene.title = inTitle;
    scene.scene = shows;
    scene.simple = simple;
    final boolean read = inTitle || CoreTouch.read(shows, prompt);
    final long now = android.os.SystemClock.uptimeMillis();
    for (Pane p : panes) {
      if (p.spot == null) {
        fade(p, GlassFade.of(false, read, level), false);
        continue;
      }
      final String action = p.spot.action, state = scene.state(p.spot);
      if (!state.equals(p.state)) {
        p.state = state;
        p.invalidate();
      }
      final boolean touched = p.spot.kind == CoreTouch.DPAD ? touched(CoreTouch.UP, now) || touched(CoreTouch.DOWN, now) || touched(CoreTouch.LEFT, now) || touched(CoreTouch.RIGHT, now)
          : action.isEmpty() ? scene.stickX != 0 || scene.stickY != 0 || touched("", now) : touched(action, now);
      fade(p, GlassFade.of(touched || scene.latched.contains(action), read, level), touched);
    }
  }

  private boolean touched(String action, long now) {
    final Long t = until.get(action);
    return scene.held.contains(action) || t != null && now < t;
  }

  private void fade(Pane p, float to, boolean now) {
    if (Math.abs(p.to - to) < 0.01f) return;
    p.to = to;
    p.animate().cancel();
    if (now || built) p.setAlpha(to);
    else p.animate().alpha(to).setDuration(180).start();
  }

  /** Where RetroTouch has its gear (RetroTouchView.gearRect). */
  private void gear(int w, int h) {
    scene.gearR = 0;
    if (inTitle || shows != CoreTouch.PLAY) return;
    final float dp = view.getResources().getDisplayMetrics().density;
    double x = Double.NaN, y = Double.NaN, scale = 0.75;
    try {
      final org.json.JSONObject e = new org.json.JSONObject(prefs().getString(TouchLayoutFile.EDITOR_KEY, "{}"));
      x = e.optDouble("settings_x");
      y = e.optDouble("settings_y");
      scale = e.optDouble("settings_scale", scale);
    } catch (org.json.JSONException damaged) {
      // (RetroTouch's defaults too)
    }
    final float size = (float) (Math.max(38f * dp, Math.min(52f * dp, Math.min(w, h) * 0.105f)) * scale);
    scene.gearX = Double.isNaN(x) ? w - safe[2] - 10f * dp - size / 2 : (float) x * w;
    scene.gearY = Double.isNaN(y) ? safe[1] + 10f * dp + size / 2 : (float) y * h;
    scene.gearR = size / 2;
  }

  /** What a button does in what the game shows (CoreTouch.scene); 0: its letter says it (a prompt). */
  static int sceneName(int scene, int prompt, String action) {
    if (CoreTouch.MENU.equals(action)) return R.string.ingame_glass_menu;
    if (prompt != 0 && CoreTouch.read(scene, prompt) && !CoreTouch.read(scene, 0)) return 0;
    switch (action) {
      case CoreTouch.A: return scene == CoreTouch.MAP ? R.string.ingame_glass_zoom : scene == CoreTouch.RADIO ? R.string.ingame_glass_next : R.string.ingame_glass_accept;
      case CoreTouch.B: return scene == CoreTouch.BINOCULARS ? R.string.ingame_glass_leave : R.string.ingame_glass_back;
      case CoreTouch.X: return scene == CoreTouch.MAP ? R.string.ingame_glass_marks : scene == CoreTouch.CARD ? R.string.ingame_glass_delete : R.string.ingame_glass_move;
      case CoreTouch.Y: return scene == CoreTouch.CARD ? R.string.ingame_glass_details : R.string.ingame_glass_close;
      case CoreTouch.L: case CoreTouch.R: return R.string.ingame_glass_rotate;
      case CoreTouch.Z: return R.string.ingame_glass_sort;
      case CoreTouch.START: return R.string.ingame_glass_skip;
      default: return 0;
    }
  }

  private String glassName(String action, boolean aiming) {
    final int id;
    if (shows != CoreTouch.PLAY) {
      id = sceneName(shows, prompt, action);
      return id == 0 ? "" : view.getContext().getString(id);
    }
    switch (action) {
      case CoreTouch.A: id = R.string.ingame_glass_act; break;
      case CoreTouch.B: id = R.string.ingame_glass_run; break;
      case CoreTouch.X: return "ASHLEY";
      case CoreTouch.Y: id = R.string.ingame_glass_case; break;
      case CoreTouch.Z: id = R.string.ingame_glass_map; break;
      case CoreTouch.L: id = R.string.ingame_glass_knife; break;
      case CoreTouch.R: id = R.string.ingame_glass_aim; break;
      case CoreTouch.FIRE: id = aiming ? R.string.ingame_glass_fire : R.string.ingame_glass_hit; break;
      case CoreTouch.MELEE: id = R.string.ingame_glass_hit; break;
      case CoreTouch.SLASH: id = R.string.ingame_glass_parry; break;
      case CoreTouch.RELOAD: id = R.string.ingame_glass_reload; break;
      case CoreTouch.DODGE: id = R.string.ingame_glass_dodge; break;
      case CoreTouch.CROUCH: id = R.string.ingame_glass_duck; break;
      case CoreTouch.JOG: id = R.string.ingame_glass_jog; break;
      case CoreTouch.START: id = R.string.ingame_glass_pause; break;
      case CoreTouch.MENU: id = R.string.ingame_glass_menu; break;
      default: return "";
    }
    return view.getContext().getString(id);
  }

  /** The skin shown (TouchStyle.RE .. XBOX; the app menu's "Button style"). */
  int look() { return TouchStyle.look(view.getSkin()); }

  /** The app menu's "Button style": a skin at once (RetroTouch saves the choice). */
  void setLook(int which) {
    view.setSkin(TouchStyle.IDS[TouchStyle.valid(which)]);
    if (swapSet(prefs(), set())) reshape();
    glassState();
    Log.i(CoreActivity.TAG, "touch controls: skin " + view.getSkin() + " (app menu)");
  }

  /** The default layout again with L's and R's aspect for this screen (the saved layout read again with it). */
  private void reshape() {
    reshape = false;
    frame();
    quietly(() -> view.setGameplayLayout(windowDefaults()));
    registerSkins();
    touch.reset();
    glassState();
    glass.post(glass::requestLayout);  // (asked for within the window's own layout: once more after it)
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
    if (!cube()) addMoves(p);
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
  RetroTouchLayout windowDefaults() { return layout(defaults(), shoulder, width, height, safe); }

  /** The default layout in a safe area (the whole layout without insets): the centres move with the safe area. */
  static RetroTouchLayout layout(float shoulder, int width, int height, int[] safe) {
    return layout(CoreTouch.LAYOUT, shoulder, width, height, safe);
  }

  private static RetroTouchLayout layout(CoreTouch.Control[] all, float shoulder, int width, int height, int[] safe) {
    if (!TouchFrame.moves(width, height, safe)) return layout(all, shoulder);
    List<RetroTouchControl> controls = new ArrayList<>();
    for (CoreTouch.Control c : all) {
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
  private static RetroTouchLayout layout(CoreTouch.Control[] all, float shoulder) {
    List<RetroTouchControl> controls = new ArrayList<>();
    for (CoreTouch.Control c : all) {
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
  static RetroTouchLayout defaultLayout() { return layout(CoreTouch.LAYOUT, TouchStyle.SHOULDER_ASPECT); }

  /**
   * The saved layout again (after an import, TouchLayoutFile.apply): RetroTouch reads it from its preferences when it
   * shows a layout, now when the controls are shown, else the next time they are.
   */
  void reloadSaved() {
    frame();
    quietly(() -> view.setGameplayLayout(windowDefaults()));
    // the skin again too (a settings import brings the player's skin, or the style of a backup of before skins)
    final android.content.SharedPreferences p = prefs();
    migrateOldGc(p);
    firstLook(p);
    view.setSkin(p.getString(SKIN_KEY, TouchStyle.IDS[TouchStyle.DEFAULT_LOOK]));
    if (swapSet(p, set())) reshape();
    glassState();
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
      quietly(() -> view.setMode(want ? inTitle || laid ? RetroTouchMode.NAVIGATION : RetroTouchMode.GAMEPLAY : RetroTouchMode.OFF));
      glassState();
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
    if (on) setScene(CoreTouch.PLAY, 0);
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
    glassState();
    touch.reset();
    host.send();
  }

  // what the game shows, its prompt, and whether the buttons for it are laid out (the CUBE style only)
  private int told, shows, prompt;
  private boolean laid;

  /**
   * What the game shows now (CoreBridge.touchScene; `asked` the GameCube buttons of a quick-time prompt): the CUBE style's
   * few buttons for it, named by what they do, in place of the player's own, which come back with the play as they were. The
   * other styles keep theirs, whose letters are those the game names. No style latches a button meanwhile.
   */
  void setScene(int now, int asked) {
    if (editing || inTitle || now == told && asked == prompt) return;
    final CoreTouch.Control[] own = cube() && width > 0 ? CoreTouch.scene(now, asked) : null;
    final boolean same = own == null && !laid || own != null && laid && now == told && !(now == CoreTouch.SCENE || now == CoreTouch.SCENE_KEPT);
    if (now != told) Log.i(CoreActivity.TAG, "touch controls: for " + now + (own != null ? ", its own buttons" : ""));
    touch.setPlain(now != CoreTouch.PLAY);
    prompt = asked;
    touch.setPrompt(asked);
    shows = own != null ? now : CoreTouch.PLAY;
    told = now;
    if (same) return;
    if (own != null) view.setNavigationLayout(new RetroTouchLayout(LAYOUT_ID + "scene", layout(own, shoulder, width, height, safe).getControls()));
    laid = own != null;
    view.setEditButtonVisible(!laid);  // (its editor is for the player's own layout)
    if (!shown) return;
    quietly(() -> {
      if (laid) view.setMode(RetroTouchMode.GAMEPLAY);  // (from one of them to the next)
      view.setMode(laid ? RetroTouchMode.NAVIGATION : RetroTouchMode.GAMEPLAY);
    });
    scene.held.clear();
    scene.stickX = scene.stickY = 0;
    until.clear();
    touch.reset();
    glassState();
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
    scene.held.clear();
    scene.stickX = scene.stickY = 0;
    until.clear();
    refresh();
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

  @Override public void latched(String action, boolean on) {
    view.setActionLatched(action, on);
    if (on) scene.latched.add(action); else scene.latched.remove(action);
    refresh();
  }

  @Override public void r3(boolean down) { host.r3(down); }

  @Override public void reload() { CoreBridge.requestReload(); }
  @Override public void jog() { CoreBridge.toggleJog(); }
  @Override public void dodge(boolean down) { host.dodge(down); }
  @Override public void melee() { host.melee(); }
  @Override public void crouch() { host.crouch(); }
  @Override public void after(int ms, Runnable then) {
    view.postDelayed(() -> {
      then.run();
      host.send();
    }, ms);
  }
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
      for (RetroTouchControl c : view.getCurrentLayout().getControls()) has |= CoreTouch.MELEE.equals(c.getActionId()) || CoreTouch.FIRE.equals(c.getActionId());
      has |= few();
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
  private static final float DRAG_SLOP = 0.08f;  // (0.05 until 28.12.2026: the thumb that presses the aim rolled past it)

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
