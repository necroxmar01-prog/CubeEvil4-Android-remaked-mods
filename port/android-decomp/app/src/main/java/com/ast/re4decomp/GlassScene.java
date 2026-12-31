package com.ast.re4decomp;

import android.graphics.Canvas;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/** The CUBE style's touch controls as they are now: where each lies, which are held (GlassPainter draws, TouchControls tells). */
final class GlassScene {
  /** A control: CoreTouch.BUTTON, STICK or DPAD, its action, its middle and half size in pixels, 1 = as the default's opacity. */
  static final class Spot {
    final int kind;
    final String action;
    final float x, y, r, opacity;

    Spot(int kind, String action, float x, float y, float r, float opacity) {
      this.kind = kind;
      this.action = action;
      this.x = x;
      this.y = y;
      this.r = r;
      this.opacity = opacity;
    }
  }

  /** The names under the buttons, in the app's language. */
  interface Names {
    /** The name of an action, "" for none; `aiming`: FIRE fires, else it strikes. */
    String of(String action, boolean aiming);
  }

  final List<Spot> spots = new ArrayList<>();
  final Set<String> held = new HashSet<>(), latched = new HashSet<>();
  float stickX, stickY;
  /** A gun or the knife is up: FIRE fires; else it strikes. */
  boolean aiming;
  /** The title's menu or its lists: the letters its own hints name. */
  boolean title;
  /** CoreTouch.PLAY, or what the game shows: every button with its letter, as the game names it, and what it does. */
  int scene;
  /** The few buttons (CoreTouch.SIMPLE_LAYOUT): letters without names in play. */
  boolean simple;
  /** RetroTouch's gear (its editor), 0 wide: not shown. */
  float gearX, gearY, gearR;

  private final GlassPainter p = new GlassPainter();

  static String[] symbol(String action, boolean aiming) {
    switch (action) {
      case CoreTouch.B: return GlassPainter.SPRINT;
      case CoreTouch.X: return GlassPainter.PERSON;
      case CoreTouch.Y: return GlassPainter.CASE;
      case CoreTouch.Z: return GlassPainter.MAP;
      case CoreTouch.L: case CoreTouch.KNIFE_STICK: return GlassPainter.KNIFE;
      case CoreTouch.R: case CoreTouch.AIM_STICK: return GlassPainter.SIGHT;
      case CoreTouch.FIRE: return aiming ? GlassPainter.PISTOL : GlassPainter.FIST;
      case CoreTouch.MELEE: return GlassPainter.FIST;
      case CoreTouch.SLASH: return GlassPainter.SHIELD;
      case CoreTouch.RELOAD: return GlassPainter.RELOAD;
      case CoreTouch.DODGE: return GlassPainter.DODGE;
      case CoreTouch.CROUCH: return GlassPainter.CROUCH;
      case CoreTouch.JOG: return GlassPainter.RUN;
      case CoreTouch.START: return GlassPainter.PAUSE;
      case CoreTouch.MENU: return GlassPainter.MENU;
      case CoreTouch.ZOOM_IN: return GlassPainter.PLUS;
      case CoreTouch.ZOOM_OUT: return GlassPainter.MINUS;
      default: return null;
    }
  }

  /** How the spot looks now, as a word: the same word, the same picture (its view need not be drawn again). */
  String state(Spot s) {
    if (s.kind == CoreTouch.STICK) return s.action.isEmpty() ? stickX + "," + stickY : "" + aiming;
    if (s.kind == CoreTouch.DPAD) return "" + way();
    return (held.contains(s.action) ? "h" : "") + (latched.contains(s.action) ? "l" : "") + (title ? "t" : "") + (simple ? "s" : "")
        + (CoreTouch.FIRE.equals(s.action) && aiming ? "a" : "");
  }

  private int way() {
    return held.contains(CoreTouch.UP) ? 0 : held.contains(CoreTouch.RIGHT) ? 1 : held.contains(CoreTouch.DOWN) ? 2
        : held.contains(CoreTouch.LEFT) ? 3 : -1;
  }

  /** The height of the names on a screen `height` high. */
  static float nameSize(float height) { return height * 0.027f; }

  /** One control; `names` null: without its name. */
  void draw(Canvas c, Spot s, float size, Names names) {
    p.strength = Math.min(1.25f, s.opacity);
    if (s.kind == CoreTouch.STICK) {
      final boolean move = s.action.isEmpty();
      p.stick(c, s.x, s.y, s.r, move ? stickX : 0, move ? stickY : 0);
      final String[] sign = move ? null : symbol(s.action, aiming);
      if (sign != null) p.symbol(c, sign, s.x, s.y, s.r * 0.6f, GlassPainter.WHITE, 1f);
      return;
    }
    if (s.kind == CoreTouch.DPAD) {
      p.cross(c, s.x, s.y, s.r, way());
      return;
    }
    final boolean down = held.contains(s.action), fire = CoreTouch.FIRE.equals(s.action);
    if (fire) p.disc(c, s.x, s.y, s.r, false, false);
    p.disc(c, s.x, s.y, fire ? s.r * 0.86f : s.r, down, latched.contains(s.action));
    final boolean few = simple && scene == CoreTouch.PLAY && !title;
    final boolean letter = few && CoreTouch.gcButton(s.action) != 0 && !CoreTouch.START.equals(s.action) || CoreTouch.A.equals(s.action) || scene != CoreTouch.PLAY && CoreTouch.gcButton(s.action) != 0
        && !CoreTouch.START.equals(s.action) || title && (CoreTouch.B.equals(s.action) || CoreTouch.X.equals(s.action) || CoreTouch.Y.equals(s.action));
    final String[] sign = scene != CoreTouch.PLAY && CoreTouch.START.equals(s.action) ? GlassPainter.SKIP : symbol(s.action, aiming);
    final String name = title || few || names == null ? "" : names.of(s.action, aiming);
    if (letter) p.letter(c, s.action.toUpperCase(java.util.Locale.ROOT), s.x, s.y, s.r * 0.52f, 1f);
    else if (sign != null) p.symbol(c, sign, s.x, fire && !name.isEmpty() ? s.y - s.r * 0.12f : s.y, s.r * (fire ? 0.95f : 1.14f), GlassPainter.WHITE, 1f);
    else p.text(c, CoreTouch.label(s.action), s.x, s.y + size * 0.36f, size, s.r * 1.6f, 1f);
    if (name.isEmpty()) return;
    if (fire) p.text(c, name, s.x, s.y + s.r * 0.52f, size * 0.95f, s.r * 1.35f, 1f);
    else p.text(c, name, s.x, s.y + s.r + size * 1.2f, size, s.r * 2.4f, 1f);
  }

  /** RetroTouch's gear. */
  void drawGear(Canvas c) {
    p.strength = 0.55f;
    p.symbol(c, GlassPainter.GEAR, gearX, gearY, gearR * 1.7f, GlassPainter.WHITE, 1f);
  }
}
