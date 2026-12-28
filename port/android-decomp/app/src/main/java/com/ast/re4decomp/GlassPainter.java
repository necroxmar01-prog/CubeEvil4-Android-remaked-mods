package com.ast.re4decomp;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import java.util.HashMap;
import java.util.Map;

/**
 * The CUBE style of the touch controls (DevJunior's own drawing, 27.12.2026: "así se me ocurrieron los controles para que
 * combinen con el estilo del menú"): discs of dark glass with a thin light edge, white symbols, the name under each, a round
 * cross with the weapons of the shortcuts. Only the drawing (GlassTouch says where and in what state); the symbols are our own.
 */
final class GlassPainter {
  static final int WHITE = 0xFFF2F2F0, GOLD = 0xFFE3B878, DARK = 0xFF0B0D10;

  private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
  private final RectF box = new RectF();
  private final Map<String, Path> paths = new HashMap<>();
  /** 0..1 over everything drawn. */
  float strength = 1f;

  // ------------------------------------------------------------------ the symbols, in a field of 24 x 24
  // each part: "f" filled or "s<width>" a line, then M, L, H, V, C, Z (absolute) and O x y r, a circle
  static final String[] RUN = {"f O 15 4 2.1", "s2.4 M 13.2 8.2 L 10.6 13.4", "s2.4 M 10.6 13.4 L 14.4 16.2 L 13.4 21.4", "s2.4 M 10.6 13.4 L 8.8 17.6 L 4.4 18.4",
      "s2 M 13.2 8.4 L 16.4 11.4 L 19.6 10.4", "s2 M 12.8 8.2 L 9 8.4 L 7.2 11.6"};
  static final String[] SPRINT = {RUN[0], RUN[1], RUN[2], RUN[3], RUN[4], RUN[5], "s1.1 M 2 7 H 5.6", "s1.1 M 1 10.4 H 4.6", "s1.1 M 2 13.8 H 5.4"};
  static final String[] DODGE = {"f O 16.6 6.4 2.1", "s2.6 M 14 9.8 L 8.6 12.6", "s2.4 M 8.6 12.6 L 13.2 15.6 L 11 21", "s2.4 M 8.6 12.6 L 6.6 17.2 L 2.6 20.4",
      "s2 M 14 9.8 L 16.6 13.4 L 20.4 13", "s2 M 13.4 9.4 L 9 7.4 L 5.8 9.4"};
  static final String[] CROUCH = {"f O 13.4 5 2.2", "s2.6 M 11.6 9 L 9.4 14.4", "s2.4 M 9.4 14.4 L 15 14.6 L 14.4 20.6 H 17", "s2.4 M 9.4 14.4 L 7.6 20.6 H 4.6", "s2 M 11.8 9.4 L 16.4 11"};
  static final String[] PISTOL = {"f M 2.6 6.6 L 3.4 6 H 21.4 V 10.8 H 12.6 L 11.8 14 H 8.8 L 7.6 19 H 2.8 L 4.8 11 H 2.6 Z", "s0.9 M 13.4 11 L 12.6 14.4 H 9.4", "s0.7 M 20 4.9 V 6"};
  static final String[] FIST = {"s3.1 M 6.6 7.4 V 11", "s3.1 M 10.3 6.4 V 11", "s3.1 M 14 6.4 V 11", "s3.1 M 17.7 7.4 V 11",
      "f M 5.1 12.4 H 19.2 V 15.6 C 19.2 18.8 17 21 13.8 21 H 10.4 C 7.2 21 5.1 18.8 5.1 15.6 Z"};
  static final String[] KNIFE = {"f M 21 2.6 C 21.4 6.6 18.6 11 13.2 14.6 L 9.6 11 Z", "s1.7 M 7.8 10.8 L 13.4 16.4", "s3.2 M 8.8 15.4 L 4.4 19.8"};
  static final String[] RELOAD = {"s2 M 4.4 11 C 4.9 6.9 8.2 4 12 4 C 14.6 4 16.8 5.2 18.2 7.1", "f M 20.8 3.4 V 9.8 H 14.4 Z",
      "s2 M 19.6 13 C 19.1 17.1 15.8 20 12 20 C 9.4 20 7.2 18.8 5.8 16.9", "f M 3.2 20.6 V 14.2 H 9.6 Z"};
  static final String[] SHIELD = {"s1.7 M 12 2.6 L 20 5.6 V 11.4 C 20 16.4 16.6 19.9 12 21.6 C 7.4 19.9 4 16.4 4 11.4 V 5.6 Z",
      "f M 12 5.3 L 17.6 7.4 V 11.4 C 17.6 15 15.4 17.6 12 19 Z"};
  static final String[] SIGHT = {"s1.5 O 12 12 7", "s1.5 M 12 1.6 V 8.4", "s1.5 M 12 15.6 V 22.4", "s1.5 M 1.6 12 H 8.4", "s1.5 M 15.6 12 H 22.4", "f O 12 12 1.1"};
  static final String[] MAP = {"f M 2.4 6 L 8.2 4 V 18 L 2.4 20 Z", "f M 9.3 4 L 14.7 6 V 20 L 9.3 18 Z", "f M 15.8 6 L 21.6 4 V 18 L 15.8 20 Z"};
  static final String[] CASE = {"f M 2.8 8 H 21.2 V 12.8 H 14.2 V 11.6 H 9.8 V 12.8 H 2.8 Z", "f M 2.8 14 H 9.8 V 15.4 H 14.2 V 14 H 21.2 V 20 H 2.8 Z", "s1.7 M 8.4 8 V 4.8 H 15.6 V 8"};
  static final String[] PERSON = {"f O 12 7.6 4", "f M 4.4 20.6 C 4.4 15.6 7.8 13.2 12 13.2 C 16.2 13.2 19.6 15.6 19.6 20.6 Z"};
  static final String[] MENU = {"s2.2 M 5 7 H 19", "s2.2 M 5 12 H 19", "s2.2 M 5 17 H 19"};
  static final String[] PAUSE = {"f M 6.6 4.6 H 10.2 V 19.4 H 6.6 Z", "f M 13.8 4.6 H 17.4 V 19.4 H 13.8 Z"};
  static final String[] GEAR = {"s2.6 O 12 12 5.2", "s2.6 M 12 2.6 V 6", "s2.6 M 12 18 V 21.4", "s2.6 M 2.6 12 H 6", "s2.6 M 18 12 H 21.4",
      "s2.6 M 5.4 5.4 L 7.7 7.7", "s2.6 M 16.3 16.3 L 18.6 18.6", "s2.6 M 18.6 5.4 L 16.3 7.7", "s2.6 M 7.7 16.3 L 5.4 18.6"};
  static final String[] PLUS = {"s2.4 M 12 5 V 19", "s2.4 M 5 12 H 19"}, MINUS = {"s2.4 M 5 12 H 19"};

  // the weapons of the cross, in a field of 128 x 64 (port/tools/shortcut_icons.py, the plain shapes of our own)
  static final String W_PISTOL = "36 14 96 14 96 28 62 28 58 56 40 56 46 28 36 26|62 30 74 30 74 38 62 38",
      W_REVOLVER = "26 22 52 16 58 14 108 14 108 21 72 21 70 31 48 31 38 56 22 52 32 30|50 32 62 32 60 40 50 40",
      W_SHOTGUN = "8 28 34 22 120 22 120 28 92 29 92 35 66 35 66 30 44 32 38 44 28 44 30 32 10 42",
      W_SMG = "22 20 90 20 90 24 108 24 108 28 90 28 90 34 72 34 70 56 58 56 58 34 46 34 42 46 30 46 34 34 22 32",
      W_MINE = "16 24 60 20 62 14 84 14 84 20 104 22 118 30 104 38 84 40 60 40 56 52 44 52 46 38 16 40",
      W_ROCKET = "4 24 20 28 90 28 104 22 124 32 104 42 90 36 62 36 58 50 48 50 50 36 20 36 4 40|54 18 72 18 72 27 54 27",
      W_RIFLE = "6 32 38 26 124 26 124 30 76 31 60 36 46 36 40 44 32 42 34 36 8 44|44 16 82 16 82 23 44 23|56 22 62 22 62 27 56 27",
      W_AUTO = "6 28 36 24 92 24 92 28 124 28 124 32 92 32 92 36 74 36 72 52 62 52 62 36 48 36 44 48 34 48 38 36 24 36 8 44|40 12 84 12 84 20 40 20|56 19 64 19 64 25 56 25",
      W_BOW = "14 34 46 30 112 30 112 34 52 36 44 48 34 46 38 38 16 44|88 6 100 16 104 32 100 48 88 58 85 55 95 45 98 32 95 19 85 9",
      W_GRENADE = "53 12 75 12 79 18 86 40 81 41 75 22 71 23 77 28 80 35 80 47 77 54 71 59 63 61 55 59 49 54 46 47 46 35 49 28 55 23 53 22",
      W_CAN = "52 8 74 8 80 30 75 30 71 16 52 16|50 19 76 19 76 58 50 58", W_EGG = "63 14 72 20 78 34 76 46 70 54 63 56 56 54 50 46 48 34 54 20";

  /** The shape of a weapon by its item number (shortcut_icons.py KIND), null for one we have none for. */
  static String weapon(int item) {
    switch (item) {
      case 0x23: case 0x24: case 0x21: case 0x22: case 0x40: case 0x25: case 0x26: case 0x27: case 0x28: case 0x03: return W_PISTOL;
      case 0x29: case 0x2A: case 0x2B: case 0x37: case 0x41: return W_REVOLVER;
      case 0x2C: case 0x94: case 0x2D: case 0x47: return W_SHOTGUN;
      case 0x30: case 0x31: case 0x32: case 0x33: case 0x53: case 0x3E: case 0x34: return W_SMG;
      case 0x36: case 0xAB: return W_MINE;
      case 0x35: case 0x17: case 0x6D: return W_ROCKET;
      case 0x2E: case 0x6B: case 0x99: return W_RIFLE;
      case 0x2F: case 0x6C: case 0x51: return W_AUTO;
      case 0x52: case 0x10: return W_BOW;
      case 0x01: return W_GRENADE;
      case 0x02: case 0x0E: return W_CAN;
      case 0x08: case 0x09: case 0x0A: return W_EGG;
      default: return null;
    }
  }

  /** A symbol's part as a path (without its first word). */
  static Path parse(String part) {
    final String[] w = part.trim().split(" +");
    final Path p = new Path();
    float x = 0, y = 0;
    for (int i = 1; i < w.length; ) {
      final char c = w[i++].charAt(0);
      switch (c) {
        case 'M': x = f(w[i++]); y = f(w[i++]); p.moveTo(x, y); break;
        case 'L': x = f(w[i++]); y = f(w[i++]); p.lineTo(x, y); break;
        case 'H': x = f(w[i++]); p.lineTo(x, y); break;
        case 'V': y = f(w[i++]); p.lineTo(x, y); break;
        case 'C': {
          final float a = f(w[i++]), b = f(w[i++]), d = f(w[i++]), e = f(w[i++]);
          x = f(w[i++]); y = f(w[i++]);
          p.cubicTo(a, b, d, e, x, y);
          break;
        }
        case 'O': p.addCircle(f(w[i]), f(w[i + 1]), f(w[i + 2]), Path.Direction.CW); i += 3; break;
        case 'Z': p.close(); break;
        default: throw new IllegalArgumentException(part);
      }
    }
    return p;
  }

  private static float f(String s) { return Float.parseFloat(s); }

  private static Path polygons(String shape) {
    final Path p = new Path();
    for (String part : shape.split("\\|")) {
      final String[] n = part.split(" ");
      for (int i = 0; i + 1 < n.length; i += 2) if (i == 0) p.moveTo(f(n[0]), f(n[1])); else p.lineTo(f(n[i]), f(n[i + 1]));
      p.close();
    }
    return p;
  }

  private int tint(int colour, float a) {
    final int own = colour >>> 24;
    return Math.round(own * Math.max(0f, Math.min(1f, a * strength))) << 24 | colour & 0xFFFFFF;
  }

  private void fill(int colour, float a) {
    paint.setStyle(Paint.Style.FILL);
    paint.setColor(tint(colour, a));
  }

  private void line(int colour, float a, float width) {
    paint.setStyle(Paint.Style.STROKE);
    paint.setStrokeWidth(width);
    paint.setStrokeCap(Paint.Cap.ROUND);
    paint.setStrokeJoin(Paint.Join.ROUND);
    paint.setColor(tint(colour, a));
  }

  /** The glass: dark within, lighter toward its edge, a thin light ring; pressed brighter, latched with a golden ring. */
  void disc(Canvas c, float x, float y, float r, boolean pressed, boolean latched) {
    fill(DARK, pressed ? 0.34f : 0.42f);
    c.drawCircle(x, y, r, paint);
    fill(0xFFB9C0C6, pressed ? 0.42f : 0.17f);
    c.drawCircle(x, y, r, paint);
    // the light that gathers at the glass's edge
    for (int i = 0; i < 4; i++) {
      line(0xFFFFFFFF, 0.035f + 0.02f * i, r * 0.05f);
      c.drawCircle(x, y, r * (0.80f + 0.045f * i), paint);
    }
    line(latched ? GOLD : 0xFFE9ECEE, latched ? 1f : pressed ? 0.95f : 0.62f, Math.max(1.5f, r * (latched ? 0.07f : 0.035f)));
    c.drawCircle(x, y, r * 0.98f, paint);
    // the upper left catches the light
    line(0xFFFFFFFF, 0.5f, Math.max(1.5f, r * 0.03f));
    box.set(x - r * 0.98f, y - r * 0.98f, x + r * 0.98f, y + r * 0.98f);
    c.drawArc(box, 200, 75, false, paint);
  }

  /** A symbol of 24 x 24 with its middle at x, y, `size` wide. */
  void symbol(Canvas c, String[] parts, float x, float y, float size, int colour, float a) {
    c.save();
    c.translate(x - size / 2, y - size / 2);
    c.scale(size / 24f, size / 24f);
    for (String part : parts) {
      Path p = paths.get(part);
      if (p == null) paths.put(part, p = parse(part));
      if (part.charAt(0) == 'f') fill(colour, a);
      else line(colour, a, f(part.substring(1, part.indexOf(' '))));
      c.drawPath(p, paint);
    }
    c.restore();
  }

  /** A weapon of the cross with its middle at x, y, `width` wide. */
  void weapon(Canvas c, String shape, float x, float y, float width, float a) {
    Path p = paths.get(shape);
    if (p == null) paths.put(shape, p = polygons(shape));
    c.save();
    c.translate(x, y);
    c.scale(width / 128f, width / 128f);
    c.translate(-64, -34);
    fill(WHITE, a);
    c.drawPath(p, paint);
    c.restore();
  }

  /** A name, centred on x with its base at y, over a dark shade so that it reads on snow and sky. */
  void text(Canvas c, String text, float x, float y, float size, float widest, float a) {
    paint.setStyle(Paint.Style.FILL);
    paint.setTextAlign(Paint.Align.CENTER);
    paint.setFakeBoldText(true);
    paint.setTextSize(size);
    final float w = paint.measureText(text);
    if (w > widest) paint.setTextSize(size * widest / w);
    line(0xFF000000, 0.55f * a, size * 0.16f);
    c.drawText(text, x, y, paint);
    fill(WHITE, a);
    c.drawText(text, x, y, paint);
  }

  /** A letter in a white disc (what the game's own hints call the button). */
  void letter(Canvas c, String letter, float x, float y, float r, float a) {
    fill(WHITE, a);
    c.drawCircle(x, y, r, paint);
    paint.setTextAlign(Paint.Align.CENTER);
    paint.setFakeBoldText(true);
    paint.setTextSize(r * 1.35f);
    fill(0xFF1A1C1F, a);
    c.drawText(letter, x, y + r * 0.48f, paint);
  }

  /** The move stick: two rings, eight ticks, golden arrows at the four ends, the knob where the thumb is. */
  void stick(Canvas c, float x, float y, float r, float dx, float dy) {
    disc(c, x, y, r, false, false);
    line(0xFFE9ECEE, 0.45f, Math.max(1.5f, r * 0.016f));
    c.drawCircle(x, y, r * 0.80f, paint);
    for (int i = 0; i < 4; i++) {
      final double t = Math.PI / 4 + i * Math.PI / 2;
      final float u = (float) Math.cos(t), v = (float) Math.sin(t);
      c.drawLine(x + u * r * 0.66f, y + v * r * 0.66f, x + u * r * 0.76f, y + v * r * 0.76f, paint);
    }
    for (int i = 0; i < 4; i++) {
      final double t = i * Math.PI / 2;
      final float u = (float) Math.cos(t), v = (float) Math.sin(t);
      final boolean there = dx * u + dy * v > 0.45f;
      arrow(c, x, y, u, v, r * 0.89f, r * 0.055f, true, there ? 1f : 0.8f);
      arrow(c, x, y, u, v, r * 0.66f, r * 0.06f, false, there ? 1f : 0.6f);
    }
    final float k = r * 0.39f, kx = x + dx * r * 0.45f, ky = y + dy * r * 0.45f;
    fill(DARK, 0.35f);
    c.drawCircle(kx, ky + k * 0.06f, k * 1.05f, paint);
    fill(0xFF9BA1A6, 0.72f);
    c.drawCircle(kx, ky, k, paint);
    fill(0xFF565B60, 0.55f);
    c.drawCircle(kx, ky, k * 0.82f, paint);
    line(0xFFF4F6F7, 0.8f, Math.max(1.5f, r * 0.018f));
    c.drawCircle(kx, ky, k, paint);
  }

  private final Path arrow = new Path();

  private void arrow(Canvas c, float x, float y, float u, float v, float way, float half, boolean solid, float a) {
    arrow.reset();
    arrow.moveTo(x + u * way - v * half, y + v * way + u * half);
    arrow.lineTo(x + u * (way + half), y + v * (way + half));
    arrow.lineTo(x + u * way + v * half, y + v * way - u * half);
    if (solid) {
      arrow.close();
      fill(GOLD, a);
    } else {
      line(GOLD, a, half * 0.55f);
    }
    c.drawPath(arrow, paint);
  }

  /** The cross: a disc with four fields, in each its weapon or an arrow. `held`: 0 up, 1 right, 2 down, 3 left, -1 none. */
  void cross(Canvas c, float x, float y, float r, int held, String[] weapons) {
    disc(c, x, y, r, false, false);
    for (int i = 0; i < 4; i++) {
      final double t = Math.PI / 4 + i * Math.PI / 2;
      final float u = (float) Math.cos(t), v = (float) Math.sin(t);
      line(0xFFE9ECEE, 0.45f, Math.max(1.5f, r * 0.018f));
      c.drawLine(x + u * r * 0.72f, y + v * r * 0.72f, x + u * r * 0.86f, y + v * r * 0.86f, paint);
    }
    for (int i = 0; i < 4; i++) {
      c.save();
      c.rotate(90 * i, x, y);
      arrow.reset();
      final float h = r * 0.31f;
      arrow.moveTo(x - h, y - r * 0.90f);
      arrow.cubicTo(x - h * 0.4f, y - r * 0.975f, x + h * 0.4f, y - r * 0.975f, x + h, y - r * 0.90f);
      arrow.lineTo(x + h, y - r * 0.36f);
      arrow.lineTo(x + h * 0.18f, y - r * 0.12f);
      arrow.lineTo(x - h * 0.18f, y - r * 0.12f);
      arrow.lineTo(x - h, y - r * 0.36f);
      arrow.close();
      fill(held == i ? 0xFFE9ECEE : 0xFFB9C0C6, held == i ? 0.5f : 0.22f);
      c.drawPath(arrow, paint);
      line(0xFFE9ECEE, held == i ? 0.95f : 0.4f, Math.max(1.5f, r * 0.018f));
      c.drawPath(arrow, paint);
      c.restore();
      final float mx = x + (i == 1 ? 1 : i == 3 ? -1 : 0) * r * 0.60f, my = y + (i == 2 ? 1 : i == 0 ? -1 : 0) * r * 0.60f;
      final String w = weapons == null ? null : weapons[i];
      if (w != null) weapon(c, w, mx, my, r * 0.60f, 1f);
      else arrow(c, x, y, i == 1 ? 1 : i == 3 ? -1 : 0, i == 2 ? 1 : i == 0 ? -1 : 0, r * 0.56f, r * 0.11f, true, 0.85f);
    }
  }
}
