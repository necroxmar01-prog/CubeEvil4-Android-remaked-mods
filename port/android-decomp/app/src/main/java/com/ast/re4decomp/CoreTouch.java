package com.ast.re4decomp;

import java.util.HashSet;
import java.util.Set;

/**
 * The touch controls of the core mode (RetroTouch, decision of the project
 * owner, 19.10.2026): its callbacks become GameCube controller 0, a device of
 * CoreInput of its own. Independent of Android and RetroTouch so the host
 * tests can check it (tests/CoreTouchTests.java); TouchControls puts RetroTouch
 * on the screen and calls this class.
 *
 * One button per controller function with its label (A, B, X, Y, Z, L, R,
 * START), the D-pad (also for the game's menus), the move stick as the control
 * stick and the right look zone as the C stick (decision of the project owner,
 * 19.10.2026); MENU is the app's SELECT (pressed: the app's menu, held for a
 * second: the game's debug menu). L and R are held while the finger is on
 * them, as real buttons; with the menu's "Latch L and R" (setLatch) a tap keeps
 * them pressed until the next tap: one thumb cannot hold R (ready the weapon)
 * and tap A (fire). Latching was the only way until 20.10.2026; since then a
 * switch, off unless chosen (decision of the project owner). "Latch B"
 * (setLatchB, wish of the project owner, 22.10.2026) does the same for B: a
 * tap keeps B (run) pressed, so Leon runs without a finger on B.
 *
 * The look zone reports how far a finger moved, not where it is. The C stick
 * is the way the finger went since it went down (LOOK_RANGE of the screen's
 * shorter side tilts it fully; a longer way moves the centre along) and goes
 * back when the finger lifts. RetroTouch does not say which finger looks, so
 * TouchControls names the fingers that went down inside the look zone without
 * pressing a control (fingerDown).
 *
 * The C stick can also be an analog stick of its own (wish of the project
 * owner, 26.10.2026; until then four buttons C-up .. C-right): the editor's
 * ADD, then ACTION to "C" (RetroTouch's stick action, 1.0.0-beta.7), in the
 * GameCube's yellow. It does what the look zone does; the further tilt wins.
 *
 * Two more sticks the editor adds (1.0, a player's wish that the project owner took, 16.11.2026): the aim stick
 * holds R and the knife stick holds L while a finger is on them, also resting in their centre, and their tilt is the
 * control stick, which aims (the weapon, the knife, the scope) while R or L is held. The other thumb fires with A.
 * Since RetroTouch 1.0.0-beta.12 its onStickDown and onStickUp say when a finger is on a stick (stickDown, stickUp:
 * before the stick's first report, after its last, also when its layout changes under the finger); its reports
 * (onStick) only tilt. Until then the app told by the touch event in which a stick's first report came, because
 * RetroTouch reports a finger in a stick's centre as (0, 0), the same as its release, and centres its sticks when its
 * layout loads. A layout holds the move stick, the C stick and both of these (MAX_STICKS; RetroTouch allowed two
 * before beta.12). L and R of the buttons and of these sticks add up: either keeps it held. The control stick is the
 * move stick or the aim stick, whichever tilts further.
 */
final class CoreTouch {
  // the actions registered with RetroTouch (the layout's contract: lower case, never renamed)
  static final String A = "a", B = "b", X = "x", Y = "y", Z = "z", L = "l", R = "r",
      START = "start", MENU = "menu", R3 = "r3",
      // reload without aiming (with "Move while aiming", wish of DevJunior, 08.11.2026, as in the remake): the
      // core's own request (Host.reload, CoreBridge.requestReload), not R + B, so that it also reloads while B
      // runs (runtime/free_move.cpp, patch 0900). In the default layout left of B, and in the editor's ACTION
      // right after B (the editor's cycle had it last, after the C stick, where it was not found)
      RELOAD = "reload",
      // the jog of the remake's movements (wish of DevJunior, 21.11.2026: "the jog button for the touch controls"): each
      // press toggles walking and jogging, as L3 on a controller (CoreBridge.toggleJog); in the default layout right of
      // the move stick, in the editor's ACTION after RLOAD
      JOG = "jog",
      // the mods' dodge (DevJunior, 22.12.2026: "hay que mejorar los controles táctiles"): tapped the dodge (running or
      // jogging the roll), held the crouch, as the controller's dodge key (CoreActivity.dodgeKey)
      DODGE = "dodge",
      // the mods' melee (DevJunior, 22.12.2026: "no tengo un botón para hacer el ataque mele con el cuchillo o hacha"):
      // HIT the fists' next blow (a kick, the shoulder charge while running, the stomp on one lying; CoreBridge.fistsPress),
      // SLASH a tap of L, the knife's or the hatchet's combo and the parry, DUCK the crouch at once
      MELEE = "melee", SLASH = "slash", CROUCH = "crouch",
      // the CUBE style's large button (DevJunior's drawing, 27.12.2026: FIRE and INTERACT apart): A while a gun or the
      // knife is up, else HIT's blow; A stays what it is, the game's action
      FIRE = "fire",
      // the C stick as an analog stick the editor adds (RetroTouch's stick action, registerStickAction)
      C_STICK = "cstick",
      // the aim stick (R held, its tilt aims) and the knife stick (L held), sticks the editor adds (1.0)
      AIM_STICK = "aimstick", KNIFE_STICK = "knifestick",
      // zoom in and out (0.99.15, GitHub #247: on touch the scope could only zoom by the look zone or a C stick):
      // buttons the editor adds, as the mouse wheel's notches while held (CoreBridge.zoom), the scope and the
      // binoculars only; not in the default layout
      ZOOM_IN = "zoomin", ZOOM_OUT = "zoomout";
  // the D-pad's directions (RetroTouchNavigation)
  static final String UP = "nav_up", DOWN = "nav_down", LEFT = "nav_left", RIGHT = "nav_right";
  /** This way of a looking finger (share of the screen's shorter side) tilts the C stick fully. */
  static final float LOOK_RANGE = 0.15f;

  /**
   * The buttons in the editor's order: action, label (short: it has to fit the button), colour (0:
   * RetroTouch's grey). R3 (wish of the project owner, 24.10.2026) is the right stick pressed: the
   * graphics capture for error reports, as on a controller; not in the default layout, the editor
   * adds it.
   */
  static final String[] ACTIONS = {A, B, RELOAD, JOG, DODGE, MELEE, SLASH, CROUCH, FIRE, X, Y, Z, L, R, START, MENU, R3, C_STICK, ZOOM_IN, ZOOM_OUT, AIM_STICK,
      KNIFE_STICK};
  static final String[] LABELS = {"A", "B", "RLOAD", "JOG", "ROLL", "HIT", "SLASH", "DUCK", "FIRE", "X", "Y", "Z", "L", "R", "START", "MENU", "R3", "C", "+", "\u2212",
      "AIM", "KNIFE"};
  // the GameCube's official colours (the project owner's palette, 19.10.2026): A green, B red,
  // Z purple, the C stick yellow, the others grey (RetroTouch writes dark labels on the light grey
  // and the yellow)
  static final int GC_GREEN = rgb(0x10, 0x9B, 0x61), GC_RED = rgb(0xF6, 0x39, 0x2C), GC_PURPLE = rgb(0x6B, 0x5C, 0xB1),
      GC_GREY = rgb(0xDD, 0xDD, 0xDD), GC_YELLOW = rgb(0xF7, 0xC8, 0x1E);
  /** The border of every button (wish of the project owner, 03.11.2026). */
  static final int BORDER = 0xFF3E3C29;
  static final int[] COLOURS = {GC_GREEN, GC_RED, GC_GREY, GC_GREY, GC_GREY, GC_GREY, GC_GREY, GC_GREY, GC_GREY, GC_GREY, GC_GREY, GC_PURPLE, GC_GREY, GC_GREY, GC_GREY, GC_GREY,
      GC_GREY, GC_YELLOW, GC_GREY, GC_GREY, GC_GREY, GC_GREY};

  /** Whether an action zooms (the editor's + and -), not a GameCube button. */
  static boolean isZoom(String action) {
    return ZOOM_IN.equals(action) || ZOOM_OUT.equals(action);
  }

  /** Whether an action is an analog stick (RetroTouch's stick action), not a button. */
  static boolean isStick(String action) {
    return C_STICK.equals(action) || AIM_STICK.equals(action) || KNIFE_STICK.equals(action);
  }

  // the kinds of RetroTouchControl
  static final int BUTTON = 0, STICK = 1, LOOK = 2, DPAD = 3;

  /** A control of the default layout: centre and size in shares of the screen (RetroTouchControl). */
  static final class Control {
    final int kind;
    final String id, action;
    final float x, y, width, height;

    Control(int kind, String id, String action, float x, float y, float width, float height) {
      this.kind = kind;
      this.id = id;
      this.action = action;
      this.x = x;
      this.y = y;
      this.width = width;
      this.height = height;
    }

    static Control button(String action, float x, float y, float size) {
      return new Control(BUTTON, action, action, x, y, size, size);
    }
  }

  /**
   * The default layout, for landscape screens of 4:3 to 20:9: left the D-pad
   * above the move stick and L; right the face buttons as on the GameCube (A
   * large, B below left, X right, Y above), Z and R above them; MENU and START
   * at the top centre (the subtitles are at the bottom). The look zone is the
   * right half; the buttons in it come first. RetroTouch's gear (top right)
   * opens its editor, where the player moves, resizes and saves the layout.
   */
  static final Control[] LAYOUT = {
      new Control(LOOK, "look", "", 0.75f, 0.50f, 0.50f, 1.00f),
      new Control(STICK, "stick", "", 0.14f, 0.70f, 0.30f, 0.30f),
      new Control(DPAD, "dpad", "", 0.11f, 0.36f, 0.20f, 0.20f),
      Control.button(L, 0.14f, 0.12f, 0.13f),
      Control.button(R, 0.84f, 0.12f, 0.13f),
      Control.button(Z, 0.93f, 0.30f, 0.09f),
      Control.button(Y, 0.80f, 0.46f, 0.11f),
      Control.button(X, 0.955f, 0.50f, 0.11f),
      Control.button(A, 0.875f, 0.68f, 0.17f),
      Control.button(B, 0.76f, 0.86f, 0.11f),
      Control.button(RELOAD, 0.645f, 0.89f, 0.08f),
      Control.button(JOG, 0.335f, 0.89f, 0.08f),
      Control.button(DODGE, 0.69f, 0.68f, 0.10f),
      Control.button(MELEE, 0.68f, 0.49f, 0.105f),
      Control.button(SLASH, 0.915f, 0.89f, 0.11f),
      Control.button(CROUCH, 0.585f, 0.74f, 0.08f),
      Control.button(MENU, 0.42f, 0.08f, 0.085f),
      Control.button(START, 0.58f, 0.08f, 0.085f),
  };

  /** The CUBE style's layout, after DevJunior's drawing (27.12.2026); X (Ashley), JOG and DUCK besides, so that
   *  nothing of the other layout is missing. The minimap (bottom left) and the weapon's ring (bottom right) stay free. */
  static final Control[] GLASS_LAYOUT = {
      new Control(LOOK, "look", "", 0.75f, 0.50f, 0.50f, 1.00f),
      new Control(STICK, "stick", "", 0.132f, 0.485f, 0.295f, 0.295f),
      new Control(DPAD, "dpad", "", 0.238f, 0.805f, 0.270f, 0.270f),
      Control.button(Z, 0.050f, 0.088f, 0.085f),
      Control.button(Y, 0.127f, 0.088f, 0.085f),
      Control.button(X, 0.204f, 0.088f, 0.085f),
      Control.button(B, 0.258f, 0.315f, 0.085f),
      Control.button(JOG, 0.337f, 0.315f, 0.085f),
      Control.button(SLASH, 0.297f, 0.535f, 0.110f),
      Control.button(MENU, 0.812f, 0.088f, 0.085f),
      Control.button(START, 0.888f, 0.088f, 0.085f),
      Control.button(R, 0.814f, 0.360f, 0.115f),
      Control.button(L, 0.925f, 0.540f, 0.125f),
      Control.button(FIRE, 0.795f, 0.640f, 0.205f),
      Control.button(RELOAD, 0.672f, 0.690f, 0.110f),
      Control.button(DODGE, 0.740f, 0.850f, 0.110f),
      Control.button(CROUCH, 0.654f, 0.862f, 0.085f),
      Control.button(A, 0.565f, 0.850f, 0.110f),
  };

  /**
   * The CUBE style's few buttons with their letters (DevJunior, 31.12.2026: "las indicaciones de los controles deben de
   * simplificarse, de regreso a botones con los iconos de las letras como B, X al menos en el interfaz principal porque se ve
   * muy llena la pantalla"): every letter a button of the controller, what stood on ten more buttons lies in how A, B, X and Y
   * are pressed (action, `simple`). The minimap and the life ring (bottom right) stay free.
   */
  static final Control[] SIMPLE_LAYOUT = {
      new Control(LOOK, "look", "", 0.75f, 0.50f, 0.50f, 1.00f),
      new Control(STICK, "stick", "", 0.132f, 0.485f, 0.295f, 0.295f),
      new Control(DPAD, "dpad", "", 0.238f, 0.805f, 0.250f, 0.250f),
      Control.button(MENU, 0.812f, 0.080f, 0.075f),
      Control.button(START, 0.880f, 0.080f, 0.075f),
      Control.button(R, 0.710f, 0.260f, 0.115f),
      Control.button(L, 0.920f, 0.260f, 0.115f),
      Control.button(Y, 0.815f, 0.355f, 0.105f),
      Control.button(X, 0.710f, 0.465f, 0.115f),
      Control.button(B, 0.920f, 0.465f, 0.125f),
      Control.button(A, 0.815f, 0.580f, 0.180f),
  };

  // What the game shows (runtime/touch_scene.cpp, re4_core.h RE4_TOUCH_...): the CUBE style has a few buttons of its own for
  // each (DevJunior, 28.12.2026: "el diseño de botones para interfaz de inventario y cinemáticas es poco intuitivo, como
  // también salir de los binoculares y menú de compra")
  static final int PLAY = 0, CASE = 1, MAP = 2, SHOP = 3, LIST = 4, RADIO = 5, ASK = 6, CARD = 7, SCENE = 8, SCENE_KEPT = 9,
      BINOCULARS = 10;

  private static final Control CROSS = new Control(DPAD, "dpad", "", 0.118f, 0.760f, 0.300f, 0.300f),
      YES = Control.button(A, 0.925f, 0.770f, 0.165f), NO = Control.button(B, 0.925f, 0.480f, 0.140f),
      APP = Control.button(MENU, 0.812f, 0.088f, 0.085f), SKIP = Control.button(START, 0.925f, 0.120f, 0.120f);

  /**
   * The controls for what the game shows, null for play: the player's own. `prompt`: the GameCube buttons of a quick-time
   * prompt (0 none), which a scene shows alone and large, a pair one under each thumb.
   */
  static Control[] scene(int scene, int prompt) {
    if (scene <= PLAY || scene > BINOCULARS) return null;
    if ((scene == SCENE || scene == SCENE_KEPT) && prompt != 0) {
      final java.util.List<Control> all = new java.util.ArrayList<>();
      all.add(APP);
      final float[][] at = {{0.895f, 0.700f}, {0.105f, 0.700f}, {0.895f, 0.370f}, {0.105f, 0.370f}};
      int n = 0;
      for (String b : new String[] {R, A, L, B, X, Y, Z})
        if ((prompt & gcButton(b)) != 0 && n < at.length) all.add(Control.button(b, at[n][0], at[n++][1], 0.200f));
      if (n > 0) return all.toArray(new Control[0]);
    }
    switch (scene) {
      case CASE:
        return new Control[] {CROSS, YES, NO, Control.button(X, 0.805f, 0.850f, 0.120f), Control.button(Y, 0.925f, 0.235f, 0.110f),
            Control.button(L, 0.060f, 0.440f, 0.105f), Control.button(R, 0.150f, 0.440f, 0.105f),
            Control.button(Z, 0.060f, 0.220f, 0.105f), APP};
      case MAP: return new Control[] {CROSS, YES, NO, Control.button(X, 0.805f, 0.850f, 0.120f), APP};
      case CARD:
        return new Control[] {CROSS, YES, NO, Control.button(X, 0.805f, 0.850f, 0.120f), Control.button(Y, 0.925f, 0.235f, 0.110f), APP};
      case RADIO: return new Control[] {YES, SKIP, APP};
      case SCENE: return new Control[] {Control.button(A, 0.925f, 0.800f, 0.110f), SKIP, APP};
      case SCENE_KEPT: return new Control[] {Control.button(A, 0.925f, 0.800f, 0.110f), APP};
      case BINOCULARS:
        return new Control[] {new Control(STICK, "stick", "", 0.132f, 0.640f, 0.300f, 0.300f), Control.button(B, 0.925f, 0.770f, 0.165f),
            Control.button(ZOOM_IN, 0.925f, 0.300f, 0.120f), Control.button(ZOOM_OUT, 0.925f, 0.520f, 0.120f), APP};
      default: return new Control[] {CROSS, YES, NO, APP};
    }
  }

  /** Whether the buttons of a scene have to be read (menus); a film's stay faint. */
  static boolean read(int scene, int prompt) {
    return scene != PLAY && (prompt != 0 || scene != SCENE && scene != SCENE_KEPT);
  }

  interface Host {
    /** MENU went down or up: the app's SELECT. */
    void select(boolean down);
    /** A tap latched L, R or B or let it go (RetroTouch shows a latched button stronger). */
    void latched(String action, boolean on);
    /** R3 went down or up: the app's graphics capture. */
    void r3(boolean down);
    /** RLOAD went down: reload without aiming (the core's request). */
    void reload();
    /** JOG went down: walking and jogging toggled (the core's request). */
    void jog();
    /** ROLL went down or up: the dodge (tapped) or the crouch (held). */
    void dodge(boolean down);
    /** HIT went down: the fists' next blow (the core's request). */
    void melee();
    /** SLASH went down: L is held now; slashEnd() lets it go a moment later. */
    void slashing();
    /** `then` runs so many milliseconds later (the simple buttons' short and long presses). */
    void after(int ms, Runnable then);
    /** DUCK went down: the crouch (the core's toggle). */
    void crouch();
    /** A zoom button went down or up: 1 in, -1 out (the scope and the binoculars). */
    void zoom(int direction, boolean down);
  }

  private final CoreInput input;
  private final Host host;
  private boolean l, r;  // latched (only with latch)
  private boolean latch;
  private boolean b;     // latched (only with latchB)
  private boolean latchB;
  private boolean plain;  // no latches now (setPlain)
  // the way the looking fingers went since the first of them went down (shares of the shorter side)
  private float lookX, lookY;
  private final Set<Integer> lookFingers = new HashSet<>();
  // a control answered the finger of the touch event being dispatched (beginEvent .. fingerDown)
  private boolean answered;
  // L and R held by their buttons (not latched) and by the knife and aim sticks; the move stick's tilt (the control
  // stick: the move stick or an aim stick, the further tilt)
  private boolean lButton, rButton;
  private final StickHold aim = new StickHold(), knife = new StickHold();
  private float moveX, moveY;

  /** The aim or knife stick: held while a finger is on it (RetroTouch's onStickDown .. onStickUp), its tilt. */
  private static final class StickHold {
    boolean held;
    float x, y;

    void release() {
      held = false;
      x = 0;
      y = 0;
    }
  }

  /** The sticks in one layout: the move stick, the C stick, the aim and the knife stick (RetroTouchView.setMaxSticks;
   *  RetroTouch 1.0.0-beta.12 allows up to RetroTouchLayout.MAX_STICKS, 8). */
  static final int MAX_STICKS = 4;

  CoreTouch(CoreInput input, Host host) {
    this.input = input;
    this.host = host;
  }

  static int rgb(int red, int green, int blue) {
    return 0xFF000000 | red << 16 | green << 8 | blue;
  }

  /** The label of an action, "" for none. */
  static String label(String action) {
    for (int i = 0; i < ACTIONS.length; i++) if (ACTIONS[i].equals(action)) return LABELS[i];
    return "";
  }

  /** The GameCube button of an action (the D-pad's directions too), 0 for none. */
  static int gcButton(String action) {
    switch (action) {
      case A: return CoreInput.GC_A;
      case B: return CoreInput.GC_B;
      case X: return CoreInput.GC_X;
      case Y: return CoreInput.GC_Y;
      case Z: return CoreInput.GC_Z;
      case L: return CoreInput.GC_L;
      case R: return CoreInput.GC_R;
      case START: return CoreInput.GC_START;
      case UP: return CoreInput.GC_UP;
      case DOWN: return CoreInput.GC_DOWN;
      case LEFT: return CoreInput.GC_LEFT;
      case RIGHT: return CoreInput.GC_RIGHT;
      default: return 0;
    }
  }

  // --- the few buttons (SIMPLE_LAYOUT) in play: a short press, a long one, two at once
  /** Shorter: a tap (B: the jog); longer: held (X: Ashley, Y: the map); B so long with the stick at rest: the crouch. */
  static final int TAP_MS = 220, HOLD_MS = 380, DUCK_MS = 480, PULSE_MS = 90;
  private boolean simple;
  private int prompt;
  private final int[] presses = new int[3];      // B, X, Y: the press an "after" belongs to
  private final boolean[] pressed = new boolean[3], late = new boolean[3];

  /** The few buttons are there and the game is played (no menu, no scene). */
  void setSimple(boolean on) { simple = on; }

  /** The GameCube buttons of a quick-time prompt: those are plain presses. */
  void setPrompt(int buttons) { prompt = buttons; }

  private void pulse(int button) {
    input.touchButton(button, true);
    host.after(PULSE_MS, () -> input.touchButton(button, false));
  }

  /** A, B, X, Y of the few buttons; false: as in the other layouts. */
  private boolean simpleAction(String action, boolean down) {
    if (A.equals(action)) {
      // the game's action; with nothing up and nothing offered a blow (runtime/fists.cpp leaves it out for an action offered)
      aButton = down;
      input.touchButton(CoreInput.GC_A, fire || aButton);
      if (down && CoreInput.fistsOn && prompt == 0 && !input.touchHeld(CoreInput.GC_L | CoreInput.GC_R)) host.melee();
      return true;
    }
    final int k = B.equals(action) ? 0 : X.equals(action) ? 1 : Y.equals(action) ? 2 : -1;
    if (k < 0 || (gcButton(action) & prompt) != 0) return false;
    final boolean was = pressed[k];
    pressed[k] = down;
    if (down) late[k] = false;
    final int mine = down ? ++presses[k] : presses[k];
    if (k == 0) {
      if (latchB && !plain) return false;
      input.touchButton(CoreInput.GC_B, down);
      if (input.touchHeld(CoreInput.GC_L | CoreInput.GC_R)) {
        presses[0]++;  // (aiming B is the game's alone: the reload, the dodge)
      } else if (down) {
        host.after(TAP_MS, () -> { if (mine == presses[0]) late[0] = true; });
        host.after(DUCK_MS, () -> { if (mine == presses[0] && pressed[0] && moveX * moveX + moveY * moveY < 0.04f) host.crouch(); });
      } else if (was && !late[0] && moveX * moveX + moveY * moveY >= 0.04f) {
        host.jog();
      }
      return true;
    }
    if (down) {
      host.after(HOLD_MS, () -> {
        if (mine != presses[k] || !pressed[k]) return;
        late[k] = true;
        pulse(k == 1 ? GC_ASHLEY : CoreInput.GC_Z);
      });
    } else if (was && !late[k]) {
      if (k == 1) host.reload(); else pulse(CoreInput.GC_Y);
    }
    return true;
  }
  private static final int GC_ASHLEY = CoreInput.GC_X;

  /** RetroTouch's onAction: a button or a direction of the D-pad went down or up. */
  void action(String action, boolean down) {
    if (down) answered = true;
    if (simple && !plain && simpleAction(action, down)) return;
    if (MENU.equals(action)) {
      host.select(down);
    } else if (R3.equals(action)) {
      host.r3(down);
    } else if (RELOAD.equals(action)) {
      if (down) host.reload();
    } else if (JOG.equals(action)) {
      if (down) host.jog();
    } else if (DODGE.equals(action)) {
      host.dodge(down);
    } else if (MELEE.equals(action) && CoreInput.fistsOn) {
      if (down) host.melee();
    } else if (FIRE.equals(action) && (fire || down && input.touchHeld(CoreInput.GC_L | CoreInput.GC_R))) {
      fire = down;
      input.touchButton(CoreInput.GC_A, fire || aButton);
    } else if (FIRE.equals(action)) {
      if (down) action(MELEE, true);
    } else if (A.equals(action)) {
      aButton = down;
      input.touchButton(CoreInput.GC_A, fire || aButton);
    } else if (MELEE.equals(action) || SLASH.equals(action)) {  // (HIT with "Fists and kicks" off: the blade)
      if (!down || slashing) return;
      slashing = true;
      applyLR();
      host.slashing();
    } else if (CROUCH.equals(action)) {
      if (down) host.crouch();
    } else if (isZoom(action)) {
      host.zoom(ZOOM_IN.equals(action) ? 1 : -1, down);
    } else if (latch && !plain && (L.equals(action) || R.equals(action))) {
      if (!down) return;
      boolean on = L.equals(action) ? (l = !l) : (r = !r);
      applyLR();  // (an aim or knife stick under a finger keeps R or L held)
      host.latched(action, on);
    } else if (L.equals(action) || R.equals(action)) {
      if (L.equals(action)) lButton = down; else rButton = down;
      applyLR();
    } else if (latchB && !plain && B.equals(action)) {
      if (!down) return;
      b = !b;
      input.touchButton(CoreInput.GC_B, b);
      host.latched(B, b);
    } else {
      int bit = gcButton(action);
      if (bit != 0) input.touchButton(bit, down);
    }
  }

  private boolean aButton, fire;  // A held by its own button, and by FIRE with a gun or the knife up
  private boolean slashing;  // SLASH's tap of L runs

  /** SLASH's tap of L is over (TouchControls, SLASH_MS after it went down). */
  void slashEnd() {
    slashing = false;
    applyLR();
  }

  /** RetroTouch's onMove: the move stick, -1..1 with y down. */
  void move(float x, float y) {
    answered = true;
    moveX = x;
    moveY = y;
    applyMain();
  }

  /** The control stick: the move stick or the aim or knife stick, whichever tilts further. */
  private void applyMain() {
    float x = moveX, y = moveY;
    for (StickHold s : new StickHold[] {aim, knife}) {
      if (s.x * s.x + s.y * s.y > x * x + y * y) {
        x = s.x;
        y = s.y;
      }
    }
    input.touchStick(false, x, y);
  }

  /** L and R: their buttons, the knife and aim sticks, a latched tap; any of them holds it. */
  private void applyLR() {
    input.touchButton(CoreInput.GC_L, lButton || knife.held || l || slashing);
    input.touchButton(CoreInput.GC_R, rButton || aim.held || r);
  }

  /** RetroTouch's onLook: a looking finger moved by dx/dy (shares of the shorter side). */
  void look(float dx, float dy) {
    if (lookFingers.isEmpty()) return;  // not a finger of the look zone (see fingerDown)
    // aiming with "Touch Area": the swipe turns the aim (CoreInput.touchSwipe); the view stays as it was
    if (input.touchSwipe(dx, dy)) {
      if (lookX != 0 || lookY != 0) centreLook();
      return;
    }
    if (input.bodyTurn()) {
      // "Turn Leon with mouse / look area" (1.0): sideways turns Leon himself (CoreInput.touchTurn), up and down stays
      // the camera's C stick
      input.touchTurn(dx);
      dx = 0;
      lookX = 0;
    }
    lookX += dx;
    lookY += dy;
    float way = (float) Math.sqrt(lookX * lookX + lookY * lookY);
    if (way > LOOK_RANGE) {
      lookX *= LOOK_RANGE / way;
      lookY *= LOOK_RANGE / way;
    }
    updateC();
  }

  // the C stick of the editor (RetroTouch's stick action), -1..1 with y down
  private float cx, cy;

  /** The aim or knife stick of an action, null for the other sticks (the move stick has no action, the C stick). */
  private StickHold hold(String action) {
    return AIM_STICK.equals(action) ? aim : KNIFE_STICK.equals(action) ? knife : null;
  }

  /** RetroTouch's onStickDown (1.0.0-beta.12): a finger went down on a stick; the aim or knife stick holds R or L. */
  void stickDown(String action) {
    StickHold s = hold(action);
    if (s == null) return;
    answered = true;  // that finger does not look (fingerDown)
    s.held = true;
    s.x = 0;
    s.y = 0;
    applyLR();
    applyMain();
  }

  /** RetroTouch's onStickUp: the finger lifted from a stick, or RetroTouch let it go (its layout changed, reset). */
  void stickUp(String action) {
    StickHold s = hold(action);
    if (s == null || !s.held) return;
    s.release();
    applyLR();
    applyMain();
  }

  /** RetroTouch's onStick: the C stick the editor added, or the aim or knife stick's tilt; -1..1 with y down. */
  void stick(String action, float x, float y) {
    StickHold s = hold(action);
    if (s != null) {
      answered = true;
      // only while a finger is on it: RetroTouch centres its sticks when its layout loads, even ones not placed
      if (!s.held) return;
      s.x = x;
      s.y = y;
      applyMain();
      return;
    }
    if (!C_STICK.equals(action)) return;
    answered = true;  // a finger on the C stick does not look (fingerDown), even in its centre
    cx = x;
    cy = y;
    updateC();
  }

  /**
   * The C stick: the C stick control or the looking finger, whichever tilts further (CoreInput.touchLook;
   * with touch aiming one of them aims while L or R is held).
   */
  private void updateC() {
    float lx = lookFingers.isEmpty() ? 0 : lookX / LOOK_RANGE, ly = lookFingers.isEmpty() ? 0 : lookY / LOOK_RANGE;
    input.touchLook(lx, ly, cx, cy);
  }

  /** Before RetroTouch gets a touch event. */
  void beginEvent() {
    answered = false;
  }

  /**
   * After RetroTouch had the event in which `finger` went down: a finger
   * inside the look zone that no control answered looks.
   */
  void fingerDown(int finger, boolean inLookZone) {
    if (inLookZone && !answered) lookFingers.add(finger);
  }

  /**
   * A finger that holds a button slid away from where it went down (TouchControls.drag): from now on it looks too, the
   * button stays held (DevJunior, 22.12.2026: running with B or aiming with R the same thumb turns the camera).
   */
  void dragLook(int finger) { lookFingers.add(finger); }

  /** A finger lifted: the C stick goes back when it was the last looking one (an aim or knife stick: stickUp). */
  void fingerUp(int finger) {
    if (lookFingers.remove(finger) && lookFingers.isEmpty()) centreLook();
  }

  /** Android took the fingers away (another window): nobody looks any more, the aim and knife sticks let go. */
  void cancel() {
    lookFingers.clear();
    centreLook();
    aim.release();
    knife.release();
    applyLR();
    applyMain();
  }

  boolean looking() { return !lookFingers.isEmpty(); }

  boolean latched(String action) {
    return L.equals(action) ? l : R.equals(action) ? r : B.equals(action) && b;
  }

  /** The menu's switch: L and R latch by a tap (on) or are held while the finger is on them. */
  void setLatch(boolean on) {
    if (on == latch) return;
    latch = on;
    // what either way held goes
    releaseLR();
  }

  boolean latch() { return latch; }

  /** The menu's switch "Latch B": B latches by a tap (on) or is held while the finger is on it. */
  void setLatchB(boolean on) {
    if (on == latchB) return;
    latchB = on;
    releaseB();
  }

  boolean latchB() { return latchB; }

  /** Outside of play no button latches: with "Latch B" on, the first tap of B in the shop only let go of the B that ran, or
   *  kept it pressed, and the shop stayed (28.12.2026). */
  void setPlain(boolean on) {
    if (on == plain) return;
    reset();
    plain = on;
  }

  private void releaseB() {
    if (b) host.latched(B, false);
    b = false;
    input.touchButton(CoreInput.GC_B, false);
  }

  private void releaseLR() {
    if (l) host.latched(L, false);
    if (r) host.latched(R, false);
    l = false;
    r = false;
    lButton = false;
    rButton = false;
    applyLR();  // (the aim and knife sticks keep theirs while a finger is on them)
  }

  private void centreLook() {
    lookX = 0;
    lookY = 0;
    updateC();
  }

  /** Everything let go (pause, the controls hidden, the editor), latched L, R and B too. */
  void reset() {
    lookFingers.clear();
    lookX = 0;
    lookY = 0;
    cx = 0;
    cy = 0;
    if (l) host.latched(L, false);
    if (r) host.latched(R, false);
    if (b) host.latched(B, false);
    l = false;
    r = false;
    b = false;
    lButton = rButton = slashing = aButton = fire = false;
    for (int k = 0; k < pressed.length; k++) {
      pressed[k] = false;
      presses[k]++;
    }
    aim.release();
    knife.release();
    moveX = moveY = 0;
    input.touchClear();
  }
}
