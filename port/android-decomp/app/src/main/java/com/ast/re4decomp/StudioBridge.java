package com.ast.re4decomp;

/**
 * CubeEvil4 Studio's native viewer (cpp/studio_jni.cpp, the library libre4studio: the Studio's own APK loads only it,
 * without the game core): archives, models, animations, the GL picture.
 */
final class StudioBridge {
  private StudioBridge() {}

  private static boolean loaded;

  static synchronized void load() {
    if (!loaded) {
      System.loadLibrary("re4studio");
      loaded = true;
    }
  }

  /** "" or why not; `name` the file's own name (the path may be /proc/self/fd/N). */
  static native String openArchive(String path, String name);
  /** "index\tkind\tbytes" per entry of the archive opened. */
  static native String[] entries();
  static native String loadModel(int bin, int tpl);
  /** The whole model as the game puts it together (or the archive's first model): "" or why not. */
  static native String loadComplete();
  /** The pieces on the view, the main model first: "entry\tname". */
  static native String[] parts();
  /** The names the game gives the archive's models: "entry\tname" (none for an archive it does not know). */
  static native String[] partNames();
  /** The piece drawn tinted (its place in parts()), -1 none. */
  static native void highlight(int piece);
  static native String togglePiece(int bin);
  static native int useMotions(String path, String name);
  static native String lastError();
  /** Edit › Model (cpp/studio_jni.cpp, studio_convert.cpp PaintSave): the open archive's file. */
  static native String archivePath();
  /** The pictures the shown outfit draws: "tpl\timage\twidth\theight\tpieces\tedited". */
  static native String[] paintList();
  /** A picture as it is now, ARGB: [width, height, pixels...], at most `side` on its longer side. */
  static native int[] paintPixels(int tpl, int image, int side);
  static native void paintColour(int tpl, int image, float hue, float sat, float bright, float contrast, boolean matte);
  /** ARGB pixels put in the picture's place (scaled to it), null its own again. */
  static native void paintReplace(int tpl, int image, int[] argb, int w, int h);
  /** The brush's layer at the picture's size (ARGB, alpha how much), null none. */
  static native void paintBrush(int tpl, int image, int[] argb);
  static native void paintReset(int tpl, int image);
  /** [hue, saturation, brightness, contrast, matte, has picture, has brush] */
  static native float[] paintGet(int tpl, int image);
  /** The open archive with the edits written to `out`: "ok\n" + report, or why not. */
  static native String paintSave(String out);
  /** Edit › Model › Pieces: the shown outfit's models and parts, "entry\tpiece\ttpl\tcolour\tparts". */
  static native String[] pieceParts();
  /** Its places a piece can go to: "entry\tname\ttpl". */
  static native String[] pieceSlots();
  /** Another outfit to take pieces from: its parts as pieceParts, or one line "!why". */
  static native String[] sourceOpen(String path, String name);
  static native int[] sourcePixels(int tpl, int image, int side);
  /** The outfit's model without those parts, written to `out`: "ok\n" + report, or why. */
  static native String pieceHide(int entry, int[] colours, String out);
  /** As pieceHide, and the room those parts took given back (`tpl` the palette they draw with). */
  static native String pieceRemove(int entry, int tpl, int[] colours, String out);
  /** The outfit without what nothing in it draws. */
  static native String tidy(String out);
  /** One picture half as wide and as high. */
  static native String pictureHalf(int tpl, int image, String out);
  /** "bytes used\tthe most the game loads", then the largest: "bytes\tentry\timage (-1 a model)\twidth\theight\tname". */
  static native String[] sizeList();
  /** The source's head, face and hair in place of the outfit's ("ok\nstill...": the face does not move). */
  static native String headTake(String out);
  /** Hips, thighs and knees of the whole outfit hung anew on their bones: skin and clothes bend together. */
  static native String legWeights(String out);
  /** The outfit as another archive of the same character (`base` the disc's file, `baseName` "pl11.drs"): "ok\n" + report, or why. */
  static native String outfitOnto(String base, String baseName, String out);
  /** The piece taken apart into the garments that only share its picture: "ok\n" + report, or why ("one-piece"). */
  static native String pieceSplit(int entry, int colour, int tpl, String out);
  // Leon's eight hand models and their palette from the piece source / emptied (DevJunior, 11.12.2026)
  static native String handsTake(String out);
  static native String handsHide(String out);
  // the hands of the skin's own body cut off at the wrists: the game's (which move) are the only ones (12.12.2026)
  static native String handsCut(String out);
  /** The other outfit's model (those parts; all when empty) as the outfit's entry `into`, written to `out`. */
  static native String pieceTake(int srcEntry, int srcTpl, int[] colours, int into, int intoTpl, boolean add,
      boolean arms, String out);
  /** The outfit's model without its triangles on the arms beyond `from` (0 shoulder, 1 elbow, 2 wrist). */
  static native String pieceCut(int entry, int[] colours, float from, String out);
  /** The same for the legs (0 hip, 1 knee, 2 ankle); `feet` below 1: nothing cut, the feet that much smaller. */
  static native String pieceLegs(int entry, int[] colours, float from, float feet, String out);
  /** The outfit's models reshaped: values [arms, forearms, shoulders mm, width mm, chest, waist, legs, ... hips, calves (25, 26)]. */
  static native String pieceShape(int[] models, float[] values, int[] colours, String out);
  // the shapes shown at once (nothing written): `whole` on `models`, then `piece` on the parts of colour
  // `pieceColour` of model `pieceModel` (-1 none); null models: all as loaded
  static native void shapePreview(int[] models, float[] whole, int pieceModel, int pieceColour, float[] piece);
  // the model editor's part under a touch on the view: "model:colour", "" none
  static native String pickPart(float x, float y);
  // a row of bullets on the chest added to model `into` (palette `intoTpl`)
  static native String accessoryBullets(int into, int intoTpl, int count, float spacing, float height, float size,
      String out);
  // a T-shirt with a V neck made from a torso piece (model, colour, palette), added to model `into`
  // skinEntry >= 0: the neck and V from that part of the outfit opened to take from (its palette, colour)
  static native String tshirtMake(int model, int colour, int tpl, int into, int intoTpl, float vDepth, int skinEntry,
      int skinTpl, int skinColour, String out);
  // parts not drawn on the view ("model:colour" each; null: all drawn)
  static native void partsHidden(String[] parts);
  // one part drawn tinted; model -1 none
  static native void highlightPart(int model, int colour);
  // layers, "level:model:colour" each (level 1 the lowest): grow, each level fitted over those below; otherwise each
  // kept under those above
  static native String layersApply(String[] parts, boolean grow, float gap, float reach, String out);
  // the gizmo on the picked layer: 0 none, 1 move, 2 turn, 3 size
  static native void pieceGizmo(int mode);
  // the gizmo's arrows' length (mm) on the view now
  static native float gizmoSize();
  // of those parts only the neck kept (from: 0 the chest, 1 the neck, 2 the head)
  static native String pieceNeck(int entry, int[] colours, float from, String out);
  /** The outfit's model `inner` kept under model `cover` (depth and reach in mm), written to `out`. */
  static native String pieceUnder(int inner, int cover, float depth, float reach, String out);
  static native String[] motionNames();
  // the animation editor (Edit tab; cpp/studio_motion_edit.cpp): a motion archive (move.dat ...) opened, its
  // animations ("entry|last frame|name"), the bones with a rotation (pos false) or a position track, a bone turned
  // (radians) or moved (mm) over frames f0..f1 easing over `fade` frames, a speed, undo (steps left, -1 none), the
  // archive written, the archive written and one animation of it on the model ("" or why not)
  static native String editOpen(String path);
  static native String[] editClips();
  static native int[] editParts(int entry, boolean pos);
  // fadeOut >= 0: the frames after f1 ease out over that many (a key pose), -1 over `fade` as before f0
  static native String editAdjust(int entry, int part, boolean pos, float x, float y, float z, int f0, int f1,
      int fade, int fadeOut);
  static native String editSpeed(int entry, float speed);
  // cut: keeps frames f0..f1 of the animation (f0 becomes frame 0)
  static native String editTrim(int entry, int f0, int f1);
  // frames f0..f1: op 0 deleted (the frames before and after joined), 1 played twice, 2 played backwards; the joins
  // smoothed over `fade` frames
  static native String editSplice(int entry, int op, int f0, int f1, int fade);
  // IK: end 0 right hand, 1 left hand, 2 right foot, 3 left foot moved by x, y, z mm; "" done, "!..." out of reach
  static native String editReach(int entry, int end, float x, float y, float z, int f0, int f1, int fade,
      int fadeOut);
  // the pose of `part` at frame `key` held over f0..f1 (a hand or foot by IK against its shoulder or hip)
  static native String editHold(int entry, int part, int key, int f0, int f1, int fade, int fadeOut);
  // a weapon's draw, aim and fire poses (its archive, wepNN) added to the open move.dat: "n" added or "!why"
  static native String editAddWeaponPoses(String path, int weapon);
  static native int editUndo();
  static native String editSave(String path);
  // the handles in the view (DevJunior, 26.11.2026: circles on the skeleton and a gizmo): the clip (-1 off), the chosen
  // part (-1 none), the gizmo (1 move, 2 turn); a touch: 100 + axis on the gizmo, a handle's part, -1 nothing; a drag
  // on an axis: mm (move) or radians (turn)
  static native void editOverlay(int entry, int part, int mode);
  static native int editPick(float x, float y);
  static native float editDrag(int axis, float x0, float y0, float x1, float y1);
  // the drag shown live while the finger moves (axis -1: over), a weapon model in the hand (path "" none)
  static native void editDragLive(int axis, float amount);
  static native String editWeapon(String path, String name, int bin, int tpl);
  static native String editPreview(String path, int entry);
  static native String setMotion(int clip);
  static native float motionLength();
  static native void setInPlace(boolean on);
  // with the root free: the share of its travel on the floor shown (the fists' step)
  static native void setTravel(float share);
  // a combo's next blow from where the last one left Leon ("" or why not)
  static native String carryInto(int clip);
  // the fists' hit mark (whole/runtime/fists_cfg.h): part -1 none, kind 0 auto 1 punch 2 kick, reach mm (<0 the kind's),
  // bright on frame `hit`
  static native void fistsMark(int part, int kind, float reach, float hit);
  // the remake's follow camera of melee/camera.cfg's text (whole/runtime/follow_cam_cfg.h): the stick looking `look`
  // degrees up, `run` 0..1; seen through it or drawn
  static native void followView(String cfg, float look, float run, boolean through);
  static native void followOff();
  static native float[] frameModel();
  static native String info();
  /** An .lfs file of the PC release unpacked to `out` (copied when it is not packed): "" or why not. */
  static native String unpackLfs(String in, String out);
  /**
   * A PC skin (an unpacked em/plXX.udas) converted into the disc's archive `gc` (its name `gcName`), the textures
   * from the unpacked .pack files `packs`, `tex` the largest texture side: "ok\n" + report or "error\n" + why.
   */
  static native String convertSkin(String gc, String gcName, String pc, String[] packs, int tex, String out);
  /** A GTA San Andreas ped skin (.dff, its .txd or "") on Leon's disc archive: "ok\n" + report or "error\n" + why. */
  static native String convertDff(String gc, String gcName, String dff, String txd, int tex, boolean keepHead,
      boolean fitLeon, String out);
  /** A rigged model as a binary .fbx (its pictures, .png / .tga, in the same folder) on the character's disc archive as
   *  a GTA skin: "ok\n" + report or "error\n" + why. */
  static native String convertFbx(String gc, String gcName, String fbx, int tex, boolean keepHead, int shoulders,
      String hands, String out);
  /** An XNALara model (the classic binary generic_item.mesh, its pictures in the same folder), as convertFbx; its
   *  optional items ("group|option", see xpsOptions) in `show` shown, in `hide` hidden, the rest as XNALara has them. */
  static native String convertXps(String gc, String gcName, String mesh, int tex, boolean keepHead, String[] show,
      String[] hide, int shoulders, String hands, String out);
  /* Rigged models (convertFbx, convertXps): `shoulders` the shoulders that many mm higher; `hands` "" the model's
   * own, "-" its hands taken off and Leon's of this outfit put on, else the disc archive of Leon's outfit whose hands. */
  /** An XNALara model's optional items: "+group|option" shown by default, "-group|option" hidden (none: empty). */
  static native String[] xpsOptions(String mesh);
  /**
   * An RE4 Remake (PC) character mod on Leon's disc archive: `dirs` its folders (natives/STM/... inside; the base,
   * then a colour variant laid over it): "ok\n" + report or "error\n" + why.
   */
  static native String convertReMod(String gc, String gcName, String[] dirs, int tex, boolean keepHead,
      boolean fitLeon, String[] hide, String out);
  // (16.12.2026) an RE4 Remake outfit's pieces for an archive (pl00 ...): "<mesh file>|<material>|<triangles>" each
  static native String[] reParts(String[] dirs, String gcName, String costume);
  /** The same pieces with a small picture each, written to `out` (studio_jni.cpp): "" or why not. */
  static native String reLooks(String[] dirs, String gcName, String costume, String variant, int side, String out);
  // (16.12.2026) an RE4 Remake mod's costumes and colour variants: "<chaNNN>|<meshes>|<letters>" ('=' after a letter:
  // the same materials as the base)
  static native String[] reCostumes(String[] dirs);
  /** (Mods, 09.12.2026) An RE4 Remake outfit's main colours (its folders: the base, then a variant): "#RRGGBB,..." */
  static native String reColours(String[] dirs, int n);
  /**
   * An RE4 Remake (PC) weapon mod into the disc's weapon archive (em/wepNN.drs): `dirs` its folders (natives/STM/...
   * inside; the base, then a colour variant), `wp` the weapon's folder (wp4000 ...): "ok\n" + report or "error\n" + why.
   */
  static native String convertReWeapon(String gc, String gcName, String[] dirs, String wp, int tex, String out);
  /** The disc's weapon archive (wep04 ...) an RE4 Remake weapon (wp4000 ...) replaces; "" none known. */
  static native String reWeaponTarget(String wp);
  /**
   * A weapon's models (its archive at `src`, em/wepNN.drs) moved, turned and sized in the hand, written to `out`:
   * v = forward, up, side (mm), pitch, yaw, roll (degrees), size (1 as it is). "ok\nENTRY,ENTRY\nLOG" or "error\nWHY".
   */
  static native String weaponFit(String src, String name, String out, float[] v);
  /** The weapon of the archive `source` (a mod's) in the disc's archive of another weapon, written to `out`: "" or why not. */
  static native String weaponTake(String disc, String name, String source, String out);
  // the Combat tab (cpp/studio_jni.cpp; the game's arithmetic: whole/runtime/combat_cfg.h): a pack's finish.dat (its
  // fincam.dat, "" none) with the Ganado (em10.drs's model `bin`, palette `tpl`, head `head`) beside the loaded Leon: per pair
  // "i\tname\tkind\tlast frame\tcamera 0/1", or one "!why"; a pair on both; the tuning (combat.cfg's text); the view
  // (0 free, 1 the finisher camera, 2 the action shot `shot` 0 kick 1 parry 2 escape, from Leon's left `side` 1 or
  // right -1); the tab left
  static native String[] combatOpen(String finish, String fincam, String ganado, int bin, int tpl, int head);
  static native String combatSelect(int pair);
  static native void combatTune(String cfg);
  static native void combatView(int view, int shot, int side);
  static native void combatClose();
  static native void surfaceCreated();
  static native void draw(int width, int height, float yaw, float pitch, float distance, float tx, float ty, float tz,
      int flags, float frame);
}
