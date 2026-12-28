package com.ast.re4decomp;

/**
 * How strongly each of the CUBE style's touch controls shows (DevJunior, 28.12.2026: "los controles sobresaturan la
 * pantalla", then of controls that came and went with the situation: "desaparecen los controles, mejor solo hazlos más
 * tenues hasta que se usen se iluminen"): all of them always there, faint, and lit while they are used.
 */
final class GlassFade {
  /** The menu's "Buttons on screen": as drawn, or faint until used (the default). */
  static final int ALL = 0, FAINT = 1;
  /** How long a control stays lit after the finger left it (ms). */
  static final long LINGER = 800;
  static final float REST = 0.4f, LIT = 1f;

  private GlassFade() {}

  /** `used`: under a finger, just left by it or latched. The title's menu needs its buttons read: whole. */
  static float of(boolean used, boolean title, int level) {
    return used || title || level == ALL ? LIT : REST;
  }
}
