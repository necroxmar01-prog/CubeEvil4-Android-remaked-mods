package com.ast.re4decomp;

/**
 * How strongly each of the CUBE style's touch controls shows (DevJunior, 28.12.2026: "los controles sobresaturan la
 * pantalla"): a control that does nothing now steps back, one that matters now stands out, one under the finger is always
 * whole. Only the look: a control that is not seen still takes the finger. The core tells the situation (re4_core.h
 * RE4_CORE_SCREEN_*, CoreBridge.touchHints).
 */
final class GlassFade {
  static final int SUB = 1, EVENT = 2, KNOWN = 0x100, RELOAD = 0x200, PARTNER = 0x400, ENEMY = 0x800, ACTION = 0x1000;
  /** How long a control stays whole after the finger left it, and how long the names show when a game begins (ms). */
  static final long LINGER = 800, NAMES = 20000;

  private GlassFade() {}

  /** The menu's "Buttons on screen": all of them as drawn, what does nothing now faint, or gone (the default). */
  static final int ALL = 0, FAINT = 1, FEW = 2;
  /** How long he must stand before the top row and the ways of moving come back with FEW (ms). */
  static final long REST = 1200;

  /**
   * 0..1; `kind` and `action` as GlassScene.Spot, `hints` the core's, `aiming`: a gun or the knife is up, `rest`: he
   * stands and nothing was touched for REST.
   */
  static float of(int kind, String action, int hints, boolean aiming, boolean latched, boolean title, int level, boolean rest) {
    if (title || level == ALL) return 1f;
    if ((hints & SUB) != 0) return 0.85f;    // the case, the map: every button may be asked for
    final boolean few = level == FEW;
    if ((hints & EVENT) != 0) return few ? 0f : 0.18f;  // a scene
    if ((hints & KNOWN) == 0) return 0.6f;
    if (latched) return 0.9f;
    final boolean enemy = (hints & ENEMY) != 0;
    if (kind == CoreTouch.DPAD) return few ? enemy || rest ? 0.3f : 0f : 0.3f;
    if (kind == CoreTouch.STICK && action.isEmpty()) return few ? 0.3f : 0.45f;
    switch (action) {
      case CoreTouch.A: return (hints & ACTION) != 0 ? 1f : few ? 0f : 0.35f;
      case CoreTouch.FIRE: return aiming || enemy ? 0.9f : few ? 0.35f : 0.5f;
      case CoreTouch.R: case CoreTouch.AIM_STICK: return aiming || enemy ? 0.85f : few ? 0.35f : 0.5f;
      case CoreTouch.RELOAD: return (hints & RELOAD) != 0 ? few && !enemy && !aiming ? 0.45f : 0.8f : 0f;
      case CoreTouch.X: return (hints & PARTNER) != 0 ? 0.5f : 0f;
      case CoreTouch.L: case CoreTouch.KNIFE_STICK: case CoreTouch.MELEE: return enemy ? 0.75f : few ? 0f : 0.35f;
      case CoreTouch.SLASH: return enemy ? 0.85f : few ? 0f : 0.3f;
      case CoreTouch.DODGE: return enemy ? 0.7f : few ? 0f : 0.3f;
      case CoreTouch.B: case CoreTouch.JOG: return few ? rest || enemy ? 0f : 0.35f : 0.3f;  // on his way
      default: return few ? rest && !enemy ? 0.35f : 0f : 0.3f;  // the map, the case, the menu, the pause, the crouch
    }
  }
}
