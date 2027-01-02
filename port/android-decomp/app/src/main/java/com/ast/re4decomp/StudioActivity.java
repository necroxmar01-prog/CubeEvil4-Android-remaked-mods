package com.ast.re4decomp;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.graphics.drawable.GradientDrawable;
import android.opengl.GLSurfaceView;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.ScaleGestureDetector;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;
import android.widget.Toast;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.List;
import java.util.Locale;
import javax.microedition.khronos.egl.EGLConfig;
import javax.microedition.khronos.opengles.GL10;

/**
 * CubeEvil4 Studio (Mods, 19.11.2026; port/docs/studio-plan.md). DevJunior's choice: an app screen of its own, without
 * the game running underneath; the viewer and the animations first. Left: the tabs (Models, Animations, Convert, Edit,
 * Combat: the pairs' spacing and the combat cameras of a mod pack, seen with Leon and the Ganado and saved to its
 * melee/combat.cfg; its "Ganados": the remake's reactions per hit zone played on the Ganado, saved to melee/ganado.cfg; its "Fists": Leon's blows with fists and feet in a combo, their hit marked where the game
 * puts it, saved to melee/fists.cfg; its "Camera": the remake's follow camera seen as the game's, saved to melee/camera.cfg)
 * and their lists; right: the 3D view (cpp/studio_gl.cpp) with the floor grid on X/Z and the axes (X red, Y green,
 * Z blue). One finger turns the camera, two fingers move it, a pinch zooms. The models come straight from the
 * imported discs (game/disc1, game/disc2: files/em/*.drs) and from the mod packs (game/mods).
 */
public final class StudioActivity extends Activity {
  private static final String TAG = "RE4Studio";
  private static final int BG = 0xFF101216, PANEL = 0xFF171A20, CARD = 0xFF20242C, ACCENT = 0xFFE0A23A,
      TEXT = 0xFFE8EAED, DIM = 0xFF9AA0A8;

  private final Handler main = new Handler(Looper.getMainLooper());
  private LinearLayout content;
  private final List<Button> tabs = new ArrayList<>();
  private int tab;
  private TextView title, info, frameLabel;
  private SeekBar seek;
  private Button play;
  private GLSurfaceView view;

  // the view's state (the GL thread reads it)
  private volatile float yaw = 0.6f, pitch = 0.25f, distance = 3500f, tx, ty = 900f, tz;
  private volatile int flags = 1 | 2 | 8;  // grid, axes, textures
  private volatile boolean playing = true;
  private volatile float speed = 1f, frame, length;
  private long lastNanos;
  private boolean seeking;

  private StudioFiles files;
  private String archivePath;      // the archive whose models are listed, below game/ (null: the archives)
  private String archiveName = "";
  private int highlighted = -1;    // the piece tinted in the view (its place in StudioBridge.parts())
  private String source = "disc1"; // disc1, disc2, mods
  private String kind = "all";     // all, pl, em, wep, other
  private boolean modelLoaded;

  @Override protected void onCreate(Bundle state) {
    super.onCreate(state);
    crashWatch();
    getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    StudioBridge.load();
    files = StudioFiles.open(this);
    LinearLayout root = new LinearLayout(this);
    root.setOrientation(LinearLayout.HORIZONTAL);
    root.setBackgroundColor(BG);

    // ---- the left panel: title, tabs, lists
    LinearLayout panel = new LinearLayout(this);
    panel.setOrientation(LinearLayout.VERTICAL);
    panel.setBackgroundColor(PANEL);
    panel.setPadding(dp(14), dp(12), dp(14), dp(8));
    root.addView(panel, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 0.36f));
    TextView name = text("CubeEvil4 Studio", 20, TEXT, true);
    panel.addView(name);
    TextView sub = text(t(R.string.studio_subtitle), 12, DIM, false);
    panel.addView(sub);
    LinearLayout tabRow = new LinearLayout(this);
    tabRow.setOrientation(LinearLayout.HORIZONTAL);
    tabRow.setPadding(0, dp(10), 0, dp(8));
    String[] names = {t(R.string.studio_tab_models), t(R.string.studio_tab_animations), t(R.string.studio_tab_convert),
        t(R.string.studio_tab_edit), t(R.string.studio_tab_combat)};
    for (int i = 0; i < names.length; i++) {
      final int index = i;
      Button b = pill(names[i], false);
      // one line each (DevJunior's screenshot 26.11.2026: "Model s", "Animat ions" broken in two)
      b.setSingleLine(true);
      b.setPadding(dp(4), 0, dp(4), 0);
      b.setTextSize(12);
      // (DevJunior's screenshot, 01.01.2027: "Animaci", "Convert" cut off) as wide as its own word needs, and the
      // letters smaller before one is cut
      // (Android's own text sizing does nothing on a single-line button, screenshot of 02.01.2027: measured here)
      final float full = b.getTextSize(), word = b.getPaint().measureText(names[i]);
      final float wide = word + dp(10);
      b.addOnLayoutChangeListener((v, l, top0, right, bottom, ol, ot, or, ob) -> {
        float room = right - l - b.getPaddingLeft() - b.getPaddingRight() - dp(1);
        float size = Math.max(full * 0.55f, Math.min(full, full * room / word));
        if (room > 0 && Math.abs(size - b.getTextSize()) > 0.5f) b.post(() -> b.setTextSize(TypedValue.COMPLEX_UNIT_PX, size));
      });
      b.setOnClickListener(v -> showTab(index));
      tabs.add(b);
      LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, dp(38), wide);
      lp.setMargins(i == 0 ? 0 : dp(4), 0, 0, 0);
      tabRow.addView(b, lp);
    }
    panel.addView(tabRow);
    ScrollView scroll = new ScrollView(this);
    panelScroll = scroll;
    content = new LinearLayout(this);
    content.setOrientation(LinearLayout.VERTICAL);
    scroll.addView(content);
    panel.addView(scroll, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));

    // ---- the other model's layers, beside the outfit's own (Edit › Model › Pieces, while one is open to take from)
    leftPanel = panel;
    donorPanel = new LinearLayout(this);
    donorPanel.setOrientation(LinearLayout.VERTICAL);
    donorPanel.setBackgroundColor(0xFF1E2127);
    donorPanel.setPadding(dp(10), dp(10), dp(10), dp(6));
    donorPanel.setVisibility(View.GONE);
    root.addView(donorPanel, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 0.28f));
    panel.setOnDragListener(this::dropOnOutfit);
    donorPanel.setOnDragListener(this::dropOnDonor);

    // ---- the right side: the 3D view with its bars
    FrameLayout stage = new FrameLayout(this);
    stageView = stage;
    stage.setOnDragListener(this::dropOnModel);
    root.addView(stage, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 0.64f));
    view = new GLSurfaceView(this);
    view.setEGLContextClientVersion(3);
    view.setEGLConfigChooser(8, 8, 8, 8, 24, 0);
    view.setPreserveEGLContextOnPause(true);
    view.setRenderer(new GLSurfaceView.Renderer() {
      @Override public void onSurfaceCreated(GL10 gl, EGLConfig config) { StudioBridge.surfaceCreated(); }
      @Override public void onSurfaceChanged(GL10 gl, int w, int h) { width = w; height = h; }
      @Override public void onDrawFrame(GL10 gl) { drawFrame(); }
    });
    stage.addView(view, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
        ViewGroup.LayoutParams.MATCH_PARENT));
    touch();

    LinearLayout top = new LinearLayout(this);
    top.setOrientation(LinearLayout.VERTICAL);
    top.setPadding(dp(14), dp(10), dp(14), dp(10));
    title = text(t(R.string.studio_v_choose), 15, TEXT, true);
    info = text("", 12, DIM, false);
    pickLabel = text("", 15, ACCENT, true);
    top.addView(title);
    top.addView(info);
    top.addView(pickLabel);
    stage.addView(top, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
        ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.TOP));

    LinearLayout bar = new LinearLayout(this);
    bar.setOrientation(LinearLayout.VERTICAL);
    bar.setPadding(dp(12), dp(6), dp(12), dp(10));
    bar.setBackground(round(0xCC14161B, 0));
    LinearLayout timeline = new LinearLayout(this);
    timeline.setGravity(Gravity.CENTER_VERTICAL);
    play = pill(t(R.string.studio_v_pause), false);
    play.setOnClickListener(v -> { playing = !playing; play.setText(t(playing ? R.string.studio_v_pause : R.string.studio_v_play)); });
    timeline.addView(play, new LinearLayout.LayoutParams(dp(78), dp(36)));
    seek = new SeekBar(this);
    seek.setMax(1000);
    seek.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
      @Override public void onProgressChanged(SeekBar s, int p, boolean user) {
        if (user && length > 0) frame = length * p / 1000f;
      }
      @Override public void onStartTrackingTouch(SeekBar s) { seeking = true; }
      @Override public void onStopTrackingTouch(SeekBar s) { seeking = false; }
    });
    timeline.addView(seek, new LinearLayout.LayoutParams(0, dp(36), 1f));
    frameLabel = text("0 / 0", 12, DIM, false);
    frameLabel.setMinWidth(dp(70));
    frameLabel.setGravity(Gravity.END);
    timeline.addView(frameLabel);
    bar.addView(timeline);
    HorizontalScrollView optionsScroll = new HorizontalScrollView(this);
    LinearLayout options = new LinearLayout(this);
    options.setPadding(0, dp(6), 0, 0);
    optionsScroll.addView(options);
    toggle(options, t(R.string.studio_v_grid), 1);
    toggle(options, t(R.string.studio_v_axes), 2);
    toggle(options, t(R.string.studio_v_bones), 4);
    toggle(options, t(R.string.studio_v_textures), 8);
    Button inPlace = pill(t(R.string.studio_v_in_place) + " ✓", true);
    inPlace.setOnClickListener(v -> {
      boolean on = !inPlace.isSelected();
      inPlace.setSelected(on);
      style(inPlace, on);
      inPlace.setText(t(R.string.studio_v_in_place) + (on ? " ✓" : ""));
      StudioBridge.setInPlace(on);
    });
    options.addView(inPlace, chip());
    Button speedButton = pill(t(R.string.studio_v_speed, "1"), false);
    speedButton.setOnClickListener(v -> {
      speed = speed >= 2f ? 0.25f : speed * 2f;
      speedButton.setText(t(R.string.studio_v_speed, speed == 0.25f ? "¼" : speed == 0.5f ? "½"
          : String.valueOf((int) speed)));
    });
    options.addView(speedButton, chip());
    Button reset = pill(t(R.string.studio_v_frame), false);
    reset.setOnClickListener(v -> frameModel());
    options.addView(reset, chip());
    bar.addView(optionsScroll);
    FrameLayout.LayoutParams barLp = new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
        ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.BOTTOM);
    stage.addView(bar, barLp);

    setContentView(root);
    Immersive.apply(getWindow());
    showTab(0);
    main.postDelayed(ticker, 100);
  }

  private volatile int width = 1, height = 1;

  // ---- the GL thread: the clock of the animation and the picture
  private void drawFrame() {
    long now = System.nanoTime();
    float dt = lastNanos == 0 ? 0 : (now - lastNanos) / 1e9f;
    lastNanos = now;
    if (dt > 0.1f) dt = 0.1f;
    if (playing && !seeking && length > 0) {
      frame += dt * 30f * speed;  // the game's motions: 30 frames a second
      if (fistsCombo != null) fistsTick();  // the Fists' combo: the next blow from its cancel frame
      if (frame > length) frame = 0;
    }
    StudioBridge.draw(width, height, yaw, pitch, distance, tx, ty, tz, flags, frame);
  }

  private final Runnable ticker = new Runnable() {
    @Override public void run() {
      if (length > 0) {
        if (!seeking) seek.setProgress((int) (frame / length * 1000f));
        frameLabel.setText(String.format(Locale.ROOT, "%d / %d", (int) frame, (int) length));
      } else {
        frameLabel.setText(t(R.string.studio_v_rest));
      }
      main.postDelayed(this, 100);
    }
  };

  // ---- touch: one finger turns, two fingers move, a pinch zooms
  private float lastX, lastY;
  private int lastCount;

  @SuppressLint("ClickableViewAccessibility")
  private void touch() {
    ScaleGestureDetector scale = new ScaleGestureDetector(this, new ScaleGestureDetector.SimpleOnScaleGestureListener() {
      @Override public boolean onScale(ScaleGestureDetector d) {
        float f = d.getScaleFactor();
        if (f > 0.01f) distance = Math.max(150f, Math.min(40000f, distance / f));
        return true;
      }
    });
    view.setOnTouchListener((v, e) -> {
      if (editTouch(e)) return true;
      scale.onTouchEvent(e);
      int n = e.getPointerCount();
      float x = 0, y = 0;
      for (int i = 0; i < n; i++) { x += e.getX(i); y += e.getY(i); }
      x /= n;
      y /= n;
      if (e.getActionMasked() == MotionEvent.ACTION_DOWN || n != lastCount
          || e.getActionMasked() == MotionEvent.ACTION_POINTER_UP) {
        lastX = x;
        lastY = y;
        lastCount = n;
        return true;
      }
      if (e.getActionMasked() == MotionEvent.ACTION_MOVE) {
        float dx = x - lastX, dy = y - lastY;
        if (n == 1) {
          yaw -= dx * 0.008f;
          pitch = Math.max(-1.45f, Math.min(1.45f, pitch + dy * 0.006f));
        } else if (!scale.isInProgress() || n >= 2) {
          // move the target in the view's plane: right = (cos yaw, 0, -sin yaw), up = y
          float k = distance / Math.max(1, v.getHeight()) * 1.1f;
          tx -= dx * k * (float) Math.cos(yaw);
          tz += dx * k * (float) Math.sin(yaw);
          ty += dy * k;
        }
        lastX = x;
        lastY = y;
      }
      return true;
    });
  }

  private void frameModel() {
    float[] f = StudioBridge.frameModel();
    tx = f[0];
    ty = f[1];
    tz = f[2];
    distance = f[3];
    yaw = 0.6f;
    pitch = 0.2f;
  }

  // ---- the tabs
  private void showTab(int index) {
    if (index != 4 && combatOpen) closeCombat();
    if (index != 4 && ganOpen) closeGanados();
    if (index != 4 && fistsOpen) closeFists();
    if (index != 4 && camOpen) closeCamera();
    tab = index;
    StudioBridge.shapePreview(null, null, -1, -1, null);  // the live view: shown again by its own panel
    StudioBridge.pieceGizmo(0);
    StudioBridge.highlightPart(-1, -1);
    StudioBridge.partsHidden(null);
    if (pickLabel != null) pickLabel.setText("");
    updateOverlay();
    for (int i = 0; i < tabs.size(); i++) style(tabs.get(i), i == index);
    content.removeAllViews();
    layerRows.clear();
    donorShow();
    crashShow();
    if (files == null) {
      content.addView(note(t(R.string.studio_m_no_game)));
      return;
    }
    if (index == 0) showModels();
    else if (index == 1) showAnimations();
    else if (index == 2) showConvert();
    else if (index == 3) showEdit();
    else showCombat();
  }

  private void showModels() {
    LinearLayout sources = row();
    for (String s : new String[] {"disc1", "disc2", "mods"}) {
      Button b = pill(t(s.equals("disc1") ? R.string.studio_m_disc1 : s.equals("disc2") ? R.string.studio_m_disc2 : R.string.studio_m_packs), s.equals(source));
      b.setOnClickListener(v -> { source = s; archivePath = null; showTab(0); });
      sources.addView(b, chip());
    }
    content.addView(sources);
    if (archivePath == null) {
      LinearLayout kinds = row();
      String[][] k = {{"all", t(R.string.studio_m_all)}, {"pl", t(R.string.studio_m_pl)}, {"em", t(R.string.studio_m_em)},
          {"wep", t(R.string.studio_m_wep)}, {"other", t(R.string.studio_m_other)}};
      for (String[] e : k) {
        Button b = pill(e[1], e[0].equals(kind));
        b.setOnClickListener(v -> { kind = e[0]; showTab(0); });
        kinds.addView(b, chip());
      }
      HorizontalScrollView hs = new HorizontalScrollView(this);
      hs.addView(kinds);
      content.addView(hs);
      List<String[]> found = archives();
      if (found.isEmpty()) {
        content.addView(note(!files.lastError.isEmpty()
            ? t(R.string.studio_m_unread, files.from(), files.lastError)
            : source.equals("mods") ? t(R.string.studio_m_no_packs)
            : t(R.string.studio_m_no_discs)));
      }
      for (String[] f : found) {
        // f: rel, file name, pack name ("" none), size
        String parent = f[2].isEmpty() ? "" : f[2] + " · ";
        boolean model = f[0].contains("/em/");
        Button b = card(parent + f[1], String.format(Locale.ROOT, "%.1f MB", Long.parseLong(f[3]) / 1048576.0)
            + (model ? "" : t(R.string.studio_m_tap_copy)));
        // a copy of the file for other tools (DevJunior, 20.11.2026: the core for the Remake HUD); hold a model's card
        b.setOnClickListener(v -> { if (model) openArchive(f[0], f[1]); else saveCopy(f[0], f[1]); });
        b.setOnLongClickListener(v -> { saveCopy(f[0], f[1]); return true; });
        content.addView(b, item());
      }
      return;
    }
    Button back = pill(t(R.string.studio_m_back), false);
    back.setOnClickListener(v -> { archivePath = null; showTab(0); });
    content.addView(back, item());
    Button whole = pill(t(R.string.studio_m_whole), false);
    whole.setOnClickListener(v -> loadComplete());
    content.addView(whole, item());
    // the pieces on the model: tap one to see it tinted, "Off" takes it off (DevJunior, 19.11.2026: "it is hard to
    // know what you are changing")
    TextView onHead = text(t(R.string.studio_m_on), 14, TEXT, true);
    onHead.setPadding(0, dp(8), 0, dp(2));
    content.addView(onHead);
    content.addView(note(t(R.string.studio_m_on_note)));
    String[] shownParts = StudioBridge.parts();
    java.util.Set<Integer> onModel = new java.util.HashSet<>();
    for (int k = 0; k < shownParts.length; k++) {
      String[] p = shownParts[k].split("\t", 2);
      final int piece = k;
      final int entry = Integer.parseInt(p[0]);
      onModel.add(entry);
      LinearLayout line = row();
      Button b = card(p.length > 1 ? slotName(p[1]) : "#" + entry, k == 0 ? t(R.string.studio_m_main) + " · #" + entry : "#" + entry);
      if (highlighted == k) b.setBackground(round(0xFF3A2F1C, ACCENT));
      b.setOnClickListener(v -> {
        highlighted = highlighted == piece ? -1 : piece;
        StudioBridge.highlight(highlighted);
        showTab(0);
      });
      line.addView(b, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
      if (k > 0) {
        Button off = pill(t(R.string.studio_m_off), false);
        off.setOnClickListener(v -> {
          String r = StudioBridge.togglePiece(entry);
          if (!r.equals("removed")) toast("#" + entry + ": " + r);
          highlighted = -1;
          StudioBridge.highlight(-1);
          updateInfo();
          showTab(0);
        });
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(dp(64), dp(48));
        lp.setMargins(dp(6), 0, 0, 0);
        line.addView(off, lp);
      }
      content.addView(line, item());
    }
    // the archive's other models: on the model, or alone
    java.util.Map<Integer, String> names = new java.util.HashMap<>();
    for (String n : StudioBridge.partNames()) {
      String[] p = n.split("\t", 2);
      if (p.length == 2) names.put(Integer.parseInt(p[0]), p[1]);
    }
    TextView moreHead = text(t(R.string.studio_m_more), 14, TEXT, true);
    moreHead.setPadding(0, dp(12), 0, dp(2));
    content.addView(moreHead);
    content.addView(note(t(R.string.studio_m_more_note)));
    String[] entries = StudioBridge.entries();
    int shown = 0;
    for (String e : entries) {
      String[] p = e.split("\t");
      if (p.length < 3 || !p[1].startsWith("BIN") || p[2].equals("0")) continue;
      final int index = Integer.parseInt(p[0]);
      if (onModel.contains(index)) continue;
      LinearLayout line = row();
      String label = names.containsKey(index) ? slotName(names.get(index)) : t(R.string.studio_slot_model, index);
      Button b = card(label, String.format(Locale.ROOT, "#%d · %d KB", index, Long.parseLong(p[2]) / 1024));
      b.setClickable(false);
      line.addView(b, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
      Button add = pill(t(R.string.studio_m_add), false);
      add.setOnClickListener(v -> {
        if (!modelLoaded) { toast(t(R.string.studio_m_first)); return; }
        String r = StudioBridge.togglePiece(index);
        if (!r.equals("added")) toast(label + ": " + r);
        updateInfo();
        showTab(0);
      });
      Button alone = pill(t(R.string.studio_m_alone), false);
      alone.setOnClickListener(v -> loadModel(index, label));
      LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(dp(58), dp(48));
      lp.setMargins(dp(6), 0, 0, 0);
      line.addView(add, lp);
      LinearLayout.LayoutParams lp2 = new LinearLayout.LayoutParams(dp(64), dp(48));
      lp2.setMargins(dp(4), 0, 0, 0);
      line.addView(alone, lp2);
      content.addView(line, item());
      shown++;
    }
    if (shown == 0) content.addView(note(t(R.string.studio_m_none)));
  }

  private void showAnimations() {
    if (!modelLoaded) {
      content.addView(note(t(R.string.studio_a_first)));
      return;
    }
    content.addView(note(t(R.string.studio_a_note)));
    LinearLayout sources = new LinearLayout(this);
    sources.setOrientation(LinearLayout.VERTICAL);
    addSource(sources, t(R.string.studio_a_own), archivePath);
    addSource(sources, "Leon (pl00)", discFile("em/pl00.drs"));
    addSource(sources, "Ganado (em10)", discFile("em/em10.drs"));
    for (String[] f : packMotions()) addSource(sources, f[1], f[0]);
    content.addView(sources);
    TextView head = text(t(R.string.studio_tab_animations), 14, TEXT, true);
    head.setPadding(0, dp(10), 0, dp(4));
    content.addView(head);
    String[] names = StudioBridge.motionNames();
    if (names.length == 0) content.addView(note(t(R.string.studio_a_none)));
    Button rest = card(t(R.string.studio_a_rest), t(R.string.studio_a_rest_detail));
    rest.setOnClickListener(v -> pickMotion(-1, t(R.string.studio_a_rest)));
    content.addView(rest, item());
    for (int i = 0; i < names.length; i++) {
      final int clip = i;
      final String label = names[i];
      Button b = card(label, "");
      b.setOnClickListener(v -> pickMotion(clip, label));
      content.addView(b, item());
    }
  }

  private void addSource(LinearLayout list, String label, String rel) {
    if (rel == null || files.size(rel) < 0) return;
    Button b = pill(label, false);
    b.setOnClickListener(v -> {
      String path = files.path(rel);
      if (path == null) { toast(label + ": cannot be read"); return; }
      int n = StudioBridge.useMotions(path, rel.substring(rel.lastIndexOf('/') + 1));
      if (n < 0) toast(label + ": " + StudioBridge.lastError());
      else toast(t(R.string.studio_e_opened, label, n));
      length = 0;
      frame = 0;
      showTab(1);
    });
    list.addView(b, item());
  }

  // ---- Convert (Mods, 19.11.2026; DevJunior's choice: UHD skins of the PC release first, picked as a .zip, saved as a
  // .zip the game imports like any mod pack). The mod is unpacked into the cache (em/plXX.udas, ImagePackHD/*.pack,
  // .lfs unpacked), each skin is turned into the disc's own archive (cpp/studio_convert.cpp, the port of
  // port/tools/uhd_skin_convert.py), shown here, and the results go into <mod>/em/plXX.drs (or .das) of the .zip.
  private static final int PICK_MOD = 41, SAVE_ZIP = 42, SAVE_COPY = 43;
  private String copyRel;  // the file "save a copy" writes (SAVE_COPY)

  // a disc or mod pack file as it is, to a place the user picks
  private void saveCopy(String rel, String name) {
    copyRel = rel;
    android.content.Intent i = new android.content.Intent(android.content.Intent.ACTION_CREATE_DOCUMENT);
    i.addCategory(android.content.Intent.CATEGORY_OPENABLE);
    i.setType("application/octet-stream");
    i.putExtra(android.content.Intent.EXTRA_TITLE, name);
    try {
      startActivityForResult(i, SAVE_COPY);
    } catch (Exception e) {
      toast(t(R.string.studio_no_picker, e.getMessage()));
    }
  }
  private static final String[][] CHARACTERS = {
      {"pl00", "Leon"}, {"pl08", "Leon (jacket)"}, {"pl09", "Leon (armour)"}, {"pl10", "Leon (outfit)"},
      {"pl01", "Ashley"}, {"pl05", "Ashley (armour)"}, {"pl11", "Ashley (outfit)"}, {"pl0b", "Ada"},
      {"pl0c", "Ada (2nd outfit)"}, {"pl06", "HUNK"}, {"pl0a", "Krauser"}, {"pl0d", "Wesker"}};
  // PC archives the discs do not have, and the disc's archives they go into (uhd_skin_convert.py: Separate Ways' Ada,
  // pl16, over Ada's pl0b; DevJunior's "Ada remake by kreed", 19.11.2026)
  private static final String[][] PC_ONLY = {{"pl16", "pl0b", "pl0c"}};
  // GTA San Andreas ped skins (.dff + .txd; DevJunior, 19.11.2026: "this model over Leon"): Leon's outfits
  private static final String[] GTA_ON = {"pl00", "pl08", "pl09", "pl10"};
  // ... or Ashley's or Ada's (DevJunior, 20.11.2026: "skins prepared for Ashley and for Ada Wong")
  private static final String[] ASHLEY_ON = {"pl01", "pl05", "pl11"};
  private static final String[] ADA_ON = {"pl0b", "pl0c"};
  private static final String[][] SKIN_FOR = {{"", "Auto"}, {"leon", "Leon"}, {"ashley", "Ashley"}, {"ada", "Ada"}};
  // the disc's handguns (DevJunior, 20.11.2026: "replace weapons or make weapon packs"): the choice for an RE4 Remake
  // weapon the converter does not know (the Sentinel Nine ...); the known ones go where StudioBridge.reWeaponTarget says
  private static final String[][] WEAPONS = {
      {"wep02", "Handgun"}, {"wep04", "Blacktail"}, {"wep01", "Punisher"}, {"wep03", "Red9"}, {"wep17", "Matilda"}};
  private java.io.File convertDir;          // cache/convert: udas/, packs/, out/
  private String modName = "";
  private final List<String[]> skins = new ArrayList<>();  // PC stem, udas path, disc rel ("" none), disc file, disc stem
  // (DevJunior, 09.12.2026, halo3.zip: four skins in one .zip, "no aparece el skin, la visualización se queda en blanco
  // y no termina de convertir") a skin and its target (resultKey) -> its converted file: until then by the target only,
  // so four skins into pl00 shared one place, a second skin showed the first's (or none), and each wrote over the
  // others' file
  private final java.util.Map<String, String> results = new java.util.LinkedHashMap<>();
  private String shownSkin = "";  // the skin the view shows (saveZip: its archives)

  private static String resultKey(String[] k) {
    return k[0] + "\n" + k[1] + "\n" + k[4];
  }
  private final List<String[]> udasFiles = new ArrayList<>();  // the mod's skins: PC stem, unpacked .udas
  private final StringBuilder convertLog = new StringBuilder();
  // the largest texture side; 0 = Best: 512, else 256, else 128, the largest whose archive fits the mods' place
  // (DevJunior, 25.11.2026: "we use high-quality GTA skins and I want them to work optimally")
  private int convertTex = 0;
  private boolean keepHead;  // GTA skins: Leon's own head, face and hair stay (a skin without a head)
  // RE4 Remake outfits: "Slim", sized as the GTA skins come out (trunk to the head joint, a little slimmer); on at
  // first (DevJunior, 20.11.2026, the Master Chief so: "this one came out perfect, it would be a good measure")
  private boolean fitLeon = true;
  // whom GTA skins and RE4 Remake outfits go on: "" by the outfit's folder (cha1.. Ashley, cha2.. Ada, else Leon)
  private String skinFor = "";
  // (DevJunior, 09.12.2026: "que permita visualizar el color y escoger cuál es el que quieres para los trajes") an RE4
  // Remake outfit's main colours by its folders (udasFiles' second field): "#RRGGBB,..." shown beside it in the list
  private final java.util.Map<String, String> remakeColours = new java.util.concurrent.ConcurrentHashMap<>();
  private final java.util.Map<String, String> remakeWho = new java.util.HashMap<>();  // mod folder -> its character
  private volatile boolean busy;
  // (DevJunior, 10.12.2026: "el modelo de dante tiene 2 variantes"; each variant to the outfit he picks) an XNALara
  // model's optional items (its path -> "+group|option" shown by XNALara, "-..." hidden), the ones he has on now, and
  // per converted outfit the items it was made with (so one model goes with its coat on one outfit, without on another)
  private final java.util.Map<String, String[]> xpsItems = new java.util.concurrent.ConcurrentHashMap<>();
  private final java.util.Map<String, java.util.Set<String>> xpsOn = new java.util.concurrent.ConcurrentHashMap<>();
  private final java.util.Map<String, String> resultItems = new java.util.HashMap<>();
  // (DevJunior, 16.12.2026: "trae partes que no puedo desactivar desde ese momento para evitar errores") an RE4 Remake
  // outfit's pieces by outfit and character ("<folders>\n<chaN>"): "<mesh file>|<material>|<triangles>"; those off; the
  // outfit whose list is open
  private final java.util.Map<String, String[]> reParts = new java.util.concurrent.ConcurrentHashMap<>();
  private final java.util.Map<String, java.util.Set<String>> reOff = new java.util.concurrent.ConcurrentHashMap<>();
  private String rePartsOpen = null;
  // (DevJunior, 16.12.2026: "no puedo seleccionar los colores o derivados de los modelos") an RE4 Remake mod's costumes
  // (chaNNN folders) and colour variants (<mesh>b.mdf2 ...) by its folders; the ones picked by outfit and character
  private final java.util.Map<String, String[]> reCostumeList = new java.util.concurrent.ConcurrentHashMap<>();
  private final java.util.Map<String, String> reCostume = new java.util.concurrent.ConcurrentHashMap<>();
  private final java.util.Map<String, String> reVariant = new java.util.concurrent.ConcurrentHashMap<>();

  private static String rePartsKey(String[] k) {
    // by the character the outfit is taken for (studio_convert.cpp reWho): Ashley's three archives share one list
    String who = k[4].equals("pl01") || k[4].equals("pl05") || k[4].equals("pl11") ? "cha1"
        : k[4].equals("pl0b") || k[4].equals("pl0c") ? "cha2" : "cha0";
    return k[1] + "\n" + who;
  }

  // the pieces off, as the converter takes them ("<mesh file>|<material>"), sorted; then the costume and the colour
  // variant picked ("@costume=cha001", "@variant=b")
  private String[] reHide(String[] k) {
    java.util.Set<String> off = reOff.get(rePartsKey(k));
    List<String> h = new ArrayList<>();
    if (off != null) h.addAll(off);
    java.util.Collections.sort(h);
    String c = reCostume.get(rePartsKey(k)), v = reVariant.get(rePartsKey(k));
    if (c != null && !c.isEmpty()) h.add("@costume=" + c);
    if (v != null && !v.isEmpty()) h.add("@variant=" + v);
    return h.toArray(new String[0]);
  }

  private String reSummary(String[] k) {
    int n = 0;
    StringBuilder b = new StringBuilder();
    for (String h : reHide(k)) {
      if (h.startsWith("@")) {
        if (b.length() > 0) b.append(" · ");
        b.append(h.substring(h.indexOf('=') + 1));
      } else {
        n++;
      }
    }
    if (n > 0) {
      if (b.length() > 0) b.append(" · ");
      b.append(getString(R.string.studio_re_parts_off_count, n));
    }
    return b.toString();
  }

  // the costume and colour pills of an RE4 Remake outfit (only when the mod has more than one of either)
  private void addReCostumes(String[] k) {
    String[] list = reCostumeList.get(k[1]);
    if (list == null || list.length == 0) return;
    final String key = rePartsKey(k);
    final String now = reCostume.containsKey(key) ? reCostume.get(key) : "";
    if (list.length > 1) {
      LinearLayout r = row();
      r.addView(text(getString(R.string.studio_re_costume) + " ", 12, DIM, false));
      Button auto = pill(getString(R.string.studio_re_auto), now.isEmpty());
      auto.setEnabled(!busy);
      auto.setOnClickListener(v -> { reCostume.remove(key); reVariant.remove(key); reParts.remove(key); reOff.remove(key); showTab(tab); });
      r.addView(auto, chip());
      for (String c : list) {
        String[] f = c.split("\\|", -1);
        Button b = pill(f[0] + " · " + getString(R.string.studio_re_meshes, Integer.parseInt(f[1])), f[0].equals(now));
        b.setEnabled(!busy);
        b.setOnClickListener(v -> { reCostume.put(key, f[0]); reVariant.remove(key); reParts.remove(key); reOff.remove(key); showTab(tab); });
        r.addView(b, chip());
      }
      content.addView(wrap(r));
    }
    // the colour variants of the costume picked (or the character's main one, chaN00)
    String folder = now;
    if (folder.isEmpty()) {
      String who = rePartsKey(k).substring(rePartsKey(k).lastIndexOf('\n') + 1);
      folder = who + "00";
    }
    String letters = "";
    for (String c : list) {
      String[] f = c.split("\\|", -1);
      if (f[0].equals(folder) && f.length > 2) letters = f[2];
    }
    if (letters.isEmpty()) return;
    final String vNow = reVariant.containsKey(key) ? reVariant.get(key) : "";
    LinearLayout r = row();
    r.addView(text(getString(R.string.studio_re_colours) + " ", 12, DIM, false));
    Button base = pill(getString(R.string.studio_re_base), vNow.isEmpty());
    base.setEnabled(!busy);
    base.setOnClickListener(v -> { reVariant.remove(key); showTab(tab); });
    r.addView(base, chip());
    boolean same = false;
    for (int i = 0; i < letters.length(); i++) {
      final String l = String.valueOf(letters.charAt(i));
      final boolean eq = i + 1 < letters.length() && letters.charAt(i + 1) == '=';
      if (eq) i++;
      same |= eq;
      Button b = pill(l + (eq ? " =" : ""), l.equals(vNow));
      b.setEnabled(!busy);
      b.setOnClickListener(v -> { reVariant.put(key, l); showTab(tab); });
      r.addView(b, chip());
    }
    content.addView(wrap(r));
    if (same) content.addView(note(getString(R.string.studio_re_colours_same)));
  }
  // (DevJunior, 10.12.2026: "los hombros un poco más arriba y las manos si se van a reemplazar quitar las manos y poner
  // unas por defecto"; the hands from a list) rigged models: the shoulders higher (mm) and whose hands
  private int shoulderLift = 0;
  private String handsOf = "";  // "" the model's own, "-" Leon's of the outfit converted into, else pl00 / pl08 / ...
  private static final String[][] HANDS = {{"", "The model's"}, {"-", "Leon's (that outfit)"}, {"pl00", "Leon pl00"},
      {"pl08", "Leon pl08"}, {"pl09", "Leon pl09"}, {"pl10", "Leon pl10"}};

  // the hands argument for the converter: "" / "-" / the disc archive of the outfit picked ("-" if it is not on the discs)
  private String handsArg() {
    if (handsOf.isEmpty() || handsOf.equals("-")) return handsOf;
    for (String disc : new String[] {"disc1", "disc2"})
      for (String ext : new String[] {".drs", ".das"}) {
        String r = disc + "/files/em/" + handsOf + ext;
        if (files.size(r) >= 0) {
          java.io.File f = new java.io.File(convertDir, "hands_" + handsOf + ext);
          if (f.length() > 0 || files.copy(r, f).isEmpty()) return f.getAbsolutePath();
        }
      }
    return "-";
  }

  // the XNALara model's items now: those shown and those hidden against XNALara's own choice
  private String[][] xpsChoice(String path) {
    String[] all = xpsItems.get(path);
    java.util.Set<String> on = xpsOn.get(path);
    List<String> show = new ArrayList<>(), hide = new ArrayList<>();
    if (all != null && on != null) {
      for (String it : all) {
        String key = it.substring(1);
        boolean def = it.startsWith("+");
        if (on.contains(key) && !def) show.add(key);
        if (!on.contains(key) && def) hide.add(key);
      }
    }
    return new String[][] {show.toArray(new String[0]), hide.toArray(new String[0])};
  }

  private String xpsSummary(String path) {
    String[] all = xpsItems.get(path);
    java.util.Set<String> on = xpsOn.get(path);
    if (all == null || on == null) return "";
    StringBuilder b = new StringBuilder();
    for (String it : all) {
      String key = it.substring(1);
      if (!on.contains(key)) continue;
      String opt = key.substring(key.indexOf('|') + 1);
      if (b.length() > 0) b.append(", ");
      b.append(opt);
    }
    return b.length() == 0 ? "no extra items" : b.toString();
  }

  private void pickMod() {
    android.content.Intent i = new android.content.Intent(android.content.Intent.ACTION_OPEN_DOCUMENT);
    i.addCategory(android.content.Intent.CATEGORY_OPENABLE);
    i.setType("*/*");
    i.putExtra(android.content.Intent.EXTRA_ALLOW_MULTIPLE, true);
    try {
      startActivityForResult(i, PICK_MOD);
    } catch (Exception e) {
      toast(t(R.string.studio_no_picker, e.getMessage()));
    }
  }

  private void showConvert() {
    if (busy) {  // the worker thread fills the lists; they are shown once it is done
      content.addView(card(t(R.string.studio_working), t(R.string.studio_c_working)), item());
      return;
    }
    content.addView(note(t(R.string.studio_c_intro)));
    Button pick = card(t(R.string.studio_c_pick), modName.isEmpty() ? "" : t(R.string.studio_c_now, modName));
    pick.setOnClickListener(v -> {
      pieceImport = false;
      pickMod();
    });
    content.addView(pick, item());
    if (!skins.isEmpty()) {
      LinearLayout sizes = row();
      sizes.addView(text(t(R.string.studio_v_textures) + " ", 12, DIM, false));
      for (int side : new int[] {0, 128, 256, 512}) {
        Button b = pill(side == 0 ? t(R.string.studio_c_best) : String.valueOf(side), side == convertTex);
        b.setOnClickListener(v -> { convertTex = side; results.clear(); showTab(2); });
        sizes.addView(b, chip());
      }
      content.addView(sizes);
      boolean gta = false;
      for (String[] k : skins) gta |= k[0].endsWith(".dff") || k[0].endsWith(".fbx") || k[0].endsWith(".mesh") || k[0].endsWith(REMAKE);
      if (gta) {
        LinearLayout who = row();
        who.addView(text(t(R.string.studio_c_for) + " ", 12, DIM, false));
        for (String[] f : SKIN_FOR) {
          Button b = pill(f[1], skinFor.equals(f[0]));
          b.setOnClickListener(v -> { skinFor = f[0]; results.clear(); listSkins(); showTab(2); });
          who.addView(b, chip());
        }
        content.addView(who);
        content.addView(note(t(R.string.studio_c_for_note)));
        LinearLayout head = row();
        head.addView(text(t(R.string.studio_c_head) + " ", 12, DIM, false));
        for (boolean on : new boolean[] {false, true}) {
          Button b = pill(t(on ? R.string.studio_c_shown : R.string.studio_c_hidden), keepHead == on);
          b.setOnClickListener(v -> { keepHead = on; results.clear(); showTab(2); });
          head.addView(b, chip());
        }
        content.addView(head);
        content.addView(note(t(R.string.studio_c_head_note)));
      }
      boolean rigged = false;
      for (String[] k : skins) rigged |= k[0].endsWith(".fbx") || k[0].endsWith(".mesh");
      if (rigged) {
        LinearLayout sh = row();
        sh.addView(text(t(R.string.studio_c_shoulders) + " ", 12, DIM, false));
        for (int mm : new int[] {0, 10, 20, 30}) {
          Button b = pill(mm == 0 ? t(R.string.studio_c_as_made) : "+" + mm + " mm", shoulderLift == mm);
          b.setOnClickListener(v -> { shoulderLift = mm; showTab(2); });
          sh.addView(b, chip());
        }
        content.addView(wrap(sh));
        LinearLayout hd = row();
        hd.addView(text(t(R.string.studio_hands_title) + " ", 12, DIM, false));
        for (String[] h : HANDS) {
          Button b = pill(h[0].isEmpty() ? t(R.string.studio_c_hands_own) : h[0].equals("-") ? t(R.string.studio_c_hands_leon) : h[1], handsOf.equals(h[0]));
          b.setOnClickListener(v -> { handsOf = h[0]; showTab(2); });
          hd.addView(b, chip());
        }
        content.addView(wrap(hd));
        content.addView(note(t(R.string.studio_c_rig_note)));
      }
      for (String[] u : udasFiles) {
        String[] items = u[0].endsWith(".mesh") ? xpsItems.get(u[1]) : null;
        if (items == null || items.length == 0) continue;
        java.util.Set<String> on = xpsOn.get(u[1]);
        content.addView(text(t(R.string.studio_c_items, u[0].replace(".mesh", "")), 13, DIM, true));
        LinearLayout pills = row();
        for (String it : items) {
          String key = it.substring(1);
          Button b = pill(key.replace("|", " · "), on.contains(key));
          b.setOnClickListener(v -> {
            if (!on.remove(key)) on.add(key);
            showTab(2);  // the outfits converted keep what they were made with
          });
          pills.addView(b, chip());
        }
        content.addView(wrap(pills));
        content.addView(note(t(R.string.studio_c_items_note)));
      }
      boolean remakeOutfit = false;
      for (String[] k : skins) remakeOutfit |= k[0].endsWith(REMAKE);
      if (remakeOutfit) {
        LinearLayout build = row();
        build.addView(text(t(R.string.studio_c_build) + " ", 12, DIM, false));
        for (boolean on : new boolean[] {true, false}) {
          Button b = pill(t(on ? R.string.studio_c_slim : R.string.studio_c_own), fitLeon == on);
          b.setOnClickListener(v -> { fitLeon = on; results.clear(); showTab(2); });
          build.addView(b, chip());
        }
        content.addView(build);
        content.addView(note(t(R.string.studio_c_build_note)));
      }
      boolean remakeWeapon = false;
      for (String[] u : udasFiles) remakeWeapon |= u[0].endsWith(REMAKE_WEAPON);
      if (remakeWeapon) {
        // (DevJunior, 03.12.2026: "reemplazarlas a gusto") any of Leon's weapons, not only the one it is known as
        LinearLayout into = row();
        into.addView(text(t(R.string.studio_c_into) + " ", 12, DIM, false));
        Button auto = pill("Auto", weaponInto.isEmpty());
        auto.setOnClickListener(v -> { weaponInto = ""; results.clear(); listSkins(); showTab(2); });
        into.addView(auto, chip());
        for (String[] w : LEON_WEAPONS) {
          Button b = pill(weaponWord(w[1]), w[0].equals(weaponInto));
          b.setOnClickListener(v -> { weaponInto = w[0]; results.clear(); listSkins(); showTab(2); });
          into.addView(b, chip());
        }
        content.addView(wrap(into));
        content.addView(note(t(R.string.studio_c_into_note)));
      }
      content.addView(note(convertTex == 0
          ? t(R.string.studio_c_best_note)
          : t(R.string.studio_c_tex_note)));
      for (String[] k : skins) {
        String done = results.get(resultKey(k));
        // (DevJunior, 10.12.2026: "el skin no pierde piezas a pesar de que le quito la espada") an XNALara outfit
        // converted with other items than the ones lit now: the tap converts it again
        final boolean itemsChanged = done != null && (k[0].endsWith(".mesh") ? resultItems.containsKey(resultKey(k))
            && !resultItems.get(resultKey(k)).equals(xpsSummary(k[1]))
            : k[0].endsWith(REMAKE) && !(resultItems.containsKey(resultKey(k)) ? resultItems.get(resultKey(k)) : "")
            .equals(reSummary(k)));
        String detail = k[2].isEmpty()
            ? (files.lastError.isEmpty() ? t(R.string.studio_c_not_on, k[4])
                : t(R.string.studio_c_discs_unread, files.lastError))
            : itemsChanged && k[0].endsWith(REMAKE) ? getString(R.string.studio_re_parts_changed)
            : itemsChanged ? t(R.string.studio_c_other_items, resultItems.get(resultKey(k)), xpsSummary(k[1]))
            : done != null ? t(R.string.studio_converted) + (resultItems.containsKey(resultKey(k)) && !resultItems.get(resultKey(k)).isEmpty()
                ? " (" + resultItems.get(resultKey(k)) + ")" : "")
                + " · " + t(R.string.studio_tap_view) + (k[0].endsWith(".mesh") ? " · " + t(R.string.studio_hold_again) : "")
            : t(R.string.studio_tap_convert, k[3]);
        String head = (k[0].equals(k[4]) ? k[0] : k[0] + " → " + k[4]) + " · " + character(k[4]);
        Button b = card(head, detail);
        if (k[0].endsWith(REMAKE)) {
          android.graphics.drawable.Drawable look = outfitLook(k[1], remakeColours.get(k[1]));
          if (look != null) {
            b.setCompoundDrawablesWithIntrinsicBounds(look, null, null, null);
            b.setCompoundDrawablePadding(dp(12));
          }
        }
        b.setEnabled(!busy && !k[2].isEmpty());
        b.setOnClickListener(v -> {
          if (results.containsKey(resultKey(k)) && k[0].endsWith(REMAKE_WEAPON)) toast(t(R.string.studio_c_weapon_done, k[3]));
          else if (itemsChanged) {
            List<String[]> one = new ArrayList<>();
            one.add(k);
            convert(one, resultKey(k));
          } else if (results.containsKey(resultKey(k))) preview(resultKey(k), k[3]);
          else {
            // Ashley (DevJunior, 25.11.2026: "Ashley stops using the skin in the campaign"): the player's Ashley (pl01,
            // pl05) and the partner at Leon's side in the story (pl11) are three archives; one tap converts the model
            // into each of them that is listed
            List<String[]> rows = new ArrayList<>();
            boolean ashley = k[4].equals("pl01") || k[4].equals("pl05") || k[4].equals("pl11");
            for (String[] o : skins)
              if (o == k || (ashley && o[0].equals(k[0]) && o[1].equals(k[1]) && !o[2].isEmpty()
                  && (o[4].equals("pl01") || o[4].equals("pl05") || o[4].equals("pl11")) && !results.containsKey(resultKey(o))))
                if (!rows.contains(o)) rows.add(o);
            if (!rows.contains(k)) rows.add(0, k);
            convert(rows, resultKey(k));
          }
        });
        if (k[0].endsWith(".mesh")) {
          b.setOnLongClickListener(v -> {
            if (busy || k[2].isEmpty()) return false;
            List<String[]> one = new ArrayList<>();
            one.add(k);
            convert(one, resultKey(k));
            return true;
          });
        }
        content.addView(b, item());
        if (k[0].endsWith(REMAKE) && !k[2].isEmpty()) {
          addReCostumes(k);
          addReParts(k);
        }
      }
      Button all = pill(t(R.string.studio_c_all), false);
      all.setEnabled(!busy);
      all.setOnClickListener(v -> convert(new ArrayList<>(skins), null));
      Button save = pill(t(R.string.studio_save_zip), !results.isEmpty());
      save.setEnabled(!busy && !results.isEmpty());
      save.setOnClickListener(v -> {
        android.content.Intent i = new android.content.Intent(android.content.Intent.ACTION_CREATE_DOCUMENT);
        i.addCategory(android.content.Intent.CATEGORY_OPENABLE);
        i.setType("application/zip");
        i.putExtra(android.content.Intent.EXTRA_TITLE, modName + ".zip");
        try {
          startActivityForResult(i, SAVE_ZIP);
        } catch (Exception e) {
          toast(t(R.string.studio_no_picker, e.getMessage()));
        }
      });
      LinearLayout actions = row();
      actions.addView(all, chip());
      actions.addView(save, chip());
      content.addView(actions);
      if (!results.isEmpty()) {
        content.addView(note(t(R.string.studio_c_done_note)));
      }
    }
    if (convertLog.length() > 0) {
      TextView log = text(convertLog.toString(), 11, DIM, false);
      log.setTypeface(android.graphics.Typeface.MONOSPACE);
      log.setTextIsSelectable(true);
      content.addView(log);
    }
  }

  private String character(String stem) {
    for (String[] c : CHARACTERS)
      if (c[0].equals(stem))
        return c[1].replace("jacket", t(R.string.studio_ch_jacket)).replace("armour", t(R.string.studio_ch_armour))
            .replace("2nd outfit", t(R.string.studio_ch_second)).replace("(outfit", "(" + t(R.string.studio_ch_outfit));
    for (String[] w : LEON_WEAPONS) if (w[0].equals(stem)) return weaponWord(w[1]);
    return t(stem.startsWith("em") ? R.string.studio_ch_enemy : R.string.studio_ch_character);
  }

  // a crash of the Studio's own code (Java) written to a file; shown at the top of the panel at the next start, to
  // copy and send (DevJunior, 11.12.2026: "se cerró …" with nothing to go by)
  private String crashReport;

  private void crashWatch() {
    final java.io.File f = new java.io.File(getFilesDir(), "studio_crash.txt");
    if (f.exists()) {
      try (java.io.FileInputStream in = new java.io.FileInputStream(f)) {
        java.io.ByteArrayOutputStream b = new java.io.ByteArrayOutputStream();
        byte[] buf = new byte[8192];
        for (int n; (n = in.read(buf)) > 0;) b.write(buf, 0, n);
        crashReport = new String(b.toByteArray(), java.nio.charset.StandardCharsets.UTF_8);
      } catch (Exception e) {
        crashReport = null;
      }
    }
    final Thread.UncaughtExceptionHandler before = Thread.getDefaultUncaughtExceptionHandler();
    Thread.setDefaultUncaughtExceptionHandler((th, ex) -> {
      try (java.io.PrintWriter w = new java.io.PrintWriter(new java.io.FileWriter(f))) {
        w.println("CubeEvil4 Studio " + android.os.Build.MODEL + " Android " + android.os.Build.VERSION.RELEASE);
        w.println("tab " + tab + " model " + editModel + " pieces " + editPieces + " picked " + layerPick + " gizmo "
            + pieceGizmoMode);
        ex.printStackTrace(w);
      } catch (Exception ignored) {
        // nothing more to do while closing
      }
      if (before != null) before.uncaughtException(th, ex);
    });
  }

  private void crashShow() {
    if (crashReport == null) return;
    TextView h = text(t(R.string.studio_crash_title), 14, ACCENT, true);
    content.addView(h);
    String shown = crashReport.length() > 1500 ? crashReport.substring(0, 1500) + "…" : crashReport;
    TextView body = text(shown, 10, DIM, false);
    body.setTextIsSelectable(true);
    content.addView(body);
    LinearLayout r = row();
    Button copy = pill(t(R.string.studio_crash_copy), true);
    copy.setOnClickListener(v -> {
      android.content.ClipboardManager cm = (android.content.ClipboardManager) getSystemService(CLIPBOARD_SERVICE);
      if (cm != null) cm.setPrimaryClip(android.content.ClipData.newPlainText("CubeEvil4 Studio", crashReport));
      toast(t(R.string.studio_crash_copied));
    });
    Button close = pill(t(R.string.studio_crash_close), false);
    close.setOnClickListener(v -> {
      new java.io.File(getFilesDir(), "studio_crash.txt").delete();
      crashReport = null;
      showTab(tab);
    });
    r.addView(copy, chip());
    r.addView(close, chip());
    content.addView(r, item());
  }

  private void log(String s) {
    convertLog.append(s).append('\n');
    if (convertLog.length() > 12000) convertLog.delete(0, convertLog.length() - 12000);
  }

  @Override protected void onActivityResult(int request, int result, android.content.Intent data) {
    super.onActivityResult(request, result, data);
    if (result != RESULT_OK || data == null) return;
    if (request == PICK_MOD) {
      List<android.net.Uri> picked = new ArrayList<>();
      if (data.getClipData() != null) {
        for (int i = 0; i < data.getClipData().getItemCount(); i++) picked.add(data.getClipData().getItemAt(i).getUri());
      } else if (data.getData() != null) {
        picked.add(data.getData());
      }
      importMod(picked);
    } else if (request == SAVE_ZIP && data.getData() != null) {
      saveZip(data.getData());
    } else if (request == PICK_PICTURE && data.getData() != null && paintTpl >= 0) {
      paintPicked(data.getData());
    } else if (request == SAVE_MODEL_ZIP && data.getData() != null) {
      paintZip(data.getData());
    } else if (request == SAVE_PACK_ZIP && data.getData() != null) {
      packZip(data.getData());
    } else if (request == PICK_SOURCE && data.getData() != null) {
      sourceFromPhone(data.getData());
    } else if (request == SAVE_PICTURE && data.getData() != null && paintTpl >= 0) {
      android.graphics.Bitmap b = paintBitmap(paintTpl, paintImage, 0);
      try (java.io.OutputStream os = getContentResolver().openOutputStream(data.getData(), "w")) {
        b.compress(android.graphics.Bitmap.CompressFormat.PNG, 100, os);
        toast(t(R.string.studio_e_saved, displayName(data.getData())) + " (" + b.getWidth() + "×" + b.getHeight() + ")");
      } catch (Exception e) {
        toast(t(R.string.studio_not_saved, e.getMessage()));
      }
    } else if (request == PICK_ANIM && data.getData() != null) {
      android.net.Uri u = data.getData();
      java.io.File tmp = new java.io.File(getCacheDir(), "edit_source.dat");
      try (java.io.InputStream in = getContentResolver().openInputStream(u);
           java.io.OutputStream out = new java.io.FileOutputStream(tmp)) {
        byte[] buf = new byte[1 << 16];
        for (int n; (n = in.read(buf)) > 0;) out.write(buf, 0, n);
      } catch (Exception e) {
        toast(t(R.string.studio_cannot_read, e.getMessage()));
        return;
      }
      openEdit(tmp.getPath(), displayName(u));
    } else if (request == SAVE_ANIM && data.getData() != null) {
      java.io.File tmp = new java.io.File(getCacheDir(), "edit_save.dat");
      String why = StudioBridge.editSave(tmp.getPath());
      if (why.isEmpty()) {
        try (java.io.InputStream in = new java.io.FileInputStream(tmp);
             java.io.OutputStream out = getContentResolver().openOutputStream(data.getData())) {
          byte[] buf = new byte[1 << 16];
          for (int n; (n = in.read(buf)) > 0;) out.write(buf, 0, n);
        } catch (Exception e) {
          why = String.valueOf(e.getMessage());
        }
      }
      tmp.delete();
      toast(why.isEmpty() ? t(R.string.studio_e_saved, editName) : t(R.string.studio_not_saved, why));
    } else if (request == SAVE_COPY && data.getData() != null && copyRel != null) {
      final android.net.Uri to = data.getData();
      final String rel = copyRel;
      new Thread(() -> {
        java.io.File tmp = new java.io.File(getCacheDir(), "copy.tmp");
        String why = files.copy(rel, tmp);
        if (why.isEmpty()) {
          try (java.io.InputStream in = new java.io.FileInputStream(tmp);
               java.io.OutputStream out = getContentResolver().openOutputStream(to)) {
            byte[] buf = new byte[1 << 16];
            for (int n; (n = in.read(buf)) > 0;) out.write(buf, 0, n);
          } catch (Exception e) {
            why = String.valueOf(e.getMessage());
          }
        }
        tmp.delete();
        final String w = why;
        main.post(() -> toast(w.isEmpty() ? t(R.string.studio_e_saved, rel) : t(R.string.studio_not_saved, w)));
      }, "studio-copy").start();
    }
  }

  private void work(String what, Runnable job) { work(what, 2, job, null); }

  // `back`: the tab shown meanwhile and after; `after`: on the main thread once it is over
  private void work(String what, int back, Runnable job, Runnable after) {
    busy = true;
    showTab(back);
    toast(what);
    new Thread(() -> {
      try {
        job.run();
      } catch (Throwable t) {
        Log.e(TAG, what, t);
        log("error: " + t);
      }
      main.post(() -> {
        busy = false;
        showTab(back);
        if (after != null) after.run();
      });
    }, "studio-convert").start();
  }

  // the picked files (a .zip, or .udas / .pack files, packed with .lfs or not) into cache/convert
  private void importMod(List<android.net.Uri> picked) {
    final boolean forPiece = pieceImport;  // picked from the model editor: back there, with the list of models open
    pieceImport = false;
    keepEdited();
    work(t(R.string.studio_reading_mod), forPiece ? 3 : 2, () -> {
      convertDir = new java.io.File(getCacheDir(), "convert");
      deleteTree(convertDir);
      java.io.File udas = new java.io.File(convertDir, "udas"), packs = new java.io.File(convertDir, "packs");
      new java.io.File(convertDir, "gta").mkdirs();
      new java.io.File(convertDir, "fbx").mkdirs();
      java.io.File remake = new java.io.File(convertDir, "remake");
      remake.mkdirs();
      udas.mkdirs();
      packs.mkdirs();
      new java.io.File(convertDir, "out").mkdirs();
      skins.clear();
      udasFiles.clear();
      remakeWho.clear();
      results.clear();
      xpsItems.clear();
      xpsOn.clear();
      main.post(resultItems::clear);
      convertLog.setLength(0);
      modName = "";
      for (android.net.Uri u : picked) {
        String name = displayName(u);
        String low = name.toLowerCase(Locale.ROOT);
        if (modName.isEmpty()) modName = cleanName(name);
        if (low.endsWith(".7z") || low.endsWith(".rar")) {
          log(name + ": .7z and .rar cannot be read here yet; unpack it and pick the .udas and .pack files, or "
              + "repack it as .zip");
          continue;
        }
        try (java.io.InputStream in = getContentResolver().openInputStream(u)) {
          if (in == null) continue;
          if (low.endsWith(".zip")) {
            java.util.zip.ZipInputStream zip = new java.util.zip.ZipInputStream(new java.io.BufferedInputStream(in));
            int found = 0;
            for (java.util.zip.ZipEntry e; (e = zip.getNextEntry()) != null;) {
              if (e.isDirectory()) continue;
              String n = e.getName().replace('\\', '/');
              // an RE4 Remake mod: its folders (the base, the colour variants) with natives/STM/... kept as they are
              int nat = n.toLowerCase(Locale.ROOT).indexOf("natives/stm/");
              if (nat >= 0) {
                String low2 = n.toLowerCase(Locale.ROOT);
                if (!low2.contains(".mesh.") && !low2.contains(".mdf2.") && !low2.contains(".tex.")) continue;
                String top = nat == 0 ? "mod" : n.substring(0, nat - 1).replace('/', '_');
                if (top.isEmpty() || top.contains("..")) continue;
                java.io.File dest = new java.io.File(new java.io.File(remake, top), n.substring(nat));
                if (!dest.getCanonicalPath().startsWith(remake.getCanonicalPath())) continue;
                dest.getParentFile().mkdirs();
                store(zip, dest);
                found++;
                continue;
              }
              // (Mods, 09.12.2026) an RE4 Remake mod's preview picture (pic.jpg beside natives/, as the mod managers
              // show it): kept with its folder (remake/<top>/_preview.*) for the list
              String base = n.substring(n.lastIndexOf('/') + 1).toLowerCase(Locale.ROOT);
              if (n.lastIndexOf('/') > 0 && (base.equals("pic.jpg") || base.equals("pic.png") || base.equals("pic.jpeg")
                  || base.equals("preview.jpg") || base.equals("preview.png") || base.equals("screenshot.jpg")
                  || base.equals("screenshot.png"))) {
                String top = n.substring(0, n.lastIndexOf('/')).replace('/', '_');
                if (!top.contains("..")) {
                  java.io.File pic = new java.io.File(new java.io.File(remake, top), "_preview" + base.substring(base.lastIndexOf('.')));
                  pic.getParentFile().mkdirs();
                  store(zip, pic);
                  continue;
                }
              }
              // a rigged model (.fbx, XNALara's .mesh) and its pictures: each zip folder in a folder of its own (two
              // XNALara models are both generic_item.mesh; DevJunior, 26.11.2026)
              String lowN = n.toLowerCase(Locale.ROOT);
              if (lowN.endsWith(".fbx") || lowN.endsWith(".mesh") || lowN.endsWith(".png") || lowN.endsWith(".tga")
                  || lowN.endsWith(".jpg") || lowN.endsWith(".jpeg")) {
                int cut = n.lastIndexOf('/');
                String dir = cut <= 0 ? "model" : n.substring(0, cut).replace('/', '_');
                if (dir.contains("..")) continue;
                java.io.File rig = new java.io.File(new java.io.File(new java.io.File(convertDir, "fbx"), dir),
                    lowN.substring(lowN.lastIndexOf('/') + 1));
                rig.getParentFile().mkdirs();
                store(zip, rig);
                found++;
                continue;
              }
              java.io.File dest = destination(n.substring(n.lastIndexOf('/') + 1), udas, packs);
              if (dest == null) continue;
              store(zip, dest);
              found++;
            }
            log(name + ": " + found + " files to convert");
          } else {
            java.io.File dest = destination(name, udas, packs);
            if (dest == null) log(name + ": not a .udas or .pack file, left out");
            else store(in, dest);
          }
        } catch (Exception e) {
          log(name + ": " + e.getMessage());
        }
      }
      if (modName.isEmpty()) modName = "UHD skin";
      // .lfs (the PC release's packing) unpacked, then the skins listed against the discs
      java.io.File[] all = concat(udas.listFiles(), packs.listFiles());
      for (java.io.File f : all) {
        if (!f.getName().toLowerCase(Locale.ROOT).endsWith(".lfs")) continue;
        java.io.File out = new java.io.File(f.getParentFile(), f.getName().substring(0, f.getName().length() - 4));
        String why = StudioBridge.unpackLfs(f.getAbsolutePath(), out.getAbsolutePath());
        if (!why.isEmpty()) log(f.getName() + ": " + why);
        f.delete();
      }
      udasFiles.clear();
      remakeWho.clear();
      java.io.File[] found = udas.listFiles();
      if (found != null) {
        java.util.Arrays.sort(found);
        for (java.io.File f : found) {
          udasFiles.add(new String[] {f.getName().toLowerCase(Locale.ROOT).replace(".udas", ""), f.getAbsolutePath()});
        }
      }
      java.io.File[] gta = new java.io.File(convertDir, "gta").listFiles();
      if (gta != null) {
        java.util.Arrays.sort(gta);
        for (java.io.File f : gta) if (f.getName().endsWith(".dff")) udasFiles.add(new String[] {f.getName(), f.getAbsolutePath()});
      }
      // rigged models: .fbx, and XNALara's .mesh (listed by its folder's name: they are all generic_item.mesh)
      java.util.ArrayDeque<java.io.File> rigDirs = new java.util.ArrayDeque<>();
      rigDirs.add(new java.io.File(convertDir, "fbx"));
      while (!rigDirs.isEmpty()) {
        java.io.File[] in = rigDirs.poll().listFiles();
        if (in == null) continue;
        java.util.Arrays.sort(in);
        for (java.io.File f : in) {
          if (f.isDirectory()) rigDirs.add(f);
          else if (f.getName().endsWith(".fbx")) udasFiles.add(new String[] {f.getName(), f.getAbsolutePath()});
          else if (f.getName().endsWith(".mesh")) {
            String folder = f.getParentFile().getName();
            udasFiles.add(new String[] {(folder.equals("fbx") ? f.getName().replace(".mesh", "") : folder) + ".mesh",
                f.getAbsolutePath()});
          }
        }
      }
      // RE4 Remake mods: the folder with the character meshes, and each colour variant laid over it; weapons (meshes
      // under Character/wp/wpNN/wpNNNN) each on its own, a folder with only textures of a weapon as its variant
      java.io.File[] tops = remake.listFiles();
      if (tops != null) {
        java.util.Arrays.sort(tops);
        java.io.File base = null;
        java.util.Map<String, java.io.File> weaponBase = new java.util.TreeMap<>();
        java.util.Map<java.io.File, java.util.Set<String>> weaponTex = new java.util.LinkedHashMap<>();
        for (java.io.File t : tops) {
          if (!t.isDirectory()) continue;
          java.util.Set<String> meshes = new java.util.TreeSet<>(), any = new java.util.TreeSet<>();
          weaponIds(t, meshes, any);
          if (!meshes.isEmpty()) {
            for (String wp : meshes) {
              udasFiles.add(new String[] {t.getName() + " · " + wp + REMAKE_WEAPON, t.getAbsolutePath(), wp});
              if (!weaponBase.containsKey(wp)) weaponBase.put(wp, t);
            }
          } else if (!any.isEmpty()) {
            weaponTex.put(t, any);
          } else if (base == null && hasMesh(t)) {
            base = t;
          }
        }
        for (java.util.Map.Entry<java.io.File, java.util.Set<String>> v : weaponTex.entrySet()) {
          for (String wp : v.getValue()) {
            java.io.File b = weaponBase.get(wp);
            if (b == null) continue;
            udasFiles.add(new String[] {v.getKey().getName() + " · " + wp + REMAKE_WEAPON,
                b.getAbsolutePath() + "\n" + v.getKey().getAbsolutePath(), wp});
          }
        }
        if (base != null) {
          udasFiles.add(new String[] {base.getName() + REMAKE, base.getAbsolutePath()});
          for (java.io.File t : tops) {
            if (t.equals(base) || !t.isDirectory() || weaponTex.containsKey(t) || weaponBase.containsValue(t)) continue;
            boolean game = false;  // a folder with only its preview picture (no files of the game) is no variant
            String[] inside = t.list();
            if (inside != null) for (String i : inside) game |= i.equalsIgnoreCase("natives");
            if (!game) continue;
            udasFiles.add(new String[] {t.getName() + REMAKE, base.getAbsolutePath() + "\n" + t.getAbsolutePath()});
          }
        } else if (tops.length > 0 && weaponBase.isEmpty()) {
          log("RE4 Remake files without a .mesh: only outfits and weapons with their meshes are converted here");
        }
      }
      listSkins();
      // an XNALara model's optional items (Dante: his coat, his bare arms, weapons), as XNALara shows them at first
      for (String[] u : udasFiles) {
        if (!u[0].endsWith(".mesh") || xpsItems.containsKey(u[1])) continue;
        String[] items = StudioBridge.xpsOptions(u[1]);
        xpsItems.put(u[1], items);
        java.util.Set<String> on = java.util.Collections.newSetFromMap(new java.util.concurrent.ConcurrentHashMap<>());
        for (String it : items) if (it.startsWith("+")) on.add(it.substring(1));
        xpsOn.put(u[1], on);
        if (items.length > 0) log(u[0] + ": " + items.length + " items that come and go (see the list)");
      }
      // each outfit's colours (its colour maps sampled), so the variants are told apart before converting
      remakeColours.clear();
      for (String[] u : udasFiles) {
        if (!u[0].endsWith(REMAKE)) continue;
        String[] costumes = StudioBridge.reCostumes(u[1].split("\n"));
        if (costumes != null) reCostumeList.put(u[1], costumes);
        String c = StudioBridge.reColours(u[1].split("\n"), 3);
        if (!c.isEmpty()) {
          remakeColours.put(u[1], c);
          log(u[0] + ": colours " + c.replace(",", " "));
        }
      }
      String[] packNames = packs.list();
      log(skins.size() + " skins, " + (packNames == null ? 0 : packNames.length) + " texture packs");
      if (skins.isEmpty()) {
        log("No em/plXX.udas, .dff, .fbx or RE4 Remake .mesh in what was picked: this converts UHD skins of the PC release, "
            + "GTA San Andreas ped skins, rigged .fbx models and outfits of the RE4 Remake.");
      }
    }, forPiece ? this::chooseSource : null);
  }

  // each PC skin against the disc archives it goes into (several for PC_ONLY); again when the discs could not be read
  private void listSkins() {
    files.lastError = "";
    List<String[]> out = new ArrayList<>();
    for (String[] u : udasFiles) {
      List<String> targets = new ArrayList<>();
      if (u[0].endsWith(".dff") || u[0].endsWith(".fbx") || u[0].endsWith(".mesh") || u[0].endsWith(REMAKE)) {
        String who = !skinFor.isEmpty() ? skinFor
            : u[0].endsWith(REMAKE) ? whoFor(u[1].split("\n")[0]) : whoByName(u[0] + " " + u[1]);
        targets.addAll(java.util.Arrays.asList(
            who.equals("ashley") ? ASHLEY_ON : who.equals("ada") ? ADA_ON : GTA_ON));
      }
      else if (u[0].endsWith(REMAKE_WEAPON)) {
        String known = StudioBridge.reWeaponTarget(u[2]);
        if (!weaponInto.isEmpty()) targets.add(weaponInto);  // the one picked under "Into"
        else if (!known.isEmpty()) targets.add(known);
        else for (String[] w : WEAPONS) targets.add(w[0]);
      } else targets.add(u[0]);
      for (String[] alt : PC_ONLY) {
        if (alt[0].equals(u[0])) {
          targets.clear();
          for (int t = 1; t < alt.length; t++) targets.add(alt[t]);
        }
      }
      for (String target : targets) {
        String rel = "", file = "";
        for (String disc : new String[] {"disc1", "disc2"}) {
          for (String ext : new String[] {".drs", ".das"}) {
            String r = disc + "/files/em/" + target + ext;
            if (rel.isEmpty() && files.size(r) >= 0) {
              rel = r;
              file = target + ext;
            }
          }
        }
        out.add(new String[] {u[0], u[1], rel, file, target, u.length > 2 ? u[2] : ""});
      }
    }
    skins.clear();
    skins.addAll(out);
  }

  // whom an RE4 Remake outfit was made for: its meshes' folder (character/ch/cha1NN Ashley, cha2NN Ada, else Leon)
  // Auto for a GTA skin (DevJunior, 25.11.2026: an Ashley skin went on Leon): by its file and folder names, "ashley"
  // -> Ashley, "ada" as a word -> Ada, else Leon
  static String whoByName(String names) {
    String n = names.toLowerCase(Locale.ROOT);
    if (n.contains("ashley")) return "ashley";
    if (n.matches("(?s).*(^|[^a-z])ada([^a-z]|$).*") || n.contains("adawong")) return "ada";
    return "";
  }

  private String whoFor(String base) {
    String known = remakeWho.get(base);
    if (known != null) return known;
    String who = "";
    java.util.ArrayDeque<java.io.File> todo = new java.util.ArrayDeque<>();
    todo.add(new java.io.File(base));
    while (!todo.isEmpty() && who.isEmpty()) {
      java.io.File d = todo.poll();
      java.io.File[] in = d.listFiles();
      if (in == null) continue;
      for (java.io.File f : in) {
        if (f.isDirectory()) todo.add(f);
        else if (f.getName().toLowerCase(Locale.ROOT).contains(".mesh")) {
          String path = f.getAbsolutePath().toLowerCase(Locale.ROOT).replace('\\', '/');
          if (path.contains("/ch/cha1/")) who = "ashley";
          else if (path.contains("/ch/cha2/")) who = "ada";
          else if (path.contains("/ch/cha0/")) who = "leon";
        }
      }
    }
    remakeWho.put(base, who);
    return who;
  }

  private static java.io.File destination(String name, java.io.File udas, java.io.File packs) {
    String low = name.toLowerCase(Locale.ROOT);
    if (low.matches("(pl|em)[0-9a-f]{2}\\.udas(\\.lfs)?")) return new java.io.File(udas, low);
    if (low.endsWith(".dff") || low.endsWith(".txd")) return new java.io.File(new java.io.File(udas.getParentFile(), "gta"), low);
    // a rigged model as .fbx with its pictures beside it (DevJunior, 25.11.2026)
    if (low.endsWith(".fbx") || low.endsWith(".mesh") || low.endsWith(".png") || low.endsWith(".tga") || low.endsWith(".jpg")
        || low.endsWith(".jpeg"))
      return new java.io.File(new java.io.File(udas.getParentFile(), "fbx"), low);
    if (low.endsWith(".pack") || low.endsWith(".pack.lfs")) return new java.io.File(packs, low);
    return null;
  }

  // RE4 Remake mods (Leon outfits of the PC release, RE Engine): an entry's name ends with this
  private static final String REMAKE = " (RE4 Remake)";
  // RE4 Remake weapon mods (natives/STM/_Chainsaw/Character/wp/wpNN/wpNNNN): an entry's name ends with this
  private static final String REMAKE_WEAPON = " (RE4 Remake weapon)";

  // the weapons (wpNNNN) a folder of an RE4 Remake mod holds files of: with a .mesh in `meshes`, any file in `any`
  private static void weaponIds(java.io.File dir, java.util.Set<String> meshes, java.util.Set<String> any) {
    java.io.File[] in = dir.listFiles();
    if (in == null) return;
    for (java.io.File f : in) {
      if (f.isDirectory()) {
        weaponIds(f, meshes, any);
        continue;
      }
      String p = f.getAbsolutePath().replace('\\', '/').toLowerCase(Locale.ROOT);
      java.util.regex.Matcher m = java.util.regex.Pattern.compile("/character/wp/wp[0-9]{2}/(wp[0-9]{4})/").matcher(p);
      if (!m.find()) continue;
      any.add(m.group(1));
      if (f.getName().toLowerCase(Locale.ROOT).contains(".mesh.")) meshes.add(m.group(1));
    }
  }

  private static boolean hasMesh(java.io.File dir) {
    java.io.File[] in = dir.listFiles();
    if (in == null) return false;
    for (java.io.File f : in) {
      if (f.isDirectory() ? hasMesh(f) : f.getName().toLowerCase(Locale.ROOT).contains(".mesh.")) return true;
    }
    return false;
  }

  // the .txd of a .dff: the one of the same name, else the only one picked ("" none)
  private static String txdFor(String dffPath) {
    java.io.File dff = new java.io.File(dffPath);
    java.io.File same = new java.io.File(dff.getParentFile(), dff.getName().replaceAll("\\.dff$", ".txd"));
    if (same.isFile()) return same.getAbsolutePath();
    String[] all = dff.getParentFile().list();
    String only = "";
    int n = 0;
    if (all != null) for (String a : all) if (a.endsWith(".txd")) { only = a; n++; }
    return n == 1 ? new java.io.File(dff.getParentFile(), only).getAbsolutePath() : "";
  }

  private static void store(java.io.InputStream in, java.io.File dest) throws java.io.IOException {
    try (java.io.OutputStream out = new java.io.FileOutputStream(dest)) {
      byte[] buf = new byte[1 << 16];
      for (int n; (n = in.read(buf)) > 0;) out.write(buf, 0, n);
    }
  }

  private void convert(List<String[]> which, String preview) {
    work(t(R.string.studio_c_converting), () -> {
      java.io.File packDir = new java.io.File(convertDir, "packs"), out = new java.io.File(convertDir, "out");
      String[] packNames = packDir.list();
      List<String> packs = new ArrayList<>();
      if (packNames != null) for (String n : packNames) if (n.endsWith(".pack")) packs.add(new java.io.File(packDir, n).getAbsolutePath());
      int n = 0;
      String firstDone = null;
      for (String[] k : which) {
        n++;
        if (k[2].isEmpty()) {
          log("── " + k[0] + " → " + k[4] + ": not on the discs the Studio can read, left out"
              + (files.lastError.isEmpty() ? "" : " (" + files.lastError + ")"));
          continue;
        }
        if (which.size() > 1) {
          final String step = t(R.string.studio_c_step, n, which.size());
          main.post(() -> toast(step));
        }
        java.io.File disc = new java.io.File(convertDir, "disc_" + k[3]);
        String why = files.copy(k[2], disc);
        if (!why.isEmpty()) {
          log(k[0] + " → " + k[3] + ": the disc's file cannot be read: " + why);
          continue;
        }
        // each skin its own folder: several skins of one .zip into the same archive keep their own results
        java.io.File skinDir = new java.io.File(out, Integer.toHexString((k[0] + "\n" + k[1]).hashCode()));
        skinDir.mkdirs();
        java.io.File dest = new java.io.File(skinDir, k[3]);
        String r = "";
        for (int tex : convertTex == 0 ? new int[] {512, 256, 128} : new int[] {convertTex}) {
          r = convertOne(k, disc, dest, packs, tex);
          if (r.startsWith("ok\n") || !r.contains("too large")) {
            if (convertTex == 0) r = r.replaceFirst("\n", "\ntextures up to " + tex + " (Best)\n");
            break;
          }
        }
        disc.delete();
        boolean ok = r.startsWith("ok\n");
        log("── " + k[0] + " → " + k[3] + " · " + character(k[4]) + (ok ? ": converted" : ": failed"));
        log(r.substring(r.indexOf('\n') + 1).trim());
        if (ok) {
          results.put(resultKey(k), dest.getAbsolutePath());
          main.post(() -> historyDrop(dest.getPath()));  // converted anew: the steps back were of the old file
          if (firstDone == null && !k[0].endsWith(REMAKE_WEAPON)) firstDone = resultKey(k);
        }
      }
      // "Convert all" (no skin tapped): the first one converted on the view, not an empty view
      final String show = preview != null && results.containsKey(preview) ? preview : firstDone;
      if (show != null) {
        String file = null;
        for (String[] k : which) if (resultKey(k).equals(show)) file = k[3];
        final String f = file;
        main.post(() -> preview(show, f));
      }
    });
  }

  // one conversion with textures up to `convertTex` (a side)
  private String convertOne(String[] k, java.io.File disc, java.io.File dest, List<String> packs, int convertTex) {
    return k[0].endsWith(REMAKE_WEAPON)
        ? StudioBridge.convertReWeapon(disc.getAbsolutePath(), k[3], k[1].split("\n"), k[5], convertTex,
            dest.getAbsolutePath())
        : k[0].endsWith(REMAKE)
        ? convertRe(k, disc, dest, convertTex)
        : k[0].endsWith(".mesh")
        ? convertXps(k, disc, dest, convertTex)
        : k[0].endsWith(".fbx")
        ? StudioBridge.convertFbx(disc.getAbsolutePath(), k[3], k[1], convertTex, keepHead, shoulderLift, handsArg(),
            dest.getAbsolutePath())
        : k[0].endsWith(".dff")
        ? StudioBridge.convertDff(disc.getAbsolutePath(), k[3], k[1], txdFor(k[1]), convertTex, keepHead, fitLeon,
            dest.getAbsolutePath())
        : StudioBridge.convertSkin(disc.getAbsolutePath(), k[3], k[1], packs.toArray(new String[0]), convertTex,
            dest.getAbsolutePath());
  }

  // an RE4 Remake outfit with the pieces left out that are off in its list
  private String convertRe(String[] k, java.io.File disc, java.io.File dest, int tex) {
    final String sum = reSummary(k);
    String r = StudioBridge.convertReMod(disc.getAbsolutePath(), k[3], k[1].split("\n"), tex, keepHead, fitLeon,
        reHide(k), dest.getAbsolutePath());
    if (r.startsWith("ok\n")) main.post(() -> resultItems.put(resultKey(k), sum));
    return r;
  }

  // (DevJunior, 16.12.2026) under an RE4 Remake outfit: its pieces, each to leave out before converting (the eye of
  // the layers in Edit only hides a piece on the view). The list is read once, from the meshes alone.
  private void addReParts(String[] k) {
    final String key = rePartsKey(k);
    final boolean open = key.equals(rePartsOpen);
    Button toggle = pill(getString(open ? R.string.studio_re_parts_hide_list : R.string.studio_re_parts_show_list)
        + (reHide(k).length > 0 ? " · " + reSummary(k) : ""), open);
    toggle.setEnabled(!busy);
    toggle.setOnClickListener(v -> {
      rePartsOpen = open ? null : key;
      if (!open && !reParts.containsKey(key)) {
        work(getString(R.string.studio_re_parts_reading), () -> {
          String c = reCostume.containsKey(key) ? reCostume.get(key) : "";
          String[] list = StudioBridge.reParts(k[1].split("\n"), k[3], c);
          reParts.put(key, list == null ? new String[0] : list);
          main.post(() -> showTab(2));
        });
      } else {
        showTab(2);
      }
    });
    LinearLayout r = row();
    r.addView(toggle, chip());
    content.addView(r);
    if (!open || !reParts.containsKey(key)) return;
    String[] parts = reParts.get(key);
    if (parts.length == 0) {
      content.addView(note(getString(R.string.studio_re_parts_none)));
      return;
    }
    java.util.Set<String> off = reOff.computeIfAbsent(key,
        x -> java.util.Collections.newSetFromMap(new java.util.concurrent.ConcurrentHashMap<>()));
    String mesh = null;
    LinearLayout pills = null;
    for (String p : parts) {
      String[] f = p.split("\\|");
      if (f.length < 3) continue;
      if (!f[0].equals(mesh)) {
        if (pills != null) content.addView(wrap(pills));
        mesh = f[0];
        content.addView(text(f[0].replaceAll("\\.mesh\\..*$", ""), 12, DIM, true));
        pills = row();
      }
      final String piece = f[0] + "|" + f[1].toLowerCase(java.util.Locale.ROOT);
      Button b = pill(f[1] + " · " + f[2], !off.contains(piece));
      b.setEnabled(!busy);
      b.setOnClickListener(v -> {
        if (!off.remove(piece)) off.add(piece);
        showTab(2);
      });
      pills.addView(b, chip());
    }
    if (pills != null) content.addView(wrap(pills));
    content.addView(note(getString(R.string.studio_re_parts_note)));
  }

  private String convertXps(String[] k, java.io.File disc, java.io.File dest, int tex) {
    String[][] c = xpsChoice(k[1]);
    String r = StudioBridge.convertXps(disc.getAbsolutePath(), k[3], k[1], tex, keepHead, c[0], c[1], shoulderLift,
        handsArg(), dest.getAbsolutePath());
    if (r.startsWith("ok\n") && xpsItems.containsKey(k[1])) {
      final String sum = xpsSummary(k[1]);
      main.post(() -> resultItems.put(resultKey(k), sum));
    }
    return r;
  }

  // the converted archive on the view, as the game will put it together
  private void preview(String stem, String file) {
    String path = results.get(stem);
    if (path == null) return;
    shownSkin = stem.substring(0, stem.lastIndexOf('\n'));
    String why = StudioBridge.openArchive(path, file);
    if (!why.isEmpty()) {
      toast(file + ": " + why);
      return;
    }
    archivePath = null;
    archiveName = modName + " · " + file;
    viewFile = file;
    String w = StudioBridge.loadComplete();
    if (!w.isEmpty()) {
      toast(file + ": " + w);
      return;
    }
    modelLoaded = true;
    length = 0;
    frame = 0;
    title.setText(archiveName);
    updateInfo();
    frameModel();
  }

  // the pack the game imports: <mod>/em/plXX.drs (Mods › import)
  private void saveZip(android.net.Uri uri) {
    work(t(R.string.studio_c_saving), () -> {
      String folder = modName.replaceAll("[^A-Za-z0-9 _.-]", "").trim();
      if (folder.isEmpty()) folder = "UHD skin";
      try (java.io.OutputStream os = getContentResolver().openOutputStream(uri, "w");
           java.util.zip.ZipOutputStream zip = new java.util.zip.ZipOutputStream(new java.io.BufferedOutputStream(os))) {
        // one skin per pack: the one on the view (several skins of one .zip each saved on its own)
        java.util.Set<String> skinsDone = new java.util.LinkedHashSet<>();
        for (String key : results.keySet()) skinsDone.add(key.substring(0, key.lastIndexOf('\n')));
        final String pick = skinsDone.contains(shownSkin) ? shownSkin : skinsDone.iterator().next();
        if (skinsDone.size() > 1) {
          String name = pick.substring(0, pick.indexOf('\n')).replaceAll("\\.[A-Za-z0-9]+$", "");
          folder = (folder + " - " + name).replaceAll("[^A-Za-z0-9 _.-]", "").trim();
        }
        int saved = 0;
        for (java.util.Map.Entry<String, String> r : results.entrySet()) {
          if (!r.getKey().startsWith(pick + "\n")) continue;
          saved++;
          java.io.File f = new java.io.File(r.getValue());
          zip.putNextEntry(new java.util.zip.ZipEntry(folder + "/em/" + f.getName()));
          try (java.io.InputStream in = new java.io.FileInputStream(f)) {
            byte[] buf = new byte[1 << 16];
            for (int n; (n = in.read(buf)) > 0;) zip.write(buf, 0, n);
          }
          zip.closeEntry();
        }
        log("saved: " + folder + " (" + saved + " archives)"
            + (skinsDone.size() > 1 ? "; " + (skinsDone.size() - 1) + " other skins converted: view one and save it too" : ""));
      } catch (Exception e) {
        log("cannot be saved: " + e.getMessage());
      }
    });
  }

  private String displayName(android.net.Uri u) {
    try (android.database.Cursor c = getContentResolver().query(u,
             new String[] {android.provider.OpenableColumns.DISPLAY_NAME}, null, null, null)) {
      if (c != null && c.moveToFirst() && c.getString(0) != null) return c.getString(0);
    } catch (Exception ignored) {
    }
    String p = u.getLastPathSegment();
    return p == null ? "mod" : p.substring(p.lastIndexOf('/') + 1);
  }

  // "Jill as Ashley-1234-1-0-1700000000.zip" -> "Jill as Ashley" (the Nexus download's numbers dropped)
  static String cleanName(String file) {
    String n = file.replaceAll("(?i)\\.(zip|7z|rar|udas|lfs|pack)$", "");
    n = n.replaceAll("(?i)\\.(udas|pack)$", "");
    n = n.replaceAll("(-\\d+)+$", "").replace('_', ' ').replaceAll("[^A-Za-z0-9 .-]", "").trim();
    return n.length() > 40 ? n.substring(0, 40).trim() : n;
  }

  private static java.io.File[] concat(java.io.File[] a, java.io.File[] b) {
    List<java.io.File> out = new ArrayList<>();
    if (a != null) out.addAll(java.util.Arrays.asList(a));
    if (b != null) out.addAll(java.util.Arrays.asList(b));
    return out.toArray(new java.io.File[0]);
  }

  private static void deleteTree(java.io.File f) {
    java.io.File[] children = f.listFiles();
    if (children != null) for (java.io.File c : children) deleteTree(c);
    f.delete();
  }

  // ---- Edit: the animations (Mods, 26.11.2026, DevJunior: "I want to edit the animations I have and take them to the
  // game myself"; "choose and adjust", good controls). A motion archive (a mod pack's melee/move.dat, finish.dat, or a
  // .dat from the phone) is opened in cpp/studio_motion_edit.cpp; one animation of it plays on the model; a bone is
  // turned on X, Y, Z (or the body moved) over a range of frames with a soft edge; the speed changes; undo; the result
  // is saved as a .dat for the mod pack's melee folder.
  private static final int PICK_ANIM = 44, SAVE_ANIM = 45;
  private String editName = "";      // the open archive's file name ("" none)
  private String[] editClips = {};
  private int editClip = -1;          // index into editClips
  private int editPart = 3;           // the bone (part number); -1 the body's position (root, mm); -10 - k IK target k
  private static final int IK_ENDS = 4;  // the hands, the feet (studio_e_ik)
  private final float[] editDelta = new float[3];  // degrees, or mm for the body
  private int editFrom = 0, editTo = -1, editFade = 8, editSpeedPct = 100;
  private int editGizmo = 2;          // the gizmo: 1 move (hands, feet, the root: IK), 2 turn
  // what a gizmo drag changes (DevJunior, 26.11.2026: "I fix the twisted hands but the other frames bring them back"):
  // 0 this frame (the frames around adapt), 1 From..To, 2 the whole animation, 3 a key pose (DevJunior, 13.12.2026:
  // "muevo las manos con las flechas y círculos para ajustar una posición y las manos se mueven mucho en lugar de ser
  // una animación progresiva"): the change is whole at this frame and eases from the bone's key before it (or the
  // clip's start) and into its key after it (or the clip's end), so the poses set follow each other step by step
  private int editScope = 3;
  // the key poses set per clip and bone ("entry:part")
  private final Map<String, java.util.TreeSet<Integer>> editKeys = new java.util.HashMap<>();

  // the clip's frames changed (cut, delete, repeat, reverse, speed): its keys no longer stand where they were
  private void dropKeys() {
    final String clip = clipEntry() + ":";
    editKeys.keySet().removeIf(k -> k.startsWith(clip));
  }

  // f0, f1, fade, fadeOut for a change of `part` at frame f: as the scope says; a key pose remembered
  private int[] editRange(int part, int f) {
    final int last = clipLast();
    if (editScope == 3) {
      java.util.TreeSet<Integer> keys = editKeys.computeIfAbsent(clipEntry() + ":" + part, k -> new java.util.TreeSet<>());
      Integer before = keys.lower(f), after = keys.higher(f);
      int from = before == null ? 0 : before, to = after == null ? last : after;
      keys.add(f);
      // the weight reaches 0 on the key before and the key after (on the clip's first and last frame without one)
      return new int[] {f, f, Math.max(0, f - from - 1), Math.max(0, to - f - 1)};
    }
    int f0 = editScope == 2 ? 0 : editScope == 1 ? editFrom : f;
    int f1 = editScope == 2 ? last : editScope == 1 ? (editTo < 0 ? last : editTo) : f;
    return new int[] {f0, f1, editFade, -1};
  }
  private int dragAxis = -1;          // the gizmo axis being dragged
  private float dragX0, dragY0, dragAmount;

  private String boneName(int part) {
    if (part <= -10) return t(R.string.studio_e_ik).split("\\|")[-10 - part];
    if (part < 0) return t(R.string.studio_e_body);
    String[] bones = t(R.string.studio_e_bones).split("\\|", -1);
    String n = part < bones.length ? bones[part] : "";
    return n.isEmpty() ? t(R.string.studio_e_bone) + " " + part : n + " (" + part + ")";
  }

  private int clipEntry() { return editClip < 0 ? -1 : Integer.parseInt(editClips[editClip].split("\\|", 4)[0]); }
  private int clipLast() { return editClip < 0 ? 0 : Integer.parseInt(editClips[editClip].split("\\|", 4)[1]); }
  private int clipCode() { return editClip < 0 ? -1 : Integer.parseInt(editClips[editClip].split("\\|", 4)[2]); }
  private String clipLabel(int i) {
    String[] c = editClips[i].split("\\|", 4);
    return t(R.string.studio_e_clip, c[3], c[1]);
  }

  // the weapon in the hand for a weapon's animation (DevJunior, 26.11.2026: "the animations with weapons do not show:
  // use the weapon models we have"): the handguns' codes the Handgun (wep01) or the Red9 set's (wep06), the shotgun's
  // the shotgun (wep07); 0 auto, 1 none, 2 handgun, 3 Red9 set, 4 shotgun
  private int editWeaponPick = 0;
  private static final String[][] EDIT_WEAPONS = {
      {"Auto", ""}, {"None", ""}, {"Handgun", "em/wep01.drs"}, {"Red9 set", "em/wep06.drs"}, {"Shotgun", "em/wep07.drs"}};
  private String shownWeapon = "";

  private void updateWeapon() {
    if (editWeapons && !fitWeapon.isEmpty()) return;  // the Weapons view's weapon stays in the hand
    int pick = editWeaponPick;
    if (pick == 0) {
      int c = clipCode();
      pick = (c >= 0xB4 && c <= 0xB6) || (c >= 0xC0 && c <= 0xC6) ? 3 : (c >= 0xB0 && c <= 0xBE) || (c >= 0xC8 && c <= 0xCB) ? 2
          : c >= 0x90 && c <= 0x9B ? 4 : 1;
    }
    String rel = pick >= 2 ? discFile(EDIT_WEAPONS[pick][1]) : null;
    String want = rel == null ? "" : rel;
    if (want.equals(shownWeapon)) return;
    String path = rel == null ? "" : files.path(rel);
    if (path == null) path = "";
    // the gun model: entry 2 of the handguns' archives, entry 1 of the shotgun's
    int bin = pick == 4 ? 1 : 2;
    String why = StudioBridge.editWeapon(path, path.isEmpty() ? "" : rel.substring(rel.lastIndexOf('/') + 1), bin, -1);
    if (!why.isEmpty()) toast(t(R.string.studio_w_weapon) + ": " + why);
    shownWeapon = path.isEmpty() ? "" : want;
  }

  // the part the view's handles mark: the bone, the IK target's hand or foot, the root for the body's position
  private int overlayPart() {
    if (editPart <= -10) return new int[] {10, 16, 20, 24}[-10 - editPart];
    return editPart < 0 ? 0 : editPart;
  }

  private void updateOverlay() {
    if (tab == 3 && editClip >= 0 && modelLoaded && !editModel) StudioBridge.editOverlay(clipEntry(), overlayPart(), editGizmo);
    else StudioBridge.editOverlay(-1, -1, 0);
  }

  // a touch in the view while editing: a circle chooses its bone, a gizmo axis dragged changes the pose at this frame
  // (the frames around adapt over "Adapt"); anything else turns the camera as before
  private boolean editTouch(MotionEvent e) {
    if (tab == 3 && editModel) return piecesTouch(e);
    if (tab != 3 || editClip < 0 || !modelLoaded) return false;
    final float x = e.getX(), y = e.getY();
    switch (e.getActionMasked()) {
      case MotionEvent.ACTION_DOWN: {
        int hit = StudioBridge.editPick(x, y);
        if (hit >= 100) {
          dragAxis = hit - 100;
          dragX0 = x;
          dragY0 = y;
          dragAmount = 0;
          playing = false;
          play.setText(t(R.string.studio_v_play));
          return true;
        }
        if (hit >= 0) {
          editPart = hit;
          editDelta[0] = editDelta[1] = editDelta[2] = 0;
          if (editGizmo == 1 && hit != 0 && hit != 10 && hit != 16 && hit != 20 && hit != 24) editGizmo = 2;
          showTab(3);
          toast(boneName(hit));
          return true;
        }
        return false;
      }
      case MotionEvent.ACTION_MOVE:
        if (dragAxis < 0) return false;
        dragAmount = StudioBridge.editDrag(dragAxis, dragX0, dragY0, x, y);
        StudioBridge.editDragLive(dragAxis, dragAmount);
        frameLabel.setText(editGizmo == 1 ? String.format(Locale.ROOT, "%s %+.0f mm", "XYZ".charAt(dragAxis), dragAmount)
            : String.format(Locale.ROOT, "%s %+.0f°", "XYZ".charAt(dragAxis), Math.toDegrees(dragAmount)));
        return true;
      case MotionEvent.ACTION_UP:
      case MotionEvent.ACTION_CANCEL:
        if (dragAxis < 0) return false;
        int axis = dragAxis;
        dragAxis = -1;
        StudioBridge.editDragLive(-1, 0);
        if (e.getActionMasked() == MotionEvent.ACTION_UP && Math.abs(dragAmount) > 1e-3f) applyGizmo(axis, dragAmount);
        return true;
      default:
        return dragAxis >= 0;
    }
  }

  private void applyGizmo(int axis, float amount) {
    int part = overlayPart(), f = Math.round(frame);
    float[] d = new float[3];
    d[axis] = amount;
    String why;
    if (editGizmo == 1) {
      int end = part == 10 ? 0 : part == 16 ? 1 : part == 20 ? 2 : part == 24 ? 3 : -1;
      if (part != 0 && end < 0) {
        toast(t(R.string.studio_e_move_only));
        return;
      }
      // the hand's or foot's IK keys apart from the turns of its bones
      int[] r = editRange(end >= 0 ? -10 - end : 0, f);
      if (part == 0) why = StudioBridge.editAdjust(clipEntry(), 0, true, d[0], d[1], d[2], r[0], r[1], r[2], r[3]);
      else why = StudioBridge.editReach(clipEntry(), end, d[0], d[1], d[2], r[0], r[1], r[2], r[3]);
    } else {
      int[] r = editRange(part, f);
      why = StudioBridge.editAdjust(clipEntry(), part, false, d[0], d[1], d[2], r[0], r[1], r[2], r[3]);
    }
    if (why.startsWith("!")) toast(why.substring(1));
    else if (!why.isEmpty()) { toast(why); return; }
    preview();
    frame = f;
  }

  // ---- the Combat tab (DevJunior, 01.12.2026: "this should be editable in the Studio app, and the cameras too, to see
  // how it looks, and saved"): a mod pack's melee/finish.dat played as the game plays its pairs (Leon and the Ganado
  // placed as the pack says), the spacing of each pair, its finisher camera (melee/fincam.dat) and the action shot of
  // kicks, the parry's answer and the knife escapes; saved to the pack's melee/combat.cfg, which the game reads (also
  // while it runs). The arithmetic is the game's own (whole/runtime/combat_cfg.h, through StudioBridge).
  private static final String[] SHOT_NAMES = {"kick", "parry", "escape"};
  private static final String[] SHOT_KEYS = {"start", "sweep", "far", "near", "low", "rise", "zoom", "punch", "shake",
      "shake_frames", "hit"};
  private static final String[] KIND_NAMES = {"standing", "kneeling", "face down", "face up", "stealth kill",
      "escape (front)", "escape (back)", "grab's hold"};
  private boolean combatOpen;
  private String combatPack = "";
  private String[] combatPairs = new String[0];  // "i\tname\tkind\tlast\tcamera"
  private int combatPair = -1;
  private int combatView = 0, combatShot = 0, combatSide = 1;
  private final Map<String, float[]> tunePairs = new LinkedHashMap<>();  // apart mm, side mm, turn degrees
  private final Map<String, float[]> tuneCams = new LinkedHashMap<>();   // distance %, height mm, side mm, fov degrees
  private final float[][] tuneShots = new float[3][];
  private boolean combatDirty;
  private Button combatSave;

  private static float[] shotDefaults(int shot) {
    return new float[] {106f, 34f, 2400f, 1750f, 480f, 180f, 86f, 78f, 45f, 5f, shot == 2 ? 25f : 42f};
  }

  private void showCombat() {
    LinearLayout modes = row();
    String[] modeNames = {"Finishers", "Ganados", "Fists", "Camera & movement"};
    for (int k = 0; k < 4; k++) {
      final int mk = k;
      Button b = pill(modeNames[k], combatMode == k);
      b.setOnClickListener(v -> {
        if (combatMode == mk) return;
        if (combatOpen) closeCombat();
        if (ganOpen) closeGanados();
        if (fistsOpen) closeFists();
        if (camOpen) closeCamera();
        combatMode = mk;
        showTab(4);
      });
      modes.addView(b, chip());
    }
    content.addView(wrap(modes));
    if (combatMode == 1) {
      showGanados();
      return;
    }
    if (combatMode == 2) {
      showFists();
      return;
    }
    if (combatMode == 3) {
      showCamera();
      return;
    }
    content.addView(note("Open a mod pack with finishers (melee/finish.dat): pick a move, see Leon and the Ganado as "
        + "the game places them, set how far apart they stand and how the camera frames it, then save. The game reads "
        + "the pack's melee/combat.cfg the next time a move starts (no restart)."));
    if (!modelLoaded || ganadoShown) {
      String leon = discFile("em/pl00.drs");
      Button load = card(t(R.string.studio_e_load), leon == null ? t(R.string.studio_e_load_first) : t(R.string.studio_e_load_detail));
      load.setEnabled(leon != null);
      load.setOnClickListener(v -> { ganadoShown = false; openArchive(leon, "pl00.drs"); if (modelLoaded) showTab(4); });
      content.addView(load, item());
      return;
    }
    content.addView(text("Mod pack", 14, TEXT, true));
    boolean any = false;
    for (StudioFiles.Item p : files.list("mods")) {
      if (!p.dir || files.size("mods/" + p.name + "/melee/finish.dat") < 0) continue;
      any = true;
      Button b = pill(p.name, combatOpen && p.name.equals(combatPack));
      b.setOnClickListener(v -> openCombat(p.name));
      content.addView(b, item());
    }
    if (!any) content.addView(note("No mod pack with melee/finish.dat (the RE9 finishers pack) in CubeEvil4 Mods."));
    if (!combatOpen) return;

    TextView moves = text("Move", 14, TEXT, true);
    moves.setPadding(0, dp(10), 0, dp(2));
    content.addView(moves);
    for (String line : combatPairs) {
      String[] f = line.split("\t");
      int i = Integer.parseInt(f[0]), kind = Integer.parseInt(f[2]);
      Button b = card(f[1], (kind >= 0 && kind < KIND_NAMES.length ? KIND_NAMES[kind] : "kind " + kind) + " · "
          + f[3] + " frames" + (f[4].equals("1") ? " · own camera" : ""));
      if (i == combatPair) b.setBackground(round(0xFF3A3220, ACCENT));
      b.setOnClickListener(v -> selectCombat(i));
      content.addView(b, item());
    }
    if (combatPair < 0) return;
    String[] cur = combatPairs[combatPair].split("\t");
    String name = cur[1];
    boolean hasCam = cur[4].equals("1");

    TextView viewHead = text("View", 14, TEXT, true);
    viewHead.setPadding(0, dp(10), 0, dp(2));
    content.addView(viewHead);
    LinearLayout views = row();
    String[] viewNames = {"Free", "Finisher camera", "Action shot"};
    for (int k = 0; k < 3; k++) {
      final int vk = k;
      Button b = pill(viewNames[k], combatView == k);
      b.setEnabled(k != 1 || hasCam);
      b.setOnClickListener(v -> { combatView = vk; pushCombatView(); showTab(4); });
      views.addView(b, chip());
    }
    content.addView(wrap(views));
    if (combatView == 0) {
      content.addView(note("Orange: the finisher camera's path, white where it stands now. Blue: the action shot."));
    }

    content.addView(section("Spacing · " + name));
    float[] pr0 = tunePairs.get(name);
    if (pr0 == null) tunePairs.put(name, pr0 = new float[3]);
    final float[] pr = pr0;
    content.addView(slider("Apart", "mm", -600, 600, 5, pr[0], x -> { pr[0] = x; combatChanged(); }));
    content.addView(slider("Sideways (+ Leon's left)", "mm", -600, 600, 5, pr[1], x -> { pr[1] = x; combatChanged(); }));
    content.addView(slider("Ganado turned", "°", -180, 180, 1, pr[2], x -> { pr[2] = x; combatChanged(); }));

    if (hasCam) {
      content.addView(section("Finisher camera · " + name));
      float[] cr0 = tuneCams.get(name);
      if (cr0 == null) tuneCams.put(name, cr0 = new float[] {100f, 0, 0, 0});
      final float[] cr = cr0;
      content.addView(slider("Distance", "%", 40, 220, 1, cr[0], x -> { cr[0] = x; combatChanged(); }));
      content.addView(slider("Height", "mm", -900, 900, 10, cr[1], x -> { cr[1] = x; combatChanged(); }));
      content.addView(slider("Sideways (+ Leon's left)", "mm", -900, 900, 10, cr[2], x -> { cr[2] = x; combatChanged(); }));
      content.addView(slider("Field of view", "°", -30, 30, 1, cr[3], x -> { cr[3] = x; combatChanged(); }));
    }

    content.addView(section("Action shot"));
    LinearLayout shots = row();
    String[] shotLabels = {"Kicks", "Parry", "Escapes"};
    for (int k = 0; k < 3; k++) {
      final int sk = k;
      Button b = pill(shotLabels[k], combatShot == k);
      b.setOnClickListener(v -> { combatShot = sk; pushCombatView(); showTab(4); });
      shots.addView(b, chip());
    }
    Button side = pill(combatSide > 0 ? "From his left" : "From his right", false);
    side.setOnClickListener(v -> { combatSide = -combatSide; pushCombatView(); showTab(4); });
    shots.addView(side, chip());
    content.addView(wrap(shots));
    content.addView(note("The game picks the side its camera already is on; the preview shows the move above "
        + "with the shot's settings."));
    float[] sh = tuneShots[combatShot];
    String[] labels = {"Starts at (from his front)", "Goes round", "Far", "Near", "Below the middle", "Rises by", "Zoom",
        "Zoom on the blow", "Shake", "Shake frames", "Blow at"};
    String[] units = {"°", "°", "mm", "mm", "mm", "mm", "%", "%", "mm", "", "%"};
    float[][] range = {{0, 180, 1}, {-120, 120, 1}, {800, 5000, 50}, {500, 4000, 50}, {-600, 1500, 10},
        {-600, 900, 10}, {40, 130, 1}, {40, 130, 1}, {0, 150, 1}, {0, 15, 1}, {0, 100, 1}};
    for (int k = 0; k < labels.length; k++) {
      final int key = k;
      content.addView(slider(labels[k], units[k], range[k][0], range[k][1], range[k][2], sh[k],
          x -> { sh[key] = x; combatChanged(); }));
    }

    LinearLayout actions = row();
    Button save = pill(combatDirty ? "Save to pack ●" : "Save to pack", combatDirty);
    save.setOnClickListener(v -> saveCombat());
    combatSave = save;
    actions.addView(save, chip());
    Button reset = pill("Reset this move", false);
    reset.setOnClickListener(v -> {
      tunePairs.remove(name);
      tuneCams.remove(name);
      tuneShots[combatShot] = shotDefaults(combatShot);
      combatChanged();
      showTab(4);
    });
    actions.addView(reset, chip());
    content.addView(wrap(actions));
  }

  private HorizontalScrollView wrap(LinearLayout row) {
    HorizontalScrollView h = new HorizontalScrollView(this);
    h.addView(row);
    return h;
  }

  private TextView section(String s) {
    TextView t = text(s, 14, ACCENT, true);
    t.setPadding(0, dp(12), 0, dp(2));
    return t;
  }

  private interface FloatSink { void set(float v); }

  // a slider from `min` to `max` in steps of `step` (the value shown as it moves; `sink` takes each one)
  private View slider(String label, String unit, float min, float max, float step, float value, FloatSink sink) {
    LinearLayout box = new LinearLayout(this);
    box.setOrientation(LinearLayout.VERTICAL);
    box.setPadding(0, dp(2), 0, dp(2));
    TextView head = text("", 12, TEXT, false);
    final int steps = Math.max(1, Math.round((max - min) / step));
    SeekBar bar = new SeekBar(this);
    bar.setMax(steps);
    Runnable show = () -> {
      float v = min + bar.getProgress() * step;
      head.setText(String.format(Locale.ROOT, "%s   %s%s", label,
          step >= 1 ? String.valueOf(Math.round(v)) : String.format(Locale.ROOT, "%.1f", v), unit));
    };
    bar.setProgress(Math.max(0, Math.min(steps, Math.round((value - min) / step))));
    show.run();
    bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
      @Override public void onProgressChanged(SeekBar s, int p, boolean user) {
        show.run();
        if (user) sink.set(min + p * step);
      }
      @Override public void onStartTrackingTouch(SeekBar s) {}
      @Override public void onStopTrackingTouch(SeekBar s) {}
    });
    box.addView(head);
    box.addView(bar, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(32)));
    return box;
  }

  private void openCombat(String pack) {
    autosaveNow();
    String dir = "mods/" + pack + "/melee/";
    String ganado = discFile("em/em10.drs");
    if (ganado == null) {
      toast("em/em10.drs (the Ganado) is not on your discs");
      return;
    }
    boolean cams = files.size(dir + "fincam.dat") >= 0;
    // the pack's two files copied into the cache (device report 03.12.2026: "no finishers' archive": a file kept open
    // since another tab, read through its number, can be another file by now); the Ganado's archive opened afresh
    java.io.File finishCopy = new java.io.File(getCacheDir(), "combat_finish.dat");
    java.io.File camCopy = new java.io.File(getCacheDir(), "combat_fincam.dat");
    String why = files.copy(dir + "finish.dat", finishCopy);
    if (!why.isEmpty()) {
      toast("finish.dat cannot be read: " + why);
      return;
    }
    String fincam = "";
    if (cams && files.copy(dir + "fincam.dat", camCopy).isEmpty()) fincam = camCopy.getPath();
    files.closeFiles();
    String g = files.path(ganado);
    String finish = finishCopy.getPath();
    if (g == null) {
      toast("em10.drs cannot be read");
      return;
    }
    String[] out = StudioBridge.combatOpen(finish, fincam == null ? "" : fincam, g, 440, 441, 442);
    if (out.length == 1 && out[0].startsWith("!")) {
      toast(out[0].substring(1));
      return;
    }
    combatOpen = true;
    combatPack = pack;
    combatPairs = out;
    combatPair = -1;
    combatDirty = false;
    readTuning(files.readText(dir + "combat.cfg"));
    StudioBridge.combatTune(tuningText());
    pushCombatView();
    title.setText(pack + " · combat");
    if (out.length > 0) selectCombat(0);
    else showTab(4);
  }

  private void selectCombat(int i) {
    String why = StudioBridge.combatSelect(i);
    if (!why.isEmpty()) {
      toast(why);
      return;
    }
    combatPair = i;
    String[] f = combatPairs[i].split("\t");
    if (combatView == 1 && !f[4].equals("1")) combatView = 0;
    if (f[1].startsWith("escape")) combatShot = 2;
    pushCombatView();
    frame = 0;
    length = StudioBridge.motionLength();
    playing = true;
    play.setText(t(R.string.studio_v_pause));
    tx = 0;
    ty = 900;
    tz = 500;
    distance = 4200;
    yaw = 0.9f;
    pitch = 0.25f;
    info.setText(f[1] + " · " + viewInfo());
    showTab(4);
  }

  private void pushCombatView() { StudioBridge.combatView(combatView, combatShot, combatSide); }

  private void combatChanged() {
    combatDirty = true;
    StudioBridge.combatTune(tuningText());
    if (combatSave != null) {  // not the whole tab again: the slider under the finger keeps going
      combatSave.setText("Save to pack ●");
      style(combatSave, true);
    }
    autosaveSoon();
  }

  private void closeCombat() {
    autosaveNow();  // a change still waiting is the pack open now
    StudioBridge.combatClose();
    combatOpen = false;
    combatPair = -1;
    length = 0;
    frame = 0;
  }

  private void saveCombat() {
    String why = files.writeText("mods/" + combatPack + "/melee/combat.cfg", tuningText());
    if (!why.isEmpty()) {
      toast("Not saved: " + why);
      return;
    }
    combatDirty = false;
    toast("Saved to " + combatPack + "/melee/combat.cfg");
    showTab(4);
  }

  // melee/combat.cfg (whole/runtime/combat_cfg.h): what differs from the game's defaults
  private String tuningText() {
    StringBuilder b = new StringBuilder("# CubeEvil4 combat tuning, written by CubeEvil4 Studio (its Combat tab).\n"
        + "# The game reads it next to finish.dat; units: mm, degrees, %.\n");
    for (Map.Entry<String, float[]> e : tunePairs.entrySet()) {
      float[] v = e.getValue();
      if (v[0] == 0 && v[1] == 0 && v[2] == 0) continue;
      b.append("\n[pair ").append(e.getKey()).append("]\n");
      b.append("apart = ").append(num(v[0])).append("\nside = ").append(num(v[1])).append("\nturn = ")
          .append(num(v[2])).append('\n');
    }
    for (Map.Entry<String, float[]> e : tuneCams.entrySet()) {
      float[] v = e.getValue();
      if (v[0] == 100 && v[1] == 0 && v[2] == 0 && v[3] == 0) continue;
      b.append("\n[camera ").append(e.getKey()).append("]\n");
      b.append("distance = ").append(num(v[0])).append("\nheight = ").append(num(v[1])).append("\nside = ")
          .append(num(v[2])).append("\nfov = ").append(num(v[3])).append('\n');
    }
    for (int k = 0; k < 3; k++) {
      float[] v = tuneShots[k], d = shotDefaults(k);
      if (java.util.Arrays.equals(v, d)) continue;
      b.append("\n[shot ").append(SHOT_NAMES[k]).append("]\n");
      for (int q = 0; q < SHOT_KEYS.length; q++) b.append(SHOT_KEYS[q]).append(" = ").append(num(v[q])).append('\n');
    }
    return b.toString();
  }

  private static String num(float v) {
    return v == Math.round(v) ? String.valueOf(Math.round(v)) : String.format(Locale.ROOT, "%.1f", v);
  }

  private void readTuning(String text) {
    tunePairs.clear();
    tuneCams.clear();
    for (int k = 0; k < 3; k++) tuneShots[k] = shotDefaults(k);
    if (text == null) return;
    float[] cur = null;
    int kind = 0;
    for (String raw : text.split("\n")) {
      String line = raw.contains("#") ? raw.substring(0, raw.indexOf('#')) : raw;
      line = line.trim();
      if (line.isEmpty()) continue;
      if (line.startsWith("[") && line.endsWith("]")) {
        String[] w = line.substring(1, line.length() - 1).trim().split("\\s+", 2);
        cur = null;
        kind = 0;
        if (w.length < 2) continue;
        if (w[0].equals("pair")) { cur = new float[3]; tunePairs.put(w[1], cur); kind = 1; }
        else if (w[0].equals("camera")) { cur = new float[] {100f, 0, 0, 0}; tuneCams.put(w[1], cur); kind = 2; }
        else if (w[0].equals("shot")) {
          for (int k = 0; k < 3; k++) if (SHOT_NAMES[k].equals(w[1])) { cur = tuneShots[k]; kind = 3; }
        }
        continue;
      }
      int eq = line.indexOf('=');
      if (eq < 0 || cur == null) continue;
      String key = line.substring(0, eq).trim();
      float v;
      try { v = Float.parseFloat(line.substring(eq + 1).trim()); } catch (NumberFormatException e) { continue; }
      String[] keys = kind == 1 ? new String[] {"apart", "side", "turn"}
          : kind == 2 ? new String[] {"distance", "height", "side", "fov"} : SHOT_KEYS;
      for (int q = 0; q < keys.length; q++) if (keys[q].equals(key)) cur[q] = v;
    }
  }

  // ---- the Combat tab's "Ganados" (DevJunior, 02.12.2026: "continúa con lo de los ganados pero que todo se pueda
  // arreglar y hacer desde la herramienta que tenemos del studio"): a mod pack's melee/react.dat, a library of the
  // 2023 game's flinches fitted to the Ganado, played on the Ganado (em10.drs) at the pace set; per hit zone which
  // clips play, how often (the rest the game's own), at what pace, mirrored or not; saved to the pack's
  // melee/ganado.cfg, which the game reads (also while it runs; whole/runtime/ganado_cfg.h has its form).
  private static final String[] ZONES = {"body_front", "arm_right", "arm_left", "arm_right_hard", "arm_left_hard",
      "leg_right", "leg_right_hard", "leg_left", "leg_left_hard", "body_back", "arm_right_back", "arm_left_back",
      "head_front", "head_back", "attack_swing", "attack_chainsaw"};
  // (DevJunior, 03.12.2026: "dale con los ganados por favor con su respectiva sección en la app studio") the zones from
  // here on are the Ganados' own attacks (whole/runtime/ganado_cfg.h kFirstAttack, patch 0969)
  private static final int FIRST_ATTACK = 14;
  private static final String[] ZONE_LABELS = {"Body (front)", "Right arm", "Left arm", "Right arm (hard)",
      "Left arm (hard)", "Right leg", "Right leg (hard)", "Left leg", "Left leg (hard)", "Body (back)",
      "Right arm (back)", "Left arm (back)", "Head stagger (front)", "Head stagger (back)", "Weapon swing",
      "Chainsaw swing"};

  private static final class GanClip {
    int zone, entry, last, hit, motion = -1;  // hit: an attack's blow (its frame)
    boolean extra;
    String name;
  }

  private static final class GanZone {
    boolean on = true, mirror = true;
    float chance = 100f, speed = 100f;
    List<String> clips;  // null: the library's defaults for the zone

    boolean plain() { return on && mirror && chance == 100f && speed == 100f && clips == null; }
  }

  private int combatMode;          // 0 the finishers, 1 the Ganados
  private boolean ganOpen, ganadoShown, ganDirty;
  private String ganPack = "";
  private final List<GanClip> ganClips = new ArrayList<>();
  private final GanZone[] ganTune = new GanZone[ZONES.length];
  private int ganZone, ganPreview = -1;
  private Button ganSave;

  private void showGanados() {
    content.addView(note("Open a mod pack with the Ganados' reactions (melee/react.dat): pick where a bullet hits, or "
        + "one of his attacks, play the remake's clips on the Ganado, choose which ones he uses there, how often and how "
        + "fast, then save. The game reads the pack's melee/ganado.cfg while it runs (no restart)."));
    content.addView(text("Mod pack", 14, TEXT, true));
    boolean any = false;
    for (StudioFiles.Item p : files.list("mods")) {
      if (!p.dir || files.size("mods/" + p.name + "/melee/react.dat") < 0) continue;
      any = true;
      Button b = pill(p.name, ganOpen && p.name.equals(ganPack));
      b.setOnClickListener(v -> openGanados(p.name));
      content.addView(b, item());
    }
    if (!any) content.addView(note("No mod pack with melee/react.dat (the RE9 finishers pack) in CubeEvil4 Mods."));
    if (!ganOpen) return;

    content.addView(section("Where the hit lands"));
    LinearLayout zones = null;
    for (int z = 0; z < ZONES.length; z++) {
      if (z == FIRST_ATTACK) {
        content.addView(section("His attacks"));
        content.addView(note("The remake's strikes in place of the game's swing: the game's blow (where it checks the "
            + "hit) starts on the clip's hit frame, the sounds and the turn stay the game's. The shield carriers' and the "
            + "bosses' swings stay the game's."));
      }
      if (z % 2 == 0) {
        zones = row();
        content.addView(wrap(zones));
      }
      final int zk = z;
      GanZone t = ganTune[z];
      int n = zoneClips(z).size();
      String state = !t.on ? "game's" : n == 0 ? "game's (none)" : n + (t.chance < 100f ? " · " + Math.round(t.chance)
          + " %" : "");
      Button b = pill(ZONE_LABELS[z] + " · " + state, ganZone == z);
      b.setOnClickListener(v -> { ganZone = zk; ganPreview = -1; showTab(4); });
      zones.addView(b, chip());
    }

    final GanZone t = ganTune[ganZone];
    final int zone = ganZone;
    content.addView(section(ZONE_LABELS[zone]));
    LinearLayout toggles = row();
    final boolean attack = zone >= FIRST_ATTACK;
    Button on = pill(t.on ? (attack ? "Remake's strikes: on" : "Remake's reactions: on")
        : (attack ? "Remake's strikes: off (the game's)" : "Remake's reactions: off (the game's)"), t.on);
    on.setOnClickListener(v -> { t.on = !t.on; ganChanged(); showTab(4); });
    toggles.addView(on, chip());
    if (zone == 0 || zone == 9 || zone >= 12) {  // the body, the head and the attacks: mirrored at times
      Button mirror = pill(t.mirror ? "Mirrored at times: yes" : "Mirrored at times: no", t.mirror);
      mirror.setOnClickListener(v -> { t.mirror = !t.mirror; ganChanged(); showTab(4); });
      toggles.addView(mirror, chip());
    }
    content.addView(wrap(toggles));
    content.addView(slider(attack ? "Chance (the rest: the game's own swing)" : "Chance (the rest: the game's own)", "%", 0,
        100, 5, t.chance, x -> { t.chance = x; ganChanged(); }));
    if (attack) {
      LinearLayout hits = row();
      Button atHit = pill("Go to the hit", false);
      atHit.setOnClickListener(v -> {
        for (GanClip c : ganClips) {
          if (c.entry == ganPreview) {
            frame = c.hit;
            playing = false;
            play.setText(t(R.string.studio_v_play));
            info.setText(c.name + " · the blow on frame " + c.hit);
          }
        }
      });
      hits.addView(atHit, chip());
      content.addView(wrap(hits));
    }
    content.addView(slider("Pace", "%", 50, 200, 5, t.speed, x -> {
      t.speed = x;
      if (ganPreview >= 0) speed = x / 100f;
      ganChanged();
    }));
    // (DevJunior, 04.12.2026: "una opción para acelerar todas las animaciones de un grupo para que así sea uniforme")
    LinearLayout ganAll = row();
    Button ganSame = pill("This pace for every reaction and attack", false);
    ganSame.setOnClickListener(v -> {
      for (GanZone g : ganTune) if (g != null) g.speed = t.speed;
      ganChanged();
      toast("Every reaction and attack at " + Math.round(t.speed) + " %");
      showTab(4);
    });
    ganAll.addView(ganSame, chip());
    content.addView(wrap(ganAll));

    List<String> use = zoneClips(zone);
    content.addView(section("Clips here (" + use.size() + " of 8 at most)"));
    content.addView(note("Tap a clip to play it on the Ganado at this pace; ✓ marks the ones the game draws among for "
        + "this zone. Clips of other zones can be used here too."));
    List<GanClip> order = new ArrayList<>();
    for (GanClip c : ganClips) if (c.zone == zone) order.add(c);
    // the other zones' clips of the same kind (reactions for a hit, strikes for an attack)
    for (GanClip c : ganClips) if (c.zone != zone && (c.zone >= FIRST_ATTACK) == attack) order.add(c);
    boolean others = false;
    for (GanClip c : order) {
      if (c.zone != zone && !others) {
        others = true;
        TextView h = text("From other zones", 13, DIM, true);
        h.setPadding(0, dp(8), 0, dp(2));
        content.addView(h);
      }
      final GanClip clip = c;
      LinearLayout line = row();
      String detail = (c.zone >= 0 && c.zone < ZONE_LABELS.length ? ZONE_LABELS[c.zone] : "zone " + c.zone)
          + (c.extra ? " · library" : " · default") + (c.zone >= FIRST_ATTACK ? " · hit on " + c.hit : "") + " · "
          + c.last + " frames ("
          + String.format(Locale.ROOT, "%.1f s", c.last / 30f / (t.speed / 100f)) + ")";
      Button b = card(c.name, detail);
      if (ganPreview == c.entry) b.setBackground(round(0xFF3A3220, ACCENT));
      b.setOnClickListener(v -> previewGanado(clip, t));
      line.addView(b, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
      boolean used = use.contains(c.name);
      Button pick = pill(used ? "✓" : "Use", used);
      pick.setOnClickListener(v -> {
        List<String> now = new ArrayList<>(zoneClips(zone));
        if (now.contains(clip.name)) now.remove(clip.name);
        else if (now.size() >= 8) { toast("8 clips at most in a zone"); return; }
        else now.add(clip.name);
        t.clips = now.equals(defaultClips(zone)) ? null : now;
        ganChanged();
        showTab(4);
      });
      LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(dp(64), dp(48));
      lp.setMargins(dp(6), 0, 0, 0);
      line.addView(pick, lp);
      content.addView(line, item());
    }

    LinearLayout actions = row();
    Button save = pill(ganDirty ? "Save to pack ●" : "Save to pack", ganDirty);
    save.setOnClickListener(v -> saveGanados());
    ganSave = save;
    actions.addView(save, chip());
    Button reset = pill("Reset this zone", false);
    reset.setOnClickListener(v -> { ganTune[zone] = new GanZone(); ganChanged(); showTab(4); });
    actions.addView(reset, chip());
    content.addView(wrap(actions));
  }

  // the clips the game draws among for zone `z` now (names)
  private List<String> zoneClips(int z) {
    GanZone t = ganTune[z];
    return t.clips != null ? t.clips : defaultClips(z);
  }

  private List<String> defaultClips(int z) {
    List<String> out = new ArrayList<>();
    for (GanClip c : ganClips) if (c.zone == z && !c.extra && out.size() < 8) out.add(c.name);
    return out;
  }

  private void openGanados(String pack) {
    autosaveNow();
    String dir = "mods/" + pack + "/melee/";
    String ganado = discFile("em/em10.drs");
    if (ganado == null) {
      toast("em/em10.drs (the Ganado) is not on your discs");
      return;
    }
    String react = files.path(dir + "react.dat");
    // the table read through the game app (a FileInputStream of the kept /proc/self/fd path is refused)
    byte[] reactBytes = react == null ? null : files.readBytes(dir + "react.dat");
    List<GanClip> clips = reactBytes == null ? null : readLibrary(reactBytes);
    if (clips == null || clips.isEmpty()) {
      toast(react == null ? "react.dat cannot be read" : "react.dat holds no reactions");
      return;
    }
    // the Ganado on the viewer (the model, its palette and head as the Combat tab's partner), the library's clips on him
    openArchive(ganado, "em10.drs");
    if (!modelLoaded) return;
    String why = StudioBridge.loadModel(440, 441);
    if (!why.isEmpty()) {
      toast("The Ganado: " + why);
      return;
    }
    StudioBridge.togglePiece(442);
    ganadoShown = true;
    react = files.path(dir + "react.dat");  // StudioFiles may have closed it for the archive
    int n = react == null ? -1 : StudioBridge.useMotions(react, "react.dat");
    if (n <= 0) {
      toast("react.dat: " + StudioBridge.lastError());
      return;
    }
    String[] names = StudioBridge.motionNames();
    for (GanClip c : clips) {
      String tail = " #" + c.entry;
      for (int k = 0; k < names.length; k++) if (names[k].endsWith(tail)) c.motion = k;
    }
    StudioBridge.setInPlace(false);
    ganClips.clear();
    ganClips.addAll(clips);
    ganOpen = true;
    ganPack = pack;
    ganDirty = false;
    ganPreview = -1;
    readGanTuning(files.readText(dir + "ganado.cfg"));
    title.setText(pack + " · Ganados");
    frameModel();
    showTab(4);
  }

  // react.dat's table (whole/runtime/react.cpp): per clip its zone, flags, entry, last frame; the names after it
  private static List<GanClip> readLibrary(byte[] b) {
    java.nio.ByteBuffer bb = java.nio.ByteBuffer.wrap(b).order(java.nio.ByteOrder.BIG_ENDIAN);
    if (b.length < 0x40) return null;
    int count = bb.getInt(0);
    if (count < 2 || count > 128 || 0x10 + count * 8 > b.length) return null;
    int at0 = bb.getInt(0x10), at1 = bb.getInt(0x14);
    if (at0 < 0 || at1 <= at0 || at1 > b.length || at0 + 8 > b.length) return null;
    if (b[at0] != 'R' || b[at0 + 1] != 'C' || b[at0 + 2] != 'T' || b[at0 + 3] != '1') return null;
    int n = bb.getInt(at0 + 4);
    if (n < 1 || n > 96 || 8 + n * 8 > at1 - at0) return null;  // whole/runtime/react.cpp kRows
    int names = at0 + 8 + n * 8;
    boolean named = names + 4 + n * 32 <= at1 && b[names] == 'R' && b[names + 1] == 'C' && b[names + 2] == 'N'
        && b[names + 3] == '1';
    List<GanClip> out = new ArrayList<>();
    for (int i = 0; i < n; i++) {
      int r = at0 + 8 + i * 8;
      GanClip c = new GanClip();
      c.zone = b[r] & 0xFF;
      c.extra = (b[r + 1] & 1) != 0;
      c.entry = bb.getShort(r + 2) & 0xFFFF;
      c.last = bb.getShort(r + 4) & 0xFFFF;
      c.hit = bb.getShort(r + 6) & 0xFFFF;
      if (named) {
        int o = names + 4 + i * 32, e = o;
        while (e < o + 31 && b[e] != 0) e++;
        c.name = new String(b, o, e - o, java.nio.charset.StandardCharsets.US_ASCII);
      } else {
        c.name = "clip" + i;
      }
      out.add(c);
    }
    return out;
  }

  private void previewGanado(GanClip c, GanZone t) {
    if (c.motion < 0) {
      toast(c.name + ": not among the archive's animations");
      return;
    }
    String why = StudioBridge.setMotion(c.motion);
    if (!why.isEmpty()) {
      toast(c.name + ": " + why);
      return;
    }
    ganPreview = c.entry;
    speed = t.speed / 100f;
    frame = 0;
    length = StudioBridge.motionLength();
    playing = true;
    play.setText(t(R.string.studio_v_pause));
    info.setText(c.name + " · " + viewInfo());
    showTab(4);
  }

  private void ganChanged() {
    ganDirty = true;
    if (ganSave != null) {  // not the whole tab again: the slider under the finger keeps going
      ganSave.setText("Save to pack ●");
      style(ganSave, true);
    }
    autosaveSoon();
  }

  private void closeGanados() {
    autosaveNow();  // a change still waiting is the pack open now
    ganOpen = false;
    ganPreview = -1;
    speed = 1f;
    StudioBridge.setInPlace(true);
    length = 0;
    frame = 0;
  }

  private void saveGanados() {
    String why = files.writeText("mods/" + ganPack + "/melee/ganado.cfg", ganTuningText());
    if (!why.isEmpty()) {
      toast("Not saved: " + why);
      return;
    }
    ganDirty = false;
    toast("Saved to " + ganPack + "/melee/ganado.cfg");
    showTab(4);
  }

  // melee/ganado.cfg (whole/runtime/ganado_cfg.h): the zones that differ from the defaults
  private String ganTuningText() {
    StringBuilder b = new StringBuilder("# CubeEvil4 Ganados tuning, written by CubeEvil4 Studio (Combat tab, Ganados).\n"
        + "# The game reads it next to react.dat; chance and speed in %, clips by their names in react.dat.\n");
    for (int z = 0; z < ZONES.length; z++) {
      GanZone t = ganTune[z];
      if (t.plain()) continue;
      b.append("\n[react ").append(ZONES[z]).append("]\n");
      b.append("on = ").append(t.on ? 1 : 0).append('\n');
      b.append("chance = ").append(num(t.chance)).append('\n');
      b.append("speed = ").append(num(t.speed)).append('\n');
      b.append("mirror = ").append(t.mirror ? 1 : 0).append('\n');
      if (t.clips != null) b.append("clips = ").append(String.join(", ", t.clips)).append('\n');
    }
    return b.toString();
  }

  private void readGanTuning(String text) {
    for (int z = 0; z < ZONES.length; z++) ganTune[z] = new GanZone();
    if (text == null) return;
    GanZone cur = null;
    for (String raw : text.split("\n")) {
      String line = raw.contains("#") ? raw.substring(0, raw.indexOf('#')) : raw;
      line = line.trim();
      if (line.isEmpty()) continue;
      if (line.startsWith("[") && line.endsWith("]")) {
        String[] w = line.substring(1, line.length() - 1).trim().split("\\s+", 2);
        cur = null;
        if (w.length == 2 && w[0].equals("react")) {
          for (int z = 0; z < ZONES.length; z++) if (ZONES[z].equals(w[1])) cur = ganTune[z];
        }
        continue;
      }
      int eq = line.indexOf('=');
      if (eq < 0 || cur == null) continue;
      String key = line.substring(0, eq).trim(), val = line.substring(eq + 1).trim();
      if (key.equals("clips")) {
        List<String> list = new ArrayList<>();
        for (String c : val.split("[,\\s]+")) if (!c.isEmpty() && list.size() < 8) list.add(c);
        cur.clips = list;
        continue;
      }
      float v;
      try { v = Float.parseFloat(val); } catch (NumberFormatException e) { continue; }
      if (key.equals("on")) cur.on = v != 0;
      else if (key.equals("chance")) cur.chance = Math.max(0, Math.min(100, v));
      else if (key.equals("speed")) cur.speed = Math.max(50, Math.min(200, v));
      else if (key.equals("mirror")) cur.mirror = v != 0;
    }
  }

  // ---- the Combat tab's "Fists" (DevJunior, 02.12.2026: "mejorar el sistema melee para ya no usar el
  // cuchillo/hacha, diría que podemos hacerlo una opción, aparte recuerda que todo debe de ser posible en el estudio y
  // asegurar 99% de que sea similar en el juego"): a mod pack's melee/fists.dat (port/tools/fists_pack.py, Leon's
  // Resident Evil 6 animations fitted to Leon) played on Leon; the combo's four places, each blow's clip,
  // hit and cancel frames, kind, reach, step and pace; saved to melee/fists.cfg, which the game reads (also while it
  // runs). The hit's mark comes from whole/runtime/fists_cfg.h, as the game's strike; the step shows the share of the
  // clip's travel the game moves Leon by; the combo goes on at each blow's cancel frame, from where the last one left
  // him, as a tap in time does in the game.
  private static final String[] FIST_KINDS = {"Auto", "Punch", "Kick"};
  private static final int FIST_SLOTS = 4;
  // the counter kick after a perfect dodge while aiming (fists.cfg [counter], whole/runtime/fists_cfg.h kCounter): its
  // place after the combo's
  private static final int FIST_COUNTER = FIST_SLOTS;
  private static final String FIST_COUNTER_CLIP = "re6_AcA_005";

  private static final class FistClip {
    int slot, part, entry, last, hit, cancel, travel, hands, motion = -1;
    String name;
  }

  private static final class FistStrike {
    String clip = "";  // "" the library's default for the place, "none" no blow
    int hit = -1, cancel = -1, start = -1, kind;
    // the game's default pace (fists_cfg.h; 150 on 03.12.2026 evening: "los golpes son demasiado lentos", 120 since)
    float reach = -1f, step = 60f, speed = 120f;

    boolean plain() {
      return clip.isEmpty() && hit < 0 && cancel < 0 && start < 0 && kind == 0 && reach < 0 && step == 60f
          && speed == 120f;
    }

    // fists_cfg.h defaults(): the counter kick a kick, 900 mm round the foot, 80 % of its step
    static FistStrike counter() {
      FistStrike t = new FistStrike();
      t.kind = 2;
      t.reach = 900f;
      t.step = 80f;
      return t;
    }

    boolean plainCounter() {
      return clip.isEmpty() && hit < 0 && cancel < 0 && start < 0 && kind == 2 && reach == 900f && step == 80f
          && speed == 120f;
    }
  }

  // a combo being played (the GL thread reads it)
  private static final class FistCombo {
    final List<FistClip> clips = new ArrayList<>();
    final List<FistStrike> strikes = new ArrayList<>();
    int at;
  }

  private boolean fistsOpen;
  private boolean fistsAllHands;  // the library with the blows that hold RE6's gun too
  private String fistsPack = "";
  private final List<FistClip> fistClips = new ArrayList<>();
  private final FistStrike[] fistTune = new FistStrike[FIST_SLOTS + 1];
  private float fistMagnet = 1800f;
  // the blows' RE6 cameras (fists.cfg [fists] cameras; off by default since 03.12.2026: "te deja muy vendido")
  private boolean fistCameras;
  private int fistSlot;
  private boolean fistsDirty;
  private Button fistSave;
  private volatile FistCombo fistsCombo;

  private void showFists() {
    content.addView(note("Open a mod pack with Leon's fists (melee/fists.dat): put up to four blows in the combo, play "
        + "them on Leon with the hit marked where the game lands it (red: a punch's line, a kick's ball), set each "
        + "blow's frames, reach, step and pace, then save. In the game a quick tap of the knife button throws the next "
        + "blow (the menu's \"Fists and kicks\"); the game reads the pack's melee/fists.cfg while it runs."));
    if (!modelLoaded || ganadoShown) {
      String leon = discFile("em/pl00.drs");
      Button load = card(t(R.string.studio_e_load), leon == null ? t(R.string.studio_e_load_first) : t(R.string.studio_e_load_detail));
      load.setEnabled(leon != null);
      load.setOnClickListener(v -> { ganadoShown = false; openArchive(leon, "pl00.drs"); if (modelLoaded) showTab(4); });
      content.addView(load, item());
      return;
    }
    content.addView(text("Mod pack", 14, TEXT, true));
    boolean any = false;
    for (StudioFiles.Item p : files.list("mods")) {
      if (!p.dir || files.size("mods/" + p.name + "/melee/fists.dat") < 0) continue;
      any = true;
      Button b = pill(p.name, fistsOpen && p.name.equals(fistsPack));
      b.setOnClickListener(v -> openFists(p.name));
      content.addView(b, item());
    }
    if (!any) content.addView(note("No mod pack with melee/fists.dat in CubeEvil4 Mods."));
    if (!fistsOpen) return;

    content.addView(section("The combo (a tap each)"));
    LinearLayout slots = row();
    for (int k = 0; k < FIST_SLOTS; k++) {
      final int sk = k;
      FistClip c = fistClipOf(k);
      Button b = pill((k + 1) + " · " + (c == null ? "—" : c.name + (fistGun(c) ? " ⚠" : "")), fistSlot == k);
      b.setOnClickListener(v -> { fistSlot = sk; fistsCombo = null; previewFist(sk); showTab(4); });
      slots.addView(b, chip());
    }
    {
      FistClip cc = fistClipOf(FIST_COUNTER);
      Button b = pill("Counter · " + (cc == null ? "—" : cc.name), fistSlot == FIST_COUNTER);
      b.setOnClickListener(v -> { fistSlot = FIST_COUNTER; fistsCombo = null; previewFist(FIST_COUNTER); showTab(4); });
      slots.addView(b, chip());
    }
    content.addView(wrap(slots));
    LinearLayout plays = row();
    Button combo = pill("Play the combo", false);
    combo.setOnClickListener(v -> playFistCombo());
    plays.addView(combo, chip());
    Button blow = pill("Play this blow", false);
    blow.setOnClickListener(v -> { fistsCombo = null; previewFist(fistSlot); });
    plays.addView(blow, chip());
    Button atHit = pill("Go to the hit", false);
    atHit.setOnClickListener(v -> goToFistHit());
    plays.addView(atHit, chip());
    content.addView(wrap(plays));

    final FistStrike t = fistTune[fistSlot];
    final FistClip c = fistClipOf(fistSlot);
    if (fistSlot == FIST_COUNTER) {
      content.addView(section("Counter kick" + (c == null ? ": none" : ": " + c.name)));
      content.addView(note("After a perfect dodge the game slows (bullet time, Camera & movement page) and the melee "
          + "prompt shows over that Ganado: the action button draws Leon to him for the game's melee; the knife button "
          + "throws this at the nearest foe, the gun kept in the hand."));
    } else {
      content.addView(section("Blow " + (fistSlot + 1) + (c == null ? ": none (the combo ends before it)" : ": "
          + c.name)));
    }
    if (c != null && fistGun(c) && fistSlot != FIST_COUNTER) {
      content.addView(note("⚠ In Resident Evil 6 Leon throws this blow with his gun in the right hand: the arm keeps "
          + "the gun's pose" + (c.part == 10 ? " and it strikes with the gun" : "") + ". Pick one without a weapon "
          + "from the library below."));
    }
    LinearLayout which = row();
    FistClip def = fistDefault(fistSlot);
    Button useDef = pill("Default" + (def == null ? "" : " (" + def.name + ")"), t.clip.isEmpty());
    useDef.setOnClickListener(v -> { t.clip = ""; t.hit = t.cancel = t.start = -1; fistChanged(); previewFist(fistSlot); showTab(4); });
    which.addView(useDef, chip());
    Button none = pill("None", t.clip.equals("none"));
    none.setOnClickListener(v -> { t.clip = "none"; fistChanged(); StudioBridge.fistsMark(-1, 0, -1, 0); showTab(4); });
    which.addView(none, chip());
    content.addView(wrap(which));
    if (c != null) {
      LinearLayout kinds = row();
      for (int k = 0; k < 3; k++) {
        final int kk = k;
        Button b = pill(FIST_KINDS[k] + (k == 0 ? " (" + (fistKicks(t, c) ? "kick" : "punch") + ")" : ""), t.kind == k);
        b.setOnClickListener(v -> { t.kind = kk; fistChanged(); fistMark(); showTab(4); });
        kinds.addView(b, chip());
      }
      content.addView(wrap(kinds));
      content.addView(slider("Starts from frame (the wind-up left out)", "", 0, c.last, 1, fistStart(t, c), x -> {
        t.start = Math.round(x);
        fistChanged();
      }));
      content.addView(slider("Hit frame (" + partName(c.part) + ")", "", 0, c.last, 1, fistHit(t, c), x -> {
        t.hit = Math.round(x);
        if (t.cancel >= 0 && t.cancel < t.hit) t.cancel = t.hit;
        fistChanged();
        fistMark();
      }));
      content.addView(slider("Next blow from frame", "", 0, c.last, 1, fistCancel(t, c), x -> {
        t.cancel = Math.round(x);
        fistChanged();
      }));
      content.addView(slider(fistKicks(t, c) ? "Reach round the foot" : "Reach past the fist", "mm", 0, 1500, 25,
          fistReach(t, c), x -> { t.reach = x; fistChanged(); fistMark(); }));
      content.addView(slider("Step (share of the clip's " + Math.round(c.travel / 10f) / 100f + " m)", "%", 0, 150, 5,
          t.step, x -> { t.step = x; StudioBridge.setTravel(x / 100f); fistChanged(); }));
      content.addView(slider("Pace", "%", 50, 250, 5, t.speed, x -> {
        t.speed = x;
        if (fistsCombo == null) speed = x / 100f;
        fistChanged();
      }));
    }

    content.addView(section("Library (tap: this blow plays it)"));
    boolean known = false;
    for (FistClip clip : fistClips) known |= clip.hands != 0;
    if (known) {
      LinearLayout filter = row();
      Button bare = pill("Without a weapon", !fistsAllHands);
      bare.setOnClickListener(v -> { fistsAllHands = false; showTab(4); });
      filter.addView(bare, chip());
      Button all = pill("All (with the gun's ⚠)", fistsAllHands);
      all.setOnClickListener(v -> { fistsAllHands = true; showTab(4); });
      filter.addView(all, chip());
      content.addView(wrap(filter));
    } else {
      content.addView(note("This fists.dat is older: it does not say which blows hold RE6's gun. A pack made again with "
          + "fists_pack.py (v58 on) does."));
    }
    for (FistClip clip : fistClips) {
      final FistClip fc = clip;
      if (known && !fistsAllHands && fistGun(fc) && fc != c && fistSlot != FIST_COUNTER) continue;
      String detail = fistHands(fc) + partName(fc.part) + " · " + (fc.last + 1) + " frames · hit " + fc.hit + " · "
          + String.format(Locale.ROOT, "%.1f m", fc.travel / 1000f) + (fc.slot < FIST_SLOTS ? " · blow " + (fc.slot + 1)
          + " by default" : "");
      Button b = card(fc.name, detail);
      if (c == fc) b.setBackground(round(0xFF3A3220, ACCENT));
      b.setOnClickListener(v -> {
        t.clip = fc.name;
        t.hit = t.cancel = t.start = -1;
        fistChanged();
        previewFist(fistSlot);
        showTab(4);
      });
      content.addView(b, item());
    }

    content.addView(section("All blows"));
    // (DevJunior, 04.12.2026: "una opción para acelerar todas las animaciones de un grupo para que así sea uniforme")
    content.addView(slider("Pace of every blow and the counter", "%", 50, 250, 5, fistTune[fistSlot].speed, x -> {
      for (FistStrike f : fistTune) if (f != null) f.speed = x;
      if (fistsCombo == null) speed = x / 100f;
      fistChanged();
    }));
    content.addView(slider("Turn to the nearest foe within", "mm", 0, 5000, 100, fistMagnet, x -> {
      fistMagnet = x;
      fistChanged();
    }));
    LinearLayout camRow = row();
    Button cams = pill(fistCameras ? "RE6 cameras on the blows: on" : "RE6 cameras on the blows: off", fistCameras);
    cams.setOnClickListener(v -> { fistCameras = !fistCameras; fistChanged(); showTab(4); });
    camRow.addView(cams, chip());
    content.addView(wrap(camRow));
    LinearLayout actions = row();
    Button save = pill(fistsDirty ? "Save to pack ●" : "Save to pack", fistsDirty);
    save.setOnClickListener(v -> saveFists());
    fistSave = save;
    actions.addView(save, chip());
    Button reset = pill("Reset this blow", false);
    reset.setOnClickListener(v -> {
      fistTune[fistSlot] = fistSlot == FIST_COUNTER ? FistStrike.counter() : new FistStrike();
      fistChanged();
      previewFist(fistSlot);
      showTab(4);
    });
    actions.addView(reset, chip());
    content.addView(wrap(actions));
  }

  // fists_pack.py HANDS: bit 0 a right fist, bit 1 a left fist, bit 2 the gun in the right hand (RE6's)
  private static boolean fistGun(FistClip c) {
    return c != null && (c.hands & 4) != 0;
  }

  private static String fistHands(FistClip c) {
    if (c.hands == 0) return "";
    if (fistGun(c)) return "⚠ gun in the right hand" + (c.part == 10 ? " (strikes with it)" : "") + " · ";
    return ((c.hands & 2) != 0 ? "both fists" : "right fist") + " · ";
  }

  private static String partName(int part) {
    switch (part) {
      case 10: return "right hand";
      case 16: return "left hand";
      case 20: return "right foot";
      case 24: return "left foot";
      default: return "part " + part;
    }
  }

  // whole/runtime/fists_cfg.h's rules, as the game takes them
  private static boolean fistKicks(FistStrike t, FistClip c) {
    return t.kind == 2 || (t.kind == 0 && (c.part == 20 || c.part == 24));
  }

  private static float fistReach(FistStrike t, FistClip c) {
    return t.reach >= 0 ? t.reach : fistKicks(t, c) ? 700f : 450f;
  }

  private static int fistHit(FistStrike t, FistClip c) {
    int f = t.hit >= 0 ? t.hit : c.hit;
    return Math.max(0, Math.min(c.last, f));
  }

  // fists_cfg.h startFrame: the file's (never after the hit), else 14 frames before the hit (kLead)
  private static int fistStart(FistStrike t, FistClip c) {
    int h = fistHit(t, c);
    int f = t.start >= 0 ? t.start : h - 14;
    return Math.max(0, Math.min(h, f));
  }

  private static int fistCancel(FistStrike t, FistClip c) {
    int f = t.cancel >= 0 ? t.cancel : c.cancel;
    f = Math.max(f, fistHit(t, c));
    return Math.min(c.last, f);
  }

  private FistClip fistDefault(int slot) {
    FistClip out = null;
    if (slot == FIST_COUNTER) {
      // as the game's build(): FIST_COUNTER_CLIP, else the library's last kick
      for (FistClip c : fistClips) if (c.name.equals(FIST_COUNTER_CLIP)) out = c;
      if (out == null) for (FistClip c : fistClips) if (c.part == 20 || c.part == 24) out = c;
      return out;
    }
    for (FistClip c : fistClips) if (c.slot == slot) out = c;  // the last, as the game's build()
    return out;
  }

  // the clip blow `slot` plays (null none), as runtime/fists.cpp build()
  private FistClip fistClipOf(int slot) {
    FistStrike t = fistTune[slot];
    if (t.clip.isEmpty()) return fistDefault(slot);
    if (t.clip.equals("none")) return null;
    FistClip out = null;
    for (FistClip c : fistClips) if (c.name.equals(t.clip)) out = c;
    return out;
  }

  private void fistMark() {
    FistClip c = fistClipOf(fistSlot);
    FistStrike t = fistTune[fistSlot];
    if (c == null) StudioBridge.fistsMark(-1, 0, -1, 0);
    else StudioBridge.fistsMark(c.part, t.kind, t.reach, fistHit(t, c));
  }

  private void openFists(String pack) {
    autosaveNow();
    String dat = files.path("mods/" + pack + "/melee/fists.dat");
    // the table read through the game app (a FileInputStream of the kept /proc/self/fd path is refused: DevJunior's
    // report 03.12.2026, "fists.dat holds no strikes")
    byte[] datBytes = dat == null ? null : files.readBytes("mods/" + pack + "/melee/fists.dat");
    List<FistClip> clips = datBytes == null ? null : readFists(datBytes);
    if (clips == null || clips.isEmpty()) {
      toast(dat == null ? "fists.dat cannot be read" : "fists.dat holds no strikes");
      return;
    }
    dat = files.path("mods/" + pack + "/melee/fists.dat");
    int n = dat == null ? -1 : StudioBridge.useMotions(dat, "fists.dat");
    if (n <= 0) {
      toast("fists.dat: " + StudioBridge.lastError());
      return;
    }
    String[] names = StudioBridge.motionNames();
    for (FistClip c : clips) {
      String tail = " #" + c.entry;
      for (int k = 0; k < names.length; k++) if (names[k].endsWith(tail)) c.motion = k;
    }
    fistClips.clear();
    fistClips.addAll(clips);
    fistsOpen = true;
    fistsPack = pack;
    fistsDirty = false;
    fistSlot = 0;
    fistsCombo = null;
    readFistTuning(files.readText("mods/" + pack + "/melee/fists.cfg"));
    StudioBridge.setInPlace(false);
    title.setText(pack + " · Fists");
    frameModel();
    previewFist(0);
    showTab(4);
  }

  // fists.dat's table (whole/runtime/fists.cpp): 48 bytes a strike, its name at +16
  private static List<FistClip> readFists(byte[] b) {
    if (b.length < 0x40) return null;
    java.nio.ByteBuffer bb = java.nio.ByteBuffer.wrap(b).order(java.nio.ByteOrder.BIG_ENDIAN);
    int count = bb.getInt(0);
    if (count < 2 || count > 128 || 0x10 + count * 8 > b.length) return null;
    int at0 = bb.getInt(0x10), at1 = bb.getInt(0x14);
    if (at0 < 0 || at1 <= at0 || at1 > b.length || at0 + 8 > b.length) return null;
    if (b[at0] != 'F' || b[at0 + 1] != 'S' || b[at0 + 2] != 'T' || b[at0 + 3] != '1') return null;
    int n = bb.getInt(at0 + 4);
    if (n < 1 || n > 64 || 8 + n * 48 > at1 - at0) return null;
    List<FistClip> out = new ArrayList<>();
    for (int i = 0; i < n; i++) {
      int r = at0 + 8 + i * 48;
      FistClip c = new FistClip();
      c.slot = b[r] & 0xFF;
      c.part = b[r + 1] & 0xFF;
      c.entry = bb.getShort(r + 2) & 0xFFFF;
      c.last = bb.getShort(r + 4) & 0xFFFF;
      c.hit = bb.getShort(r + 6) & 0xFFFF;
      c.cancel = bb.getShort(r + 8) & 0xFFFF;
      c.travel = bb.getShort(r + 10);  // signed: a step back
      c.hands = b[r + 12] & 0xFF;  // fists_pack.py HANDS (0: an older fists.dat, not known)
      int e = r + 16;
      while (e < r + 47 && b[e] != 0) e++;
      c.name = new String(b, r + 16, e - r - 16, java.nio.charset.StandardCharsets.US_ASCII);
      out.add(c);
    }
    return out;
  }

  // blow `slot` on Leon from the start, with its step, pace and hit mark
  private void previewFist(int slot) {
    FistClip c = fistClipOf(slot);
    if (c == null || c.motion < 0) {
      StudioBridge.fistsMark(-1, 0, -1, 0);
      return;
    }
    FistStrike t = fistTune[slot];
    String why = StudioBridge.setMotion(c.motion);
    if (!why.isEmpty()) {
      toast(c.name + ": " + why);
      return;
    }
    StudioBridge.setTravel(t.step / 100f);
    StudioBridge.fistsMark(c.part, t.kind, t.reach, fistHit(t, c));
    speed = t.speed / 100f;
    frame = fistStart(t, c);
    length = StudioBridge.motionLength();
    playing = true;
    play.setText(t(R.string.studio_v_pause));
    info.setText((slot == FIST_COUNTER ? "Counter" : "Blow " + (slot + 1)) + " · " + c.name + " · hit on "
        + fistHit(t, c));
  }

  private void goToFistHit() {
    fistsCombo = null;
    FistClip c = fistClipOf(fistSlot);
    if (c == null) return;
    if (StudioBridge.motionLength() != c.last || length != c.last) previewFist(fistSlot);
    frame = fistHit(fistTune[fistSlot], c);
    playing = false;
    play.setText(t(R.string.studio_v_play));
  }

  private void playFistCombo() {
    FistCombo combo = new FistCombo();
    for (int k = 0; k < FIST_SLOTS; k++) {
      FistClip c = fistClipOf(k);
      if (c == null || c.motion < 0) continue;
      combo.clips.add(c);
      combo.strikes.add(fistTune[k]);
    }
    if (combo.clips.isEmpty()) {
      toast("The combo has no blows");
      return;
    }
    fistsCombo = null;
    FistClip c = combo.clips.get(0);
    FistStrike t = combo.strikes.get(0);
    String why = StudioBridge.setMotion(c.motion);
    if (!why.isEmpty()) {
      toast(c.name + ": " + why);
      return;
    }
    StudioBridge.setTravel(t.step / 100f);
    StudioBridge.fistsMark(c.part, t.kind, t.reach, fistHit(t, c));
    speed = t.speed / 100f;
    frame = fistStart(t, c);
    length = StudioBridge.motionLength();
    playing = true;
    play.setText(t(R.string.studio_v_pause));
    info.setText("The combo: " + combo.clips.size() + " blows");
    fistsCombo = combo;
  }

  // the GL thread, after the clock: at a blow's cancel frame the next one from where he stands (a tap in time); the
  // last one plays to its end
  private void fistsTick() {
    FistCombo combo = fistsCombo;
    if (combo == null) return;
    FistClip c = combo.clips.get(combo.at);
    FistStrike t = combo.strikes.get(combo.at);
    if (combo.at + 1 < combo.clips.size()) {
      if (frame < fistCancel(t, c)) return;
      combo.at++;
      FistClip n = combo.clips.get(combo.at);
      FistStrike nt = combo.strikes.get(combo.at);
      StudioBridge.carryInto(n.motion);
      StudioBridge.setTravel(nt.step / 100f);
      StudioBridge.fistsMark(n.part, nt.kind, nt.reach, fistHit(nt, n));
      speed = nt.speed / 100f;
      frame = fistStart(nt, n);
      length = StudioBridge.motionLength();
      return;
    }
    // the game's end of a blow (fists_cfg.h endFrame): 14 frames after its cancel frame, its stand blending in
    int end = Math.min(c.last, fistCancel(t, c) + 14);
    if (frame >= end) {
      frame = end;
      playing = false;
      fistsCombo = null;
      main.post(() -> play.setText(t(R.string.studio_v_play)));
    }
  }

  private void fistChanged() {
    fistsDirty = true;
    if (fistSave != null) {
      fistSave.setText("Save to pack ●");
      style(fistSave, true);
    }
    autosaveSoon();
  }

  private void closeFists() {
    autosaveNow();  // a change still waiting is the pack open now
    fistsOpen = false;
    fistsCombo = null;
    speed = 1f;
    StudioBridge.fistsMark(-1, 0, -1, 0);
    StudioBridge.setTravel(1f);
    StudioBridge.setInPlace(true);
  }

  // The tuning saved by itself (DevJunior's report 04.12.2026: the combo changed in the Studio, "nada cambia": the
  // pack's fists.cfg was never written, the button at the page's foot unseen): AUTOSAVE_MS after the last change, and
  // when the Studio goes to the background; the game reads the file again while it runs.
  private static final long AUTOSAVE_MS = 700;
  private final Runnable autosave = this::autosaveNow;

  private void autosaveSoon() {
    main.removeCallbacks(autosave);
    main.postDelayed(autosave, AUTOSAVE_MS);
  }

  private void autosaveNow() {
    main.removeCallbacks(autosave);
    if (files == null) return;
    if (combatDirty && !combatPack.isEmpty()) {
      combatDirty = !quietSave("mods/" + combatPack + "/melee/combat.cfg", tuningText(), combatSave);
    }
    if (ganDirty && !ganPack.isEmpty()) {
      ganDirty = !quietSave("mods/" + ganPack + "/melee/ganado.cfg", ganTuningText(), ganSave);
    }
    if (fistsDirty && !fistsPack.isEmpty()) {
      fistsDirty = !quietSave("mods/" + fistsPack + "/melee/fists.cfg", fistsTuningText(), fistSave);
    }
    if (camDirty && !camPack.isEmpty()) {
      camDirty = !quietSave("mods/" + camPack + "/melee/camera.cfg", cameraText(), camSave);
    }
  }

  // `text` to `rel` without a toast unless it fails; the page's save button says so (true saved)
  private boolean quietSave(String rel, String text, Button button) {
    String why = files.writeText(rel, text);
    boolean ok = why.isEmpty();
    if (!ok) toast("Not saved: " + why);
    if (button != null) {
      button.setText(ok ? "Saved to pack \u2713" : "Save to pack \u25cf");
      style(button, !ok);
    }
    return ok;
  }

  private void saveFists() {
    String why = files.writeText("mods/" + fistsPack + "/melee/fists.cfg", fistsTuningText());
    if (!why.isEmpty()) {
      toast("Not saved: " + why);
      return;
    }
    fistsDirty = false;
    toast("Saved to " + fistsPack + "/melee/fists.cfg");
    showTab(4);
  }

  // melee/fists.cfg (whole/runtime/fists_cfg.h): the turn to foes, the blows that differ from the defaults
  private String fistsTuningText() {
    StringBuilder b = new StringBuilder("# CubeEvil4 fists tuning, written by CubeEvil4 Studio (Combat tab, Fists).\n"
        + "# The game reads it next to fists.dat; frames of the clip, reach in mm, step and speed in %.\n\n[fists]\n");
    b.append("magnet = ").append(num(fistMagnet)).append('\n');
    b.append("cameras = ").append(fistCameras ? 1 : 0).append('\n');
    for (int k = 0; k < FIST_SLOTS; k++) {
      FistStrike t = fistTune[k];
      if (t.plain()) continue;
      b.append("\n[strike ").append(k + 1).append("]\n");
      if (!t.clip.isEmpty()) b.append("clip = ").append(t.clip).append('\n');
      if (t.start >= 0) b.append("start = ").append(t.start).append('\n');
      if (t.hit >= 0) b.append("hit = ").append(t.hit).append('\n');
      if (t.cancel >= 0) b.append("cancel = ").append(t.cancel).append('\n');
      b.append("kind = ").append(t.kind == 1 ? "punch" : t.kind == 2 ? "kick" : "auto").append('\n');
      if (t.reach >= 0) b.append("reach = ").append(num(t.reach)).append('\n');
      b.append("step = ").append(num(t.step)).append('\n');
      b.append("speed = ").append(num(t.speed)).append('\n');
    }
    FistStrike ct = fistTune[FIST_COUNTER];
    if (!ct.plainCounter()) {
      b.append("\n[counter]\n");
      if (!ct.clip.isEmpty()) b.append("clip = ").append(ct.clip).append('\n');
      if (ct.start >= 0) b.append("start = ").append(ct.start).append('\n');
      if (ct.hit >= 0) b.append("hit = ").append(ct.hit).append('\n');
      if (ct.cancel >= 0) b.append("cancel = ").append(ct.cancel).append('\n');
      b.append("kind = ").append(ct.kind == 1 ? "punch" : ct.kind == 2 ? "kick" : "auto").append('\n');
      if (ct.reach >= 0) b.append("reach = ").append(num(ct.reach)).append('\n');
      b.append("step = ").append(num(ct.step)).append('\n');
      b.append("speed = ").append(num(ct.speed)).append('\n');
    }
    return b.toString();
  }

  private void readFistTuning(String text) {
    for (int k = 0; k < FIST_SLOTS; k++) fistTune[k] = new FistStrike();
    fistTune[FIST_COUNTER] = FistStrike.counter();
    fistMagnet = 1800f;
    fistCameras = false;
    if (text == null) return;
    FistStrike cur = null;
    boolean global = false;
    for (String raw : text.split("\n")) {
      String line = raw.contains("#") ? raw.substring(0, raw.indexOf('#')) : raw;
      line = line.trim();
      if (line.isEmpty()) continue;
      if (line.startsWith("[") && line.endsWith("]")) {
        String[] w = line.substring(1, line.length() - 1).trim().split("\\s+", 2);
        cur = null;
        global = w[0].equals("fists");
        if (w[0].equals("counter")) cur = fistTune[FIST_COUNTER];
        if (w.length == 2 && w[0].equals("strike")) {
          try {
            int k = Integer.parseInt(w[1].trim());
            if (k >= 1 && k <= FIST_SLOTS) cur = fistTune[k - 1];
          } catch (NumberFormatException ignored) {
          }
        }
        continue;
      }
      int eq = line.indexOf('=');
      if (eq < 0 || (cur == null && !global)) continue;
      String key = line.substring(0, eq).trim(), val = line.substring(eq + 1).trim();
      if (cur != null && key.equals("clip")) { cur.clip = val.length() < 32 ? val : ""; continue; }
      if (cur != null && key.equals("kind")) { cur.kind = val.equals("punch") ? 1 : val.equals("kick") ? 2 : 0; continue; }
      float v;
      try { v = Float.parseFloat(val); } catch (NumberFormatException e) { continue; }
      if (global) {
        if (key.equals("magnet")) fistMagnet = Math.max(0, Math.min(5000, v));
        else if (key.equals("cameras")) fistCameras = v >= 0.5f;
        continue;
      }
      if (key.equals("hit")) cur.hit = v < 0 ? -1 : (int) v;
      else if (key.equals("start")) cur.start = v < 0 ? -1 : (int) v;
      else if (key.equals("cancel")) cur.cancel = v < 0 ? -1 : (int) v;
      else if (key.equals("reach")) cur.reach = v < 0 ? -1 : Math.min(3000, v);
      else if (key.equals("step")) cur.step = Math.max(0, Math.min(150, v));
      else if (key.equals("speed")) cur.speed = Math.max(50, Math.min(250, v));
    }
  }

  // ---- the Combat tab's "Camera" (DevJunior, 03.12.2026: "pon la cámara de Resident Evil 4 remake de movimiento, para
  // que combine todos nuestro sistema"): the remake's follow camera of the game's patch 0967 (whole/runtime/
  // follow_cam_cfg.h: the same shape the game takes), Leon seen through it as the game shows him walking or standing,
  // the stick's look up / down and running to try; saved to a pack's melee/camera.cfg, which the game reads (also while
  // it runs). The menu's "Remake camera" switches it in the game.
  private static final String[] CAM_KEYS = {"distance", "height", "side", "pitch", "fov", "run_back", "run_fov", "ease",
      "dodge_follow", "dodge_blur"};
  private static final float[] CAM_DEFAULTS = {1700f, 1450f, 400f, -6f, 50f, 350f, 3f, 15f, 100f, 12f};
  private boolean camOpen, camDirty, camThrough = true, camRun;
  private String camPack = "";
  private final float[] camValues = CAM_DEFAULTS.clone();
  private float camLook;
  private Button camSave;
  // the same file's [move] (DevJunior, 03.12.2026: "lo de la aceleración y la velocidad de movimiento si lo puedo editar
  // en el estudio estaría bien, así puedo modificar qué tan rápido va Leon"; whole/runtime/follow_cam_cfg.h): Leon's
  // walk, jog, sprint, turns, dodges and crouched walk in %, the dodge's style (0 the remake's light steps, 1 rolls)
  // and the roll while running (0 / 1)
  private static final String[] MOVE_KEYS = {"walk", "jog", "sprint", "turn", "dodge", "crouch", "dodge_style",
      "roll_running", "bullet_time", "bullet_slow"};
  // (the same day: "si logro esquivar perfectamente un golpe cuando estoy apuntando ... se active tiempo bala") the
  // bullet time's game frames after a perfect dodge begun while aiming (0 none) and the enemies' pace in it (%)
  private static final float[] MOVE_DEFAULTS = {100f, 100f, 100f, 100f, 100f, 100f, 0f, 1f, 75f, 50f};
  private final float[] moveValues = MOVE_DEFAULTS.clone();

  private void showCamera() {
    content.addView(note("Leon's movement (how fast he walks, jogs, sprints, turns and dodges; light steps or rolls) "
        + "and the remake's follow camera, saved together to a mod pack's melee/camera.cfg. The game takes changes "
        + "while it runs (the movement once Leon stands still)."));
    content.addView(note("The remake's follow camera while Leon walks or stands (the menu's \"Remake camera\"): see him "
        + "through it as the game does, try the stick's look up / down and running, set its distance, height, side, "
        + "pitch and field of view, then save to a mod pack. Aiming keeps the game's camera. The last two work in the "
        + "game with any camera: how fast it follows Leon's dodges, and the short blur when an enemy's blow goes "
        + "through a dodge (a perfect dodge)."));
    if (!modelLoaded || ganadoShown) {
      String leon = discFile("em/pl00.drs");
      Button load = card(t(R.string.studio_e_load), leon == null ? t(R.string.studio_e_load_first) : t(R.string.studio_e_load_detail));
      load.setEnabled(leon != null);
      load.setOnClickListener(v -> { ganadoShown = false; openArchive(leon, "pl00.drs"); if (modelLoaded) showTab(4); });
      content.addView(load, item());
      return;
    }
    content.addView(text("Mod pack", 14, TEXT, true));
    boolean any = false;
    for (StudioFiles.Item p : files.list("mods")) {
      if (!p.dir || files.list("mods/" + p.name + "/melee").isEmpty()) continue;
      any = true;
      Button b = pill(p.name, camOpen && p.name.equals(camPack));
      b.setOnClickListener(v -> openCamera(p.name));
      content.addView(b, item());
    }
    if (!any) content.addView(note("No mod pack with a melee folder in CubeEvil4 Mods (the RE9 finishers pack has one)."));
    if (!camOpen) return;

    content.addView(section("Try it"));
    LinearLayout tries = row();
    Button through = pill(camThrough ? "Through the camera" : "Free view (the camera drawn)", camThrough);
    through.setOnClickListener(v -> { camThrough = !camThrough; camPreview(); showTab(4); });
    tries.addView(through, chip());
    Button run = pill(camRun ? "Running" : "Walking / standing", camRun);
    run.setOnClickListener(v -> { camRun = !camRun; camPreview(); showTab(4); });
    tries.addView(run, chip());
    content.addView(wrap(tries));
    content.addView(slider("The stick looks up / down", "°", -40, 40, 1, camLook, x -> { camLook = x; camPreview(); }));

    content.addView(section("The camera"));
    String[] labels = {"Distance behind", "Pivot height", "To his right", "Pitch at rest", "Field of view",
        "Further back running", "Wider running", "Ease in and out", "Follows a dodge (a frame)",
        "Blur after a perfect dodge"};
    String[] units = {"mm", "mm", "mm", "°", "°", "mm", "°", "%", "%", "frames"};
    float[][] ranges = {{500, 4000, 50}, {800, 2500, 25}, {-1000, 1000, 25}, {-30, 30, 1}, {30, 90, 1},
        {0, 1500, 50}, {0, 15, 1}, {5, 100, 5}, {20, 100, 5}, {0, 30, 1}};
    for (int k = 0; k < CAM_KEYS.length; k++) {
      final int kk = k;
      content.addView(slider(labels[k], units[k], ranges[k][0], ranges[k][1], ranges[k][2], camValues[k], x -> {
        camValues[kk] = x;
        camChanged();
        camPreview();
      }));
    }
    content.addView(section("Leon's movement"));
    content.addView(note("100 % is the mod's own pace. Lower is calmer, higher is snappier."));
    String[] mLabels = {"Walk", "Jog", "Sprint", "Turning", "Dodges (their pace)", "Crouched walk"};
    float[][] mRanges = {{50, 200, 5}, {50, 200, 5}, {50, 200, 5}, {40, 250, 5}, {50, 200, 5}, {50, 200, 5}};
    for (int k = 0; k < 6; k++) {
      final int kk = k;
      content.addView(slider(mLabels[k], "%", mRanges[k][0], mRanges[k][1], mRanges[k][2], moveValues[k], x -> {
        moveValues[kk] = x;
        camChanged();
      }));
    }
    content.addView(note("The dodge (the run key twice, or once while aiming):"));
    LinearLayout styles = row();
    Button stepsB = pill("Light steps (the remake's)", moveValues[6] < 0.5f);
    stepsB.setOnClickListener(v -> { moveValues[6] = 0f; camChanged(); showTab(4); });
    styles.addView(stepsB, chip());
    Button rollsB = pill("Rolls", moveValues[6] >= 0.5f);
    rollsB.setOnClickListener(v -> { moveValues[6] = 1f; camChanged(); showTab(4); });
    styles.addView(rollsB, chip());
    content.addView(wrap(styles));
    if (moveValues[6] < 0.5f) {
      LinearLayout rr = row();
      Button roll = pill(moveValues[7] >= 0.5f ? "Running: a roll" : "Running: a light step too", moveValues[7] >= 0.5f);
      roll.setOnClickListener(v -> { moveValues[7] = moveValues[7] >= 0.5f ? 0f : 1f; camChanged(); showTab(4); });
      rr.addView(roll, chip());
      content.addView(wrap(rr));
    }

    content.addView(section("Bullet time"));
    content.addView(note("A perfect dodge (an enemy's blow goes through the dodge) slows the game and shows the melee "
        + "prompt over that Ganado: the action button draws Leon to him for the game's melee (kick, melee moves), or "
        + "the knife button's counter kick (Fists page: \"Counter\")."));
    content.addView(slider("Bullet time (0: none)", "frames", 0, 300, 5, moveValues[8], x -> {
      moveValues[8] = x;
      camChanged();
    }));
    content.addView(slider("Enemies' pace in it", "%", 25, 75, 1, moveValues[9], x -> {
      moveValues[9] = x;
      camChanged();
    }));

    LinearLayout actions = row();
    Button save = pill(camDirty ? "Save to pack ●" : "Save to pack", camDirty);
    save.setOnClickListener(v -> saveCamera());
    camSave = save;
    actions.addView(save, chip());
    Button reset = pill("The remake's defaults", false);
    reset.setOnClickListener(v -> {
      System.arraycopy(CAM_DEFAULTS, 0, camValues, 0, CAM_DEFAULTS.length);
      System.arraycopy(MOVE_DEFAULTS, 0, moveValues, 0, MOVE_DEFAULTS.length);
      camChanged();
      camPreview();
      showTab(4);
    });
    actions.addView(reset, chip());
    content.addView(wrap(actions));
  }

  private void openCamera(String pack) {
    autosaveNow();
    camPack = pack;
    camOpen = true;
    camDirty = false;
    System.arraycopy(CAM_DEFAULTS, 0, camValues, 0, CAM_DEFAULTS.length);
    System.arraycopy(MOVE_DEFAULTS, 0, moveValues, 0, MOVE_DEFAULTS.length);
    String text = files.readText("mods/" + pack + "/melee/camera.cfg");
    if (text != null) {
      boolean in = false, mv = false;
      for (String raw : text.split("\n")) {
        String line = raw.contains("#") ? raw.substring(0, raw.indexOf('#')) : raw;
        line = line.trim();
        if (line.startsWith("[")) { in = line.startsWith("[follow]"); mv = line.startsWith("[move]"); continue; }
        int eq = line.indexOf('=');
        if ((!in && !mv) || eq < 0) continue;
        String key = line.substring(0, eq).trim();
        try {
          float v = Float.parseFloat(line.substring(eq + 1).trim());
          if (mv) {
            for (int k = 0; k < MOVE_KEYS.length; k++) if (MOVE_KEYS[k].equals(key)) moveValues[k] = v;
            continue;
          }
          for (int k = 0; k < CAM_KEYS.length; k++) if (CAM_KEYS[k].equals(key)) camValues[k] = v;
        } catch (NumberFormatException ignored) {
        }
      }
    }
    title.setText(pack + " · Camera & movement");
    camPreview();
    showTab(4);
  }

  // melee/camera.cfg (whole/runtime/follow_cam_cfg.h)
  private String cameraText() {
    StringBuilder b = new StringBuilder("# CubeEvil4 follow camera and Leon's movement, written by CubeEvil4 Studio "
        + "(Combat tab, Camera & movement).\n"
        + "# The game's \"Remake camera\" takes it; mm, degrees, %.\n\n[follow]\n");
    for (int k = 0; k < CAM_KEYS.length; k++) b.append(CAM_KEYS[k]).append(" = ").append(num(camValues[k])).append('\n');
    b.append("\n# Leon's movement (%; dodge_style 0 the remake's light steps, 1 rolls; roll_running 0 / 1;\n"
        + "# bullet_time game frames after a perfect dodge while aiming, 0 none; bullet_slow the enemies' pace %)\n[move]\n");
    for (int k = 0; k < MOVE_KEYS.length; k++) {
      b.append(MOVE_KEYS[k]).append(" = ").append(num(moveValues[k])).append('\n');
    }
    return b.toString();
  }

  private void camPreview() {
    if (!camOpen) return;
    StudioBridge.followView(cameraText(), camLook, camRun ? 1f : 0f, camThrough);
  }

  private void camChanged() {
    camDirty = true;
    if (camSave != null) {
      camSave.setText("Save to pack ●");
      style(camSave, true);
    }
    autosaveSoon();
  }

  private void closeCamera() {
    autosaveNow();  // a change still waiting is the pack open now
    camOpen = false;
    StudioBridge.followOff();
  }

  private void saveCamera() {
    String why = files.writeText("mods/" + camPack + "/melee/camera.cfg", cameraText());
    if (!why.isEmpty()) {
      toast("Not saved: " + why);
      return;
    }
    camDirty = false;
    toast("Saved to " + camPack + "/melee/camera.cfg");
    showTab(4);
  }

  // ---- the Edit tab's "Weapons" (DevJunior, 03.12.2026: "mejoras a la herramienta para poder modificar armas y
  // reemplazarlas a gusto"): a weapon of Leon's (the disc's or a pack's: a converted one too) in his hand, moved,
  // turned and sized there, saved into a pack's em/wepNN.drs
  private boolean editWeapons;
  // Edit › Model (DevJunior, 10.12.2026: "editar texturas … en tiempo real"; colour per picture, a picture in its
  // place, a brush, shine off): the picture chosen (its TPL entry and number) and its settings
  private boolean editModel;
  private String viewFile = "";
  private int paintTpl = -1, paintImage = -1;
  private float pHue = 0, pSat = 1, pBright = 1, pContrast = 1;
  private boolean pMatte, brushOn;
  private int brushColour = 0xFFB01818, brushSize = 6, brushStrength = 100;
  private boolean brushErase;
  private final Map<String, android.graphics.Bitmap> brushLayers = new LinkedHashMap<>();
  private android.graphics.Bitmap paintShown;
  private android.widget.ImageView paintView;
  private static final int PICK_PICTURE = 46, SAVE_MODEL_ZIP = 47, SAVE_PICTURE = 48;
  private static final int[] SWATCHES = {0xFFB01818, 0xFF7A1010, 0xFF2A2A2A, 0xFF101010, 0xFFF0F0F0, 0xFF6B4A2A,
      0xFF3B2A1A, 0xFF1A3A7A, 0xFF2A6A2A, 0xFFC8A040, 0xFF8A8A8A, 0xFFD8B08C};
  private String weaponInto = "";  // Convert: the weapon an RE4 Remake weapon goes into ("" auto)
  private static final String[][] LEON_WEAPONS = {
      {"wep02", "Handgun"}, {"wep04", "Blacktail"}, {"wep01", "Punisher"}, {"wep03", "Red9"}, {"wep17", "Matilda"},
      {"wep06", "Killer7"}, {"wep05", "Broken Butterfly"}, {"wep15", "Handcannon"}, {"wep07", "Shotgun"}, {"wep33", "Riot gun"},
      {"wep08", "Striker"}, {"wep09", "Rifle"}, {"wep10", "Semi-auto rifle"}, {"wep11", "TMP"},
      {"wep12", "Chicago Typewriter"}};
  private String fitWeapon = "";   // wepNN being fitted ("" none)
  private String fitFrom = "";     // its archive: "disc" or a pack's name
  private String fitPack = "";     // the pack it is saved to
  private final float[] fitValues = {0, 0, 0, 0, 0, 0, 1};  // forward, up, side mm; pitch, yaw, roll °; size
  private boolean fitDirty;
  private String fitLog = "";

  private static String weaponName(String stem) {
    for (String[] w : LEON_WEAPONS) if (w[0].equals(stem)) return w[1];
    return stem;
  }

  // where the weapon's archive comes from: rel below game/ ("" none)
  private String fitSource() {
    if (fitWeapon.isEmpty()) return "";
    if (fitFrom.equals("disc")) {
      String d = discFile("em/" + fitWeapon + ".drs");
      return d == null ? "" : d;
    }
    String r = "mods/" + fitFrom + "/em/" + fitWeapon + ".drs";
    return files.size(r) >= 0 ? r : "";
  }

  // ---- Edit › Model: the outfit's pictures, coloured, replaced, painted, without their shine; seen on the model at
  // once (the viewer's textures follow) and written into the archive when saved
  private boolean paintWritable(String path) {
    return path != null && (path.startsWith(getCacheDir().getPath()) || path.startsWith(getFilesDir().getPath()));
  }

  private String paintKey() { return paintTpl + ":" + paintImage; }

  private boolean editPieces;  // Edit › Model: the pieces (on: taking off, putting on) or the pictures
  private String sourceName = "";
  private String[] sourceParts = new String[0];
  private final java.util.Set<String> sourcePicked = new java.util.LinkedHashSet<>();
  private float legsFrom = 190, feetSize = 80;  // where a leg is cut; the feet's size
  private boolean pieceArms;
  private String pieceWorkPath, pieceWorkName;  // the outfit last edited (to come back after converting a source)
  private String cutPick = "";
  private float cutFrom = 100;
  private float shArms = 1, shForearms = 1, shShoulders = 0, shWidth = 0, shChest = 1, shWaist = 1, shLegs = 1;
  private float shHips = 1, shCalves = 1, shPecs = 1, shGlutes = 1;
  private float shThick = 0;  // mm along the surface
  private float pThick = 0;   // the picked part's thickness (mm)
  private float pSmooth = 0, pLength = 0;  // its smoothing (rounds) and its lower edge drawn down (mm)
  private float vDepth = 90;  // the T-shirt's V (mm)
  private boolean teeOwnSkin = true;  // its neck and V from the body's own skin (a part picked in the outfit to take from)
  private float bulletCount = 9, bulletSpacing = 13, bulletHeight = 45, bulletSize = 125;
  private final java.util.Set<String> partHidden = new java.util.HashSet<>();  // "model:colour" not drawn (an eye shut)
  private final java.util.Set<Integer> layerOpen = new java.util.HashSet<>();  // the layers whose parts are shown
  // (DevJunior, 01.01.2027: "que … las piezas salgan como las otras … y ya yo las arrastro entre los 2 conjuntos como si
  // pasara una capa de una imagen a otra") the two sets side by side
  private LinearLayout leftPanel, donorPanel;
  private View stageView;
  private static final class LayerRow {  // a layer of the outfit as it is on the panel: a place to drop on
    final View view;
    final int level;
    LayerRow(View v, int l) { view = v; level = l; }
  }
  private final List<LayerRow> layerRows = new ArrayList<>();  // top first
  private View layersHead;             // the section's title, to bring the layers into sight while dragging
  private static final class Taken {   // what is dragged
    boolean layer;                     // a whole layer of it: put between others, never into one
    boolean mine;                      // a layer's parts of the outfit itself (keys "model:colour")
    boolean head;                      // the other model's whole head
    final List<String> keys = new ArrayList<>();  // else its parts: "entry:tpl:colour", or "<mesh file>|<material>"
  }
  private int dropLevel = -1;          // the layer new parts go to (-1: on top)
  private boolean dropNew;             // a layer of its own just above dropLevel
  private int donorScroll;
  private static final class RawPiece {
    String key, name;
    int triangles;
    android.graphics.Bitmap look;
  }
  private final java.util.Map<String, List<RawPiece>> rawLooks = new java.util.HashMap<>();  // by mod, character, costume, colours
  private TextView pickLabel;  // on the view: the piece picked (DevJunior: "no sé qué parte estoy moviendo")
  private ScrollView panelScroll;
  private boolean shapeWhole = true;  // the sliders on the whole outfit, or only on the picked layer
  // the layers: "model:colour" → level (1 the lowest; 0 left out of the layers: the head, the hands at first)
  private final java.util.LinkedHashMap<String, Integer> layerLevel = new java.util.LinkedHashMap<>();
  private String layerOrderOf = "", layerPick = "";
  private float layerGap = 4;
  private boolean layerGrow = true;  // the upper layers grow over the lower (else the lower go under)
  private float neckFrom = 90;       // % from the chest's joint (0) to the neck's (100) and the head's (200)
  // the gizmo on the picked layer (0 none, 1 move, 2 turn, 3 size) and the placement it gives
  private int pieceGizmoMode = 0;
  private float[] pMove = {0, 0, 0}, pSize = {1, 1, 1}, pTurn = {1, 0, 0, 0, 1, 0, 0, 0, 1};
  private float[] dragMove, dragSize, dragTurn;
  private TextView placeInfo;
  // (01.01.2027) the steps back and forward of each outfit's file, apart: one list for all put an outfit's old file in
  // another's place
  private static final class History {
    final List<java.io.File> undo = new ArrayList<>(), redo = new ArrayList<>();
  }
  private static final int STEPS = 12;
  private final java.util.Map<String, History> histories = new java.util.HashMap<>();
  private int historyNo;
  private boolean sizeOpen;       // the list of what takes the room is shown
  private String[] rawSource;     // a model not converted yet, picked to take pieces from (a row as `skins`)
  private final java.util.Set<String> rawPicked = new java.util.LinkedHashSet<>();  // its pieces "<mesh file>|<material>"
  private boolean pieceImport;    // the mod picker was opened from the model editor
  private static final int PICK_SOURCE = 49, SAVE_PACK_ZIP = 50;

  private void showModelEdit() {
    LinearLayout sub = row();
    Button pics = pill(t(R.string.studio_me_pictures), !editPieces), pcs = pill(t(R.string.studio_me_pieces), editPieces);
    pics.setOnClickListener(v -> { editPieces = false; showTab(3); });
    pcs.setOnClickListener(v -> { editPieces = true; showTab(3); });
    sub.addView(pics, chip());
    sub.addView(pcs, chip());
    content.addView(sub);
    if (editPieces) {
      showPieceEdit();
      return;
    }
    content.addView(note(t(R.string.studio_pic_intro)));
    if (!modelLoaded) {
      content.addView(note(t(R.string.studio_open_first)));
      return;
    }
    final String path = StudioBridge.archivePath();
    if (!paintWritable(path)) {
      Button copy = card(t(R.string.studio_copy_title, viewFile), t(R.string.studio_copy_detail));
      copy.setOnClickListener(v -> paintCopy());
      content.addView(copy, item());
      return;
    }
    outfitBar(path);
    TextView head = text(t(R.string.studio_pic_head, viewFile), 14, TEXT, true);
    head.setPadding(0, dp(8), 0, dp(2));
    content.addView(head);
    String[] list = StudioBridge.paintList();
    boolean selectedThere = false;
    for (String line : list) selectedThere |= line.startsWith(paintTpl + "\t" + paintImage + "\t");
    if (!selectedThere) paintTpl = paintImage = -1;
    if (list.length == 0) content.addView(note(t(R.string.studio_pic_none)));
    for (String line : list) {
      String[] f = line.split("\t", -1);
      if (f.length < 6) continue;
      final int tpl = Integer.parseInt(f[0]), image = Integer.parseInt(f[1]);
      LinearLayout r = row();
      android.widget.ImageView thumb = new android.widget.ImageView(this);
      thumb.setImageBitmap(paintBitmap(tpl, image, 96));
      thumb.setScaleType(android.widget.ImageView.ScaleType.FIT_CENTER);
      r.addView(thumb, new LinearLayout.LayoutParams(dp(48), dp(48)));
      boolean sel = tpl == paintTpl && image == paintImage;
      Button b = pill(t(R.string.studio_pic_item, image, f[2], f[3]) + ("1".equals(f[5]) ? t(R.string.studio_pic_edited) : "")
          + "\n" + f[4], sel);
      b.setAllCaps(false);
      b.setOnClickListener(v -> paintSelect(tpl, image));
      LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
      lp.setMargins(dp(6), 0, 0, 0);
      r.addView(b, lp);
      content.addView(r, item());
    }
    if (paintTpl >= 0) paintControls();

    TextView save = text(t(R.string.studio_save), 13, TEXT, true);
    save.setPadding(0, dp(10), 0, 0);
    content.addView(save);
    Button into = card(t(R.string.studio_save_into), t(R.string.studio_save_into_detail, viewFile)
        + (archivePath == null ? t(R.string.studio_save_into_zipnote) : ""));
    into.setOnClickListener(v -> paintSaveInto(false));
    content.addView(into, item());
    Button zip = card(t(R.string.studio_save_zip), t(R.string.studio_save_zip_detail, viewFile));
    zip.setOnClickListener(v -> paintSaveInto(true));
    content.addView(zip, item());
    packRow(path);
  }

  private void paintSelect(int tpl, int image) {
    paintTpl = tpl;
    paintImage = image;
    float[] g = StudioBridge.paintGet(tpl, image);
    pHue = g[0];
    pSat = g[1];
    pBright = g[2];
    pContrast = g[3];
    pMatte = g[4] != 0;
    showTab(3);
  }

  private android.graphics.Bitmap paintBitmap(int tpl, int image, int side) {
    int[] px = StudioBridge.paintPixels(tpl, image, side);
    if (px.length < 2 || px[0] <= 0 || px[1] <= 0) {
      return android.graphics.Bitmap.createBitmap(1, 1, android.graphics.Bitmap.Config.ARGB_8888);
    }
    return android.graphics.Bitmap.createBitmap(px, 2, px[0], px[0], px[1], android.graphics.Bitmap.Config.ARGB_8888)
        .copy(android.graphics.Bitmap.Config.ARGB_8888, true);
  }

  // the picture's settings, the brush and the picture replaced
  @SuppressLint("ClickableViewAccessibility")
  private void paintControls() {
    TextView name = text(t(R.string.studio_picture_n, paintImage), 14, ACCENT, true);
    name.setPadding(0, dp(10), 0, dp(2));
    content.addView(name);
    paintShown = paintBitmap(paintTpl, paintImage, 0);
    paintView = new android.widget.ImageView(this);
    paintView.setImageBitmap(paintShown);
    paintView.setAdjustViewBounds(true);
    paintView.setScaleType(android.widget.ImageView.ScaleType.FIT_CENTER);
    paintView.setBackgroundColor(0xFF2A2E36);
    int side = Math.min(dp(300), getResources().getDisplayMetrics().widthPixels - dp(40));
    content.addView(paintView, new LinearLayout.LayoutParams(side, side));
    paintView.setOnTouchListener((v, e) -> paintTouch(v, e));

    content.addView(slider(t(R.string.studio_hue), "°", -180, 180, 1, pHue, x -> { pHue = x; paintApply(); }));
    content.addView(slider(t(R.string.studio_saturation), " %", 0, 200, 1, pSat * 100, x -> { pSat = x / 100f; paintApply(); }));
    content.addView(slider(t(R.string.studio_brightness), " %", 0, 200, 1, pBright * 100, x -> { pBright = x / 100f; paintApply(); }));
    content.addView(slider(t(R.string.studio_contrast), " %", 0, 200, 1, pContrast * 100, x -> { pContrast = x / 100f; paintApply(); }));
    LinearLayout r1 = row();
    Button matte = pill(t(R.string.studio_shine_off), pMatte);
    matte.setOnClickListener(v -> { pMatte = !pMatte; style(matte, pMatte); paintApply(); });
    Button reset = pill(t(R.string.studio_reset), false);
    reset.setOnClickListener(v -> {
      StudioBridge.paintReset(paintTpl, paintImage);
      brushLayers.remove(paintKey());
      pHue = 0;
      pSat = pBright = pContrast = 1;
      pMatte = false;
      showTab(3);
    });
    r1.addView(matte, chip());
    r1.addView(reset, chip());
    if (paintShown.getWidth() >= 32 && paintShown.getHeight() >= 32) {
      final int halfTpl = paintTpl, halfImage = paintImage;
      Button half = pill(t(R.string.studio_half), false);
      half.setOnClickListener(v -> {
        String[] sizes = sizes();
        pictureHalf(halfTpl, halfImage, sizes.length == 0 ? 0 : Long.parseLong(sizes[0].split("\t")[0]));
      });
      r1.addView(half, chip());
    }
    content.addView(wrap(r1));
    content.addView(note(t(R.string.studio_shine_note)));

    LinearLayout r2 = row();
    Button pick = pill(t(R.string.studio_pic_yours), false);
    pick.setOnClickListener(v -> {
      android.content.Intent i = new android.content.Intent(android.content.Intent.ACTION_OPEN_DOCUMENT);
      i.addCategory(android.content.Intent.CATEGORY_OPENABLE);
      i.setType("image/*");
      try { startActivityForResult(i, PICK_PICTURE); } catch (Exception e) { toast(t(R.string.studio_no_picker, e.getMessage())); }
    });
    Button own = pill(t(R.string.studio_pic_own), false);
    own.setOnClickListener(v -> { StudioBridge.paintReplace(paintTpl, paintImage, null, 0, 0); paintRefresh(); });
    // (DevJunior, 10.12.2026: "falta la función que permite extraer una textura para editarla en otro software")
    Button export = pill(t(R.string.studio_export_png), false);
    export.setOnClickListener(v -> {
      android.content.Intent i = new android.content.Intent(android.content.Intent.ACTION_CREATE_DOCUMENT);
      i.addCategory(android.content.Intent.CATEGORY_OPENABLE);
      i.setType("image/png");
      String base = viewFile.replaceAll("\\.[A-Za-z0-9]+$", "");
      i.putExtra(android.content.Intent.EXTRA_TITLE, base + " picture " + paintImage + ".png");
      try { startActivityForResult(i, SAVE_PICTURE); } catch (Exception e) { toast(t(R.string.studio_no_picker, e.getMessage())); }
    });
    r2.addView(export, chip());
    r2.addView(pick, chip());
    r2.addView(own, chip());
    HorizontalScrollView s2 = new HorizontalScrollView(this);
    s2.addView(r2);
    content.addView(s2);
    content.addView(note(t(R.string.studio_export_note)));

    TextView bh = text(t(R.string.studio_brush), 13, TEXT, true);
    bh.setPadding(0, dp(8), 0, 0);
    content.addView(bh);
    LinearLayout r3 = row();
    Button on = pill(t(brushOn ? R.string.studio_brush_on : R.string.studio_brush_off), brushOn);
    on.setOnClickListener(v -> { brushOn = !brushOn; showTab(3); });
    Button erase = pill(t(R.string.studio_eraser), brushErase);
    erase.setOnClickListener(v -> { brushErase = !brushErase; style(erase, brushErase); });
    Button clear = pill(t(R.string.studio_brush_clear), false);
    clear.setOnClickListener(v -> {
      brushLayers.remove(paintKey());
      StudioBridge.paintBrush(paintTpl, paintImage, null);
      paintRefresh();
    });
    r3.addView(on, chip());
    r3.addView(erase, chip());
    r3.addView(clear, chip());
    HorizontalScrollView s3 = new HorizontalScrollView(this);
    s3.addView(r3);
    content.addView(s3);
    LinearLayout sw = row();
    for (int c : SWATCHES) {
      Button b = new Button(this);
      GradientDrawable d = new GradientDrawable();
      d.setColor(c);
      d.setCornerRadius(dp(14));
      d.setStroke(dp(c == brushColour ? 3 : 1), c == brushColour ? ACCENT : 0xFF555555);
      b.setBackground(d);
      b.setOnClickListener(v -> { brushColour = c; brushErase = false; showTab(3); });
      LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(dp(28), dp(28));
      lp.setMargins(0, 0, dp(6), 0);
      sw.addView(b, lp);
    }
    HorizontalScrollView ss = new HorizontalScrollView(this);
    ss.addView(sw);
    content.addView(ss);
    content.addView(slider(t(R.string.studio_size), " px", 1, 64, 1, brushSize, x -> brushSize = Math.round(x)));
    content.addView(slider(t(R.string.studio_strength), " %", 5, 100, 1, brushStrength, x -> brushStrength = Math.round(x)));
  }

  private void paintApply() {
    StudioBridge.paintColour(paintTpl, paintImage, pHue, pSat, pBright, pContrast, pMatte);
    paintRefresh();
  }

  private void paintRefresh() {
    if (paintView == null || paintTpl < 0) return;
    paintShown = paintBitmap(paintTpl, paintImage, 0);
    paintView.setImageBitmap(paintShown);
  }

  private android.graphics.PointF paintLast;

  // the brush: a stroke drawn on the picture's own layer (its pixels), sent to the model when the finger lifts
  private boolean paintTouch(View v, MotionEvent e) {
    if (!brushOn || paintShown == null) return false;
    v.getParent().requestDisallowInterceptTouchEvent(true);
    final int w = paintShown.getWidth(), h = paintShown.getHeight();
    // the picture's place in the view (FIT_CENTER)
    float k = Math.min(v.getWidth() / (float) w, v.getHeight() / (float) h);
    float ox = (v.getWidth() - w * k) / 2f, oy = (v.getHeight() - h * k) / 2f;
    android.graphics.PointF at = new android.graphics.PointF((e.getX() - ox) / k, (e.getY() - oy) / k);
    android.graphics.Bitmap layer = brushLayers.get(paintKey());
    if (layer == null || layer.getWidth() != w || layer.getHeight() != h) {
      layer = android.graphics.Bitmap.createBitmap(w, h, android.graphics.Bitmap.Config.ARGB_8888);
      brushLayers.put(paintKey(), layer);
    }
    android.graphics.Paint p = new android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG);
    p.setStrokeCap(android.graphics.Paint.Cap.ROUND);
    p.setStrokeWidth(brushSize);
    if (brushErase) {
      p.setXfermode(new android.graphics.PorterDuffXfermode(android.graphics.PorterDuff.Mode.CLEAR));
    } else {
      p.setColor((brushColour & 0xFFFFFF) | (Math.round(brushStrength * 2.55f) << 24));
    }
    android.graphics.Canvas onLayer = new android.graphics.Canvas(layer);
    android.graphics.Paint shown = new android.graphics.Paint(p);
    android.graphics.Canvas onView = new android.graphics.Canvas(paintShown);
    switch (e.getActionMasked()) {
      case MotionEvent.ACTION_DOWN:
        paintLast = at;
        onLayer.drawPoint(at.x, at.y, p);
        if (!brushErase) onView.drawPoint(at.x, at.y, shown);
        break;
      case MotionEvent.ACTION_MOVE:
        if (paintLast != null) {
          onLayer.drawLine(paintLast.x, paintLast.y, at.x, at.y, p);
          if (!brushErase) onView.drawLine(paintLast.x, paintLast.y, at.x, at.y, shown);
        }
        paintLast = at;
        break;
      case MotionEvent.ACTION_UP:
      case MotionEvent.ACTION_CANCEL:
        paintLast = null;
        int[] px = new int[w * h];
        layer.getPixels(px, 0, w, 0, 0, w, h);
        StudioBridge.paintBrush(paintTpl, paintImage, px);
        paintRefresh();
        return true;
      default:
        break;
    }
    paintView.invalidate();
    return true;
  }

  // a disc's (or a mod pack's) outfit copied into the Studio's own files, opened from there (the disc stays as it is)
  private void paintCopy() {
    java.io.File dir = new java.io.File(getFilesDir(), "edited");
    dir.mkdirs();
    java.io.File dest = new java.io.File(dir, viewFile.isEmpty() ? "outfit.drs" : viewFile);
    historyDrop(dest.getPath());
    String why = archivePath != null ? files.copy(archivePath, dest) : "the outfit's file is not known";
    if (!why.isEmpty()) {
      toast(t(R.string.studio_cannot_copy, why));
      return;
    }
    // the pack it came from stays as it is until the player says so (DevJunior, 02.01.2027: "que no se guarde en el mod, que pueda guardar
    // otro aparte"): the first change asks where to (packAsk)
    java.util.regex.Matcher m = java.util.regex.Pattern.compile("^mods/([^/]+)/em/[^/]+$").matcher(archivePath);
    setEditPack(dest.getPath(), "");
    packFrom = m.matches() ? m.group(1) : "";
    packAsked.remove(dest.getPath());
    paintReopen(dest.getPath());
  }

  private void paintReopen(String path) {
    String why = StudioBridge.openArchive(path, viewFile);
    if (why.isEmpty()) why = StudioBridge.loadComplete();
    if (!why.isEmpty()) {
      toast(viewFile + ": " + why);
      return;
    }
    brushLayers.clear();
    modelLoaded = true;
    updateInfo();
    showTab(3);
  }

  // the edits written into the outfit's file (then opened again: the edits are its own now), and as a .zip if asked
  private void paintSaveInto(boolean asZip) {
    final String path = StudioBridge.archivePath();
    java.io.File tmp = new java.io.File(path + ".saving");
    String r = StudioBridge.paintSave(tmp.getPath());
    if (!r.startsWith("ok\n")) {
      tmp.delete();
      toast(t(R.string.studio_not_saved, r));
      return;
    }
    if (!historyPut(path, tmp)) {
      tmp.delete();
      toast(t(R.string.studio_not_saved, t(R.string.studio_file_not_replaced)));
      return;
    }
    log("model editor: " + viewFile + "\n" + r.substring(3).trim());
    paintReopen(path);
    toast(t(R.string.studio_saved_into, viewFile));
    packSave(false);
    if (asZip) {
      android.content.Intent i = new android.content.Intent(android.content.Intent.ACTION_CREATE_DOCUMENT);
      i.addCategory(android.content.Intent.CATEGORY_OPENABLE);
      i.setType("application/zip");
      String base = viewFile.replaceAll("\\.[A-Za-z0-9]+$", "");
      i.putExtra(android.content.Intent.EXTRA_TITLE, (modName.isEmpty() ? "Edited " + base : modName + " edited") + ".zip");
      try { startActivityForResult(i, SAVE_MODEL_ZIP); } catch (Exception e) { toast(t(R.string.studio_no_picker, e.getMessage())); }
    }
  }

  // the edited outfit as a mod pack: <name>/em/<file>
  private void paintZip(android.net.Uri uri) {
    final java.io.File f = new java.io.File(StudioBridge.archivePath());
    String folder = (displayName(uri).replaceAll("\\.zip$", "")).replaceAll("[^A-Za-z0-9 _.-]", "").trim();
    if (folder.isEmpty()) folder = "Edited outfit";
    try (java.io.OutputStream os = getContentResolver().openOutputStream(uri, "w");
         java.util.zip.ZipOutputStream zip = new java.util.zip.ZipOutputStream(new java.io.BufferedOutputStream(os));
         java.io.InputStream in = new java.io.FileInputStream(f)) {
      zip.putNextEntry(new java.util.zip.ZipEntry(folder + "/em/" + viewFile));
      byte[] buf = new byte[1 << 16];
      for (int n; (n = in.read(buf)) > 0;) zip.write(buf, 0, n);
      zip.closeEntry();
      toast(t(R.string.studio_saved_zip, folder));
    } catch (Exception e) {
      toast(t(R.string.studio_not_saved, e.getMessage()));
    }
  }

  // ---- the edited outfit saved into a mod pack (DevJunior, 12.12.2026: "los modelos modificados no se guardan en los
  // archivos, a fuerzas tengo que hacerlo un .zip aparte"): the Studio edits its own copy; the pack it came from (or
  // the one picked) gets the file after each change, mods/PACK/em/<file>. The pack is kept beside the copy (<copy>.pack).
  private final java.util.concurrent.ExecutorService packWriter = java.util.concurrent.Executors.newSingleThreadExecutor();

  private String editPack(String path) {
    if (path == null) return "";
    java.io.File f = new java.io.File(path + ".pack");
    if (!f.isFile()) return "";
    try (java.io.InputStream in = new java.io.FileInputStream(f)) {
      byte[] b = new byte[256];
      int n = in.read(b);
      return n <= 0 ? "" : new String(b, 0, n, java.nio.charset.StandardCharsets.UTF_8).trim();
    } catch (Exception e) {
      return "";
    }
  }

  private void setEditPack(String path, String pack) {
    if (path == null) return;
    java.io.File f = new java.io.File(path + ".pack");
    if (pack == null || pack.isEmpty()) {
      f.delete();
      return;
    }
    try (java.io.OutputStream out = new java.io.FileOutputStream(f)) {
      out.write(pack.getBytes(java.nio.charset.StandardCharsets.UTF_8));
    } catch (Exception e) {
      android.util.Log.w("RE4Studio", "pack note " + f + ": " + e);
    }
  }

  // the outfit's file as it is now written into its pack (one after another: quick changes do not overlap)
  private void packSave(boolean quiet) {
    final String path = StudioBridge.archivePath();
    final String pack = editPack(path);
    if (pack.isEmpty() && paintWritable(path) && !viewFile.isEmpty() && packAsked.add(path)) packAsk(path);
    if (pack.isEmpty() || !paintWritable(path) || viewFile.isEmpty()) return;
    final String rel = "mods/" + pack + "/em/" + viewFile;
    packWriter.execute(() -> {
      String why;
      try (java.io.InputStream in = new java.io.FileInputStream(path)) {
        java.io.ByteArrayOutputStream b = new java.io.ByteArrayOutputStream();
        byte[] buf = new byte[1 << 16];
        for (int n; (n = in.read(buf)) > 0;) b.write(buf, 0, n);
        why = files.writeBytes(rel, b.toByteArray());
      } catch (Exception e) {
        why = String.valueOf(e.getMessage());
      }
      final String w = why;
      main.post(() -> {
        if (!w.isEmpty()) toast(t(R.string.studio_pack_not_saved, w));
        else if (!quiet) toast(t(R.string.studio_pack_saved, rel));
      });
    });
  }

  // ---- the outfit for the character's other models (DevJunior, 02.01.2027: "qué traje de Ashley se muestra en la cinemática de la
  // iglesia ... el studio debería dar la oportunidad de que trajes del personaje puede reemplazar cada modelo o todos"): a character
  // has an archive a situation, and the game takes each by itself. Written into the pack of this outfit
  private static final String[][] SAME_WHO = {{"pl01", "pl05", "pl11", "pl15"}, {"pl00", "pl08", "pl09", "pl10"}, {"pl0b", "pl0c"}};

  private String whereWorn(String stem) {
    switch (stem) {
      case "pl01": return t(R.string.studio_also_pl01);
      case "pl05": return t(R.string.studio_also_pl05);
      case "pl11": return t(R.string.studio_also_pl11);
      case "pl15": return t(R.string.studio_also_pl15);
      default:
        for (String[] c : CHARACTERS) if (c[0].equals(stem)) return c[1];
        return stem;
    }
  }

  // the disc's archive of that stem, "" none
  private String discOutfit(String stem) {
    for (String ext : new String[] {".drs", ".das"}) {
      String r = discFile("em/" + stem + ext);
      if (r != null) return r;
    }
    return "";
  }

  private void alsoSection(String path) {
    String file = viewFile.toLowerCase(Locale.ROOT);
    int dot = file.indexOf('.');
    final String own = dot < 0 ? file : file.substring(0, dot);
    final List<String> others = new ArrayList<>();
    for (String[] who : SAME_WHO)
      if (java.util.Arrays.asList(who).contains(own)) for (String s : who) if (!s.equals(own) && !discOutfit(s).isEmpty()) others.add(s);
    if (others.isEmpty()) return;
    pieceSection(t(R.string.studio_also_title));
    content.addView(note(t(R.string.studio_also_note)));
    if (editPack(path).isEmpty()) {
      content.addView(note(t(R.string.studio_also_pack)));
      return;
    }
    Button all = card(t(R.string.studio_also_all), editPack(path));
    all.setOnClickListener(v -> alsoWrite(others));
    content.addView(all, item());
    for (final String s : others) {
      Button b = card(whereWorn(s), s);
      b.setOnClickListener(v -> alsoWrite(java.util.Collections.singletonList(s)));
      content.addView(b, item());
    }
  }

  private void alsoWrite(List<String> stems) {
    if (busy) return;
    final String path = StudioBridge.archivePath(), pack = editPack(path);
    if (pack.isEmpty()) return;
    final List<String> ok = new ArrayList<>(), bad = new ArrayList<>();
    work(t(R.string.studio_working), 3, () -> {
      for (String s : stems) {
        String rel = discOutfit(s), name = rel.substring(rel.lastIndexOf('/') + 1);
        java.io.File base = new java.io.File(getCacheDir(), "also_base"), out = new java.io.File(getCacheDir(), "also_out");
        String why = files.copy(rel, base);
        if (why.isEmpty()) {
          String r = StudioBridge.outfitOnto(base.getPath(), name, out.getPath());
          if (!r.startsWith("ok\n")) {
            why = r;
          } else {
            log("model editor: " + name + "\n" + r.substring(3).trim());
            try (java.io.InputStream in = new java.io.FileInputStream(out)) {
              java.io.ByteArrayOutputStream b = new java.io.ByteArrayOutputStream();
              byte[] buf = new byte[1 << 16];
              for (int n; (n = in.read(buf)) > 0;) b.write(buf, 0, n);
              why = files.writeBytes("mods/" + pack + "/em/" + name, b.toByteArray());
            } catch (java.io.IOException e) {
              why = String.valueOf(e.getMessage());
            }
          }
        }
        base.delete();
        out.delete();
        if (why.isEmpty()) ok.add(s);
        else {
          bad.add(s + ": " + why);
          log("model editor: " + name + ": " + why);
        }
      }
    }, () -> {
      if (!bad.isEmpty()) toast(t(R.string.studio_not_done, android.text.TextUtils.join("\n", bad)));
      if (!ok.isEmpty()) toast(t(R.string.studio_also_done, android.text.TextUtils.join(", ", ok), pack));
    });
  }

  private String packFrom = "";  // the pack the opened outfit was copied from, "" none
  private final java.util.Set<String> packAsked = new java.util.HashSet<>();

  // the first change of an outfit: into a pack of its own, back into the one it came from, or only in the Studio
  private void packAsk(String path) {
    final List<String> names = new ArrayList<>();
    names.add(t(R.string.studio_pack_new));
    final String from = packFrom;
    if (!from.isEmpty()) names.add(t(R.string.studio_pack_into, from));
    names.add(t(R.string.studio_pack_none));
    Immersive.show(new android.app.AlertDialog.Builder(this).setTitle(t(R.string.studio_pack_ask)).setItems(names.toArray(new String[0]), (d, i) -> {
      if (i == 0) packNew(path);
      else if (i == 1 && !from.isEmpty()) packChoose(path, from);
    }).create());
  }

  private void packChoose(String path, String pack) {
    if (!path.equals(StudioBridge.archivePath())) return;
    setEditPack(path, pack);
    packSave(false);
    showTab(3);
  }

  // a new pack: its name asked, the outfit as it is now its first file (head, face and the cutscenes' expressions lie in it)
  private void packNew(String path) {
    final android.widget.EditText name = new android.widget.EditText(this);
    name.setSingleLine(true);
    name.setFilters(new android.text.InputFilter[] {new android.text.InputFilter.LengthFilter(40)});
    String who = "";
    for (String[] c : CHARACTERS) if (viewFile.toLowerCase(Locale.ROOT).startsWith(c[0])) who = c[1].replaceAll(" \\(.*", "");
    name.setText(packFree(who.isEmpty() ? "Skin" : "Skin " + who));
    name.selectAll();
    Immersive.show(new android.app.AlertDialog.Builder(this).setTitle(t(R.string.studio_pack_name)).setView(name)
        .setPositiveButton(android.R.string.ok, (d, i) -> {
          String n = name.getText().toString().replaceAll("[^\\p{L}\\p{N} _.-]", "").trim().replaceAll("^[ ._-]+", "");
          if (n.isEmpty()) n = "Skin";
          n = packFree(n);
          java.util.Set<String> mine = new java.util.HashSet<>(getSharedPreferences("studio", MODE_PRIVATE).getStringSet("packs", new java.util.HashSet<>()));
          mine.add(n);
          getSharedPreferences("studio", MODE_PRIVATE).edit().putStringSet("packs", mine).apply();
          packChoose(path, n);
        }).setNegativeButton(android.R.string.cancel, null).create());
  }

  // `name`, or with a number when a pack has it
  private String packFree(String name) {
    java.util.Set<String> there = new java.util.HashSet<>();
    for (StudioFiles.Item p : files.list("mods")) there.add(p.name.toLowerCase(Locale.ROOT));
    String n = name;
    for (int i = 2; there.contains(n.toLowerCase(Locale.ROOT)); i++) n = name + " " + i;
    return n;
  }

  // a pack made here as a .zip to keep or to give away: <pack>/em/... (not of the packs of others)
  private String zipOf = "";

  private void packZip(android.net.Uri uri) {
    final String pack = zipOf;
    if (pack.isEmpty()) return;
    packWriter.execute(() -> {  // (after the saves still waiting)
      String why = "";
      try (java.io.OutputStream os = getContentResolver().openOutputStream(uri, "w");
           java.util.zip.ZipOutputStream zip = new java.util.zip.ZipOutputStream(new java.io.BufferedOutputStream(os))) {
        int n = 0;
        for (StudioFiles.Item f : files.list("mods/" + pack + "/em")) {
          if (f.dir) continue;
          byte[] b = files.readBytes("mods/" + pack + "/em/" + f.name);
          if (b == null || b.length == 0) throw new java.io.IOException(f.name);
          zip.putNextEntry(new java.util.zip.ZipEntry(pack + "/em/" + f.name));
          zip.write(b);
          zip.closeEntry();
          n++;
        }
        if (n == 0) throw new java.io.IOException(pack);
      } catch (Exception e) {
        why = String.valueOf(e.getMessage());
      }
      final String w = why;
      main.post(() -> toast(w.isEmpty() ? t(R.string.studio_saved_zip, pack) : t(R.string.studio_not_saved, w)));
    });
  }

  // the packs to pick from, the one the changes go into marked
  private void packRow(String path) {
    final String now = editPack(path);
    TextView head = text(t(R.string.studio_pack_head), 13, TEXT, true);
    head.setPadding(0, dp(10), 0, 0);
    content.addView(head);
    java.util.List<String> packs = new java.util.ArrayList<>();
    for (StudioFiles.Item p : files.list("mods")) if (p.dir) packs.add(p.name);
    Button fresh = card(t(R.string.studio_pack_new), t(R.string.studio_pack_new_note));
    fresh.setOnClickListener(v -> packNew(path));
    content.addView(fresh, item());
    if (!now.isEmpty() && getSharedPreferences("studio", MODE_PRIVATE).getStringSet("packs", new java.util.HashSet<>()).contains(now)) {
      Button zip = card(t(R.string.studio_pack_zip), now + ".zip");
      zip.setOnClickListener(v -> {
        zipOf = now;
        android.content.Intent i = new android.content.Intent(android.content.Intent.ACTION_CREATE_DOCUMENT);
        i.addCategory(android.content.Intent.CATEGORY_OPENABLE);
        i.setType("application/zip");
        i.putExtra(android.content.Intent.EXTRA_TITLE, now + ".zip");
        try { startActivityForResult(i, SAVE_PACK_ZIP); } catch (Exception e) { toast(t(R.string.studio_no_picker, e.getMessage())); }
      });
      content.addView(zip, item());
    }
    if (packs.isEmpty()) return;
    content.addView(note(now.isEmpty() ? t(R.string.studio_pack_pick) : t(R.string.studio_pack_detail, now, viewFile)));
    LinearLayout ps = row();
    Button off = pill(t(R.string.studio_pack_none), now.isEmpty());
    off.setOnClickListener(v -> { setEditPack(path, ""); showTab(3); });
    ps.addView(off, chip());
    for (String p : packs) {
      Button b = pill(p, p.equals(now));
      b.setOnClickListener(v -> {
        setEditPack(path, p);
        packSave(false);
        showTab(3);
      });
      ps.addView(b, chip());
    }
    content.addView(wrap(ps));
  }

  // a picture of the phone in the chosen picture's place (at most 1024 on its longer side)
  private void paintPicked(android.net.Uri u) {
    try {
      android.graphics.BitmapFactory.Options o = new android.graphics.BitmapFactory.Options();
      o.inJustDecodeBounds = true;
      try (java.io.InputStream in = getContentResolver().openInputStream(u)) {
        android.graphics.BitmapFactory.decodeStream(in, null, o);
      }
      int sample = 1;
      while (Math.max(o.outWidth, o.outHeight) / sample > 1024) sample *= 2;
      android.graphics.BitmapFactory.Options o2 = new android.graphics.BitmapFactory.Options();
      o2.inSampleSize = sample;
      o2.inPreferredConfig = android.graphics.Bitmap.Config.ARGB_8888;
      android.graphics.Bitmap b;
      try (java.io.InputStream in = getContentResolver().openInputStream(u)) {
        b = android.graphics.BitmapFactory.decodeStream(in, null, o2);
      }
      if (b == null) {
        toast(t(R.string.studio_not_a_picture));
        return;
      }
      int[] px = new int[b.getWidth() * b.getHeight()];
      b.getPixels(px, 0, b.getWidth(), 0, 0, b.getWidth(), b.getHeight());
      StudioBridge.paintReplace(paintTpl, paintImage, px, b.getWidth(), b.getHeight());
      showTab(3);
    } catch (Exception e) {
      toast(t(R.string.studio_cannot_read, e.getMessage()));
    }
  }


  // ---- Edit › Model › Pieces and layers (DevJunior, 10.12.2026: "cambiar y editar partes … ponerle la camisa de Leon
  // … y aparte ponerle la chaqueta"; "un sistema de capas para saber qué va abajo de qué … sliders para modificar los
  // tamaños … en tiempo real … muy fácil de usar … en español"): the outfit's parts as layers (top over bottom, each
  // taken off or fitted under the ones above), the size sliders shown live on the model, sleeves cut, a piece of another
  // outfit put on; each change written into the outfit's file and shown at once, Undo takes it back
  private void showPieceEdit() {
    content.addView(note(t(R.string.studio_pc_intro)));
    if (!modelLoaded) {
      content.addView(note(t(R.string.studio_open_first)));
      return;
    }
    final String path = StudioBridge.archivePath();
    if (pieceWorkPath != null && !pieceWorkPath.equals(path) && new java.io.File(pieceWorkPath).exists()) {
      Button back = card(t(R.string.studio_back_to, pieceWorkName), t(R.string.studio_back_detail));
      back.setOnClickListener(v -> {
        viewFile = pieceWorkName;
        paintReopen(pieceWorkPath);
      });
      content.addView(back, item());
    }
    if (!paintWritable(path)) {
      Button copy = card(t(R.string.studio_copy_title, viewFile), t(R.string.studio_copy_detail));
      copy.setOnClickListener(v -> paintCopy());
      content.addView(copy, item());
      return;
    }
    pieceWorkPath = path;
    pieceWorkName = viewFile;
    outfitBar(path);
    packRow(path);

    // the parts on the view, by "model:colour"
    final java.util.LinkedHashMap<String, String[]> byKey = new java.util.LinkedHashMap<>();
    for (String line : StudioBridge.pieceParts()) {
      String[] f = line.split("\t", -1);
      if (f.length >= 5) byKey.put(f[0] + ":" + f[3], f);
    }
    layersSync(path, byKey);
    final String[] picked = byKey.get(layerPick);
    StudioBridge.highlightPart(picked == null ? -1 : Integer.parseInt(picked[0]),
        picked == null ? -1 : Integer.parseInt(picked[3]));
    if (pickLabel != null) {
      int[] modeNames = {0, R.string.studio_gizmo_move, R.string.studio_gizmo_turn, R.string.studio_gizmo_size};
      pickLabel.setText(picked == null ? t(R.string.studio_view_tap)
          : "▶ " + partName(picked)
              + (pieceGizmoMode > 0 ? " · " + t(modeNames[pieceGizmoMode]) : ""));
    }

    // ---- the picked part (DevJunior, 11.12.2026: "es difícil de usar": a part picked by a tap on the model, all its
    // actions in one place)
    if (picked == null) {
      pieceSection(t(R.string.studio_pick_title));
      content.addView(note(t(R.string.studio_pick_none)));
    } else {
      final int entry = Integer.parseInt(picked[0]), tpl = Integer.parseInt(picked[2]);
      final int colour = Integer.parseInt(picked[3]);
      final String name = partName(picked);
      final int level = layerLevel.containsKey(layerPick) ? layerLevel.get(layerPick) : 0;
      layerOpen.add(level);  // its layer shows its parts
      pieceSection(t(R.string.studio_pick_title));
      LinearLayout head = row();
      android.widget.ImageView thumb = new android.widget.ImageView(this);
      thumb.setImageBitmap(paintBitmap(tpl, colour, 96));
      head.addView(thumb, new LinearLayout.LayoutParams(dp(52), dp(52)));
      TextView ht = text("  " + name + "\n  " + (level == 0 ? t(R.string.studio_layer_out_short)
          : t(R.string.studio_layer_level, level)), 14, ACCENT, true);
      head.addView(ht, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
      Button drop = pill(t(R.string.studio_pick_drop), false);
      drop.setOnClickListener(v -> selectPart(""));
      head.addView(drop, chip());
      content.addView(head, item());

      // where it lies among the layers, or off the outfit
      LinearLayout acts = row();
      final int top = layerTop();
      final boolean alone = layerKeys(level).size() == 1;
      if (level > 0) {
        Button up = pill(t(R.string.studio_layer_up), false), down = pill(t(R.string.studio_layer_down), false);
        up.setEnabled(!(level == top && alone));
        down.setEnabled(!(level == 1 && alone));
        up.setOnClickListener(v -> { layerMove(layerPick, true); showTab(3); });
        down.setOnClickListener(v -> { layerMove(layerPick, false); showTab(3); });
        acts.addView(up, chip());
        acts.addView(down, chip());
        Button out = pill(t(R.string.studio_layer_leave), false);
        out.setOnClickListener(v -> { layerLevel.put(layerPick, 0); layersNormalize(); showTab(3); });
        acts.addView(out, chip());
      } else {
        Button in = pill(t(R.string.studio_layer_in), false);
        in.setOnClickListener(v -> { layerLevel.put(layerPick, 1); layersNormalize(); showTab(3); });
        acts.addView(in, chip());
      }
      Button off = pill(t(R.string.studio_take_off), false);
      off.setOnClickListener(v -> pieceChange(o -> StudioBridge.pieceRemove(entry, tpl, new int[] {colour}, o),
          t(R.string.studio_taken_off, name), null));
      acts.addView(off, chip());
      // (DevJunior, 01.01.2027: "tratar cada cosa del cuerpo como partes independientes")
      Button split = pill(t(R.string.studio_split), false);
      split.setOnClickListener(v -> {
        final String[] said = {""};
        pieceChange(o -> {
          said[0] = StudioBridge.pieceSplit(entry, colour, tpl, o);
          return "one-piece".equals(said[0]) ? t(R.string.studio_split_one) : said[0];
        }, t(R.string.studio_split_done), null);
      });
      acts.addView(split, chip());
      HorizontalScrollView as = new HorizontalScrollView(this);
      as.addView(acts);
      content.addView(as);

      // move, turn, size on the model, and its thickness (DevJunior, 11.12.2026: "los circulitos … tamaño, rotación y
      // posición")
      TextView gh = text(t(R.string.studio_gizmo), 13, TEXT, true);
      gh.setPadding(0, dp(8), 0, 0);
      content.addView(gh);
      LinearLayout gz = row();
      int[] gizmoNames = {R.string.studio_gizmo_off, R.string.studio_gizmo_move, R.string.studio_gizmo_turn,
          R.string.studio_gizmo_size};
      for (int m = 0; m < 4; m++) {
        final int mode = m;
        Button b = pill(t(gizmoNames[m]), pieceGizmoMode == m);
        b.setOnClickListener(v -> { pieceGizmoMode = mode; showTab(3); });
        gz.addView(b, chip());
      }
      HorizontalScrollView gs = new HorizontalScrollView(this);
      gs.addView(gz);
      content.addView(gs);
      if (pieceGizmoMode > 0) content.addView(note(t(R.string.studio_gizmo_note)));
      placeInfo = note("");
      content.addView(placeInfo);
      placeShow();
      content.addView(slider(t(R.string.studio_thickness), " mm", -10, 30, 1, pThick, x -> { pThick = x; shapeLive(); }));
      // (DevJunior, 11.12.2026: "una puntita en el pecho … puntiaguda"; "el pantalón se hacía arriba")
      content.addView(slider(t(R.string.studio_smooth), "", 0, 10, 1, pSmooth, x -> { pSmooth = x; shapeLive(); }));
      content.addView(slider(t(R.string.studio_length), " mm", -40, 100, 1, pLength, x -> { pLength = x; shapeLive(); }));
      LinearLayout pr = row();
      Button apply = pill(t(R.string.studio_apply_piece), piecePending());
      apply.setOnClickListener(v -> {
        if (!piecePending()) { toast(t(R.string.studio_nothing_to_apply)); return; }
        final float[] vals = pieceValues();
        pieceChange(o -> StudioBridge.pieceShape(new int[] {entry}, vals, new int[] {colour}, o),
            t(R.string.studio_shape_applied), this::pieceReset);
      });
      Button undoP = pill(t(R.string.studio_piece_reset), false);
      undoP.setOnClickListener(v -> { pieceReset(); showTab(3); });
      pr.addView(apply, chip());
      pr.addView(undoP, chip());
      content.addView(pr);

      // cut it: the sleeves, or all but the neck (DevJunior: "Recortar mangas", "conservar el cuello del cuerpo")
      TextView ch = text(t(R.string.studio_cut), 13, TEXT, true);
      ch.setPadding(0, dp(8), 0, 0);
      content.addView(ch);
      content.addView(slider(t(R.string.studio_cut_at), " %", 0, 200, 5, cutFrom, x -> cutFrom = x));
      Button cutGo = pill(t(R.string.studio_cut_go), false);
      cutGo.setOnClickListener(v -> {
        final float from = cutFrom / 100f;
        pieceChange(o -> StudioBridge.pieceCut(entry, new int[] {colour}, from, o),
            t(R.string.studio_cut_done, name, Math.round(cutFrom)), null);
      });
      content.addView(cutGo, item());
      // (DevJunior, 02.01.2027: "reducir o borrar los pies") the legs: cut from a height down, or the feet smaller, so
      // they stay inside the boots
      content.addView(slider(t(R.string.studio_legs_at), " %", 0, 200, 5, legsFrom, x -> legsFrom = x));
      LinearLayout lg = row();
      Button legsGo = pill(t(R.string.studio_legs_go), false), feetOff = pill(t(R.string.studio_feet_off), false);
      legsGo.setOnClickListener(v -> {
        final float from = legsFrom / 100f;
        pieceChange(o -> StudioBridge.pieceLegs(entry, new int[] {colour}, from, 1, o),
            t(R.string.studio_legs_done, name, Math.round(legsFrom)), null);
      });
      feetOff.setOnClickListener(v -> pieceChange(o -> StudioBridge.pieceLegs(entry, new int[] {colour}, 2, 1, o),
          t(R.string.studio_feet_gone, name), null));
      lg.addView(feetOff, chip());
      lg.addView(legsGo, chip());
      content.addView(wrap(lg));
      content.addView(slider(t(R.string.studio_feet_size), " %", 40, 95, 5, feetSize, x -> feetSize = x));
      Button feetGo = pill(t(R.string.studio_feet_go), false);
      feetGo.setOnClickListener(v -> {
        final float size = feetSize / 100f;
        pieceChange(o -> StudioBridge.pieceLegs(entry, new int[] {colour}, 2, size, o),
            t(R.string.studio_feet_done, name, Math.round(feetSize)), null);
      });
      content.addView(feetGo, item());
      content.addView(note(t(R.string.studio_legs_note)));
      content.addView(slider(t(R.string.studio_neck_from), " %", 0, 200, 5, neckFrom, x -> neckFrom = x));
      Button neckGo = pill(t(R.string.studio_neck_go), false);
      neckGo.setOnClickListener(v -> {
        final float from = neckFrom / 100f;
        pieceChange(o -> StudioBridge.pieceNeck(entry, new int[] {colour}, from, o),
            t(R.string.studio_neck_done, name), null);
      });
      content.addView(neckGo, item());
      content.addView(note(t(R.string.studio_cut_note)));

      // (DevJunior, 11.12.2026: "voy a ocupar la playera", a new piece) a T-shirt with a V neck made from this piece
      TextView th = text(t(R.string.studio_tshirt), 13, TEXT, true);
      th.setPadding(0, dp(8), 0, 0);
      content.addView(th);
      content.addView(note(t(R.string.studio_tshirt_note)));
      content.addView(slider(t(R.string.studio_tshirt_v), " mm", 0, 160, 5, vDepth, x -> vDepth = x));
      // (DevJunior, 11.12.2026: "te paso el cuello original") the neck and the V: plain skin colour, or the body's own
      // skin from the outfit opened below to take pieces from (one part of it picked there)
      final String skinKey = sourcePicked.size() == 1 ? sourcePicked.iterator().next() : "";
      LinearLayout sk = row();
      Button plain = pill(t(R.string.studio_tshirt_skin_plain), !teeOwnSkin || skinKey.isEmpty());
      plain.setOnClickListener(v -> { teeOwnSkin = false; showTab(3); });
      Button own = pill(skinKey.isEmpty() ? t(R.string.studio_tshirt_skin_pick)
          : t(R.string.studio_tshirt_skin_own, sourceName, skinKey.split(":")[2]), teeOwnSkin && !skinKey.isEmpty());
      own.setAllCaps(false);
      own.setEnabled(!skinKey.isEmpty());
      own.setOnClickListener(v -> { teeOwnSkin = true; showTab(3); });
      sk.addView(plain, chip());
      sk.addView(own, chip());
      HorizontalScrollView sks = new HorizontalScrollView(this);
      sks.addView(sk);
      content.addView(sks);
      Button tee = pill(t(R.string.studio_tshirt_go), false);
      tee.setOnClickListener(v -> {
        final float depth = vDepth;
        int se = -1, st = -1, sc = -1;
        if (teeOwnSkin && !skinKey.isEmpty()) {
          String[] k = skinKey.split(":");
          se = Integer.parseInt(k[0]);
          st = Integer.parseInt(k[1]);
          sc = Integer.parseInt(k[2]);
        }
        final int fse = se, fst = st, fsc = sc;
        pieceChange(o -> StudioBridge.tshirtMake(entry, colour, tpl, entry, tpl, depth, fse, fst, fsc, o),
            t(R.string.studio_tshirt_done), null);
      });
      content.addView(tee, item());
    }

    // ---- the layers (DevJunior, 11.12.2026: "las capas … como capas deslizantes", a picture editor's layers): one row
    // a garment, top over bottom; drag ≡ to put it higher or lower, the eye hides it on the view, a tap opens its parts
    pieceSection(t(R.string.studio_layers));
    layersHead = content.getChildAt(content.getChildCount() - 1);
    content.addView(note(t(R.string.studio_layers_note)));
    if (byKey.isEmpty()) content.addView(note(t(R.string.studio_no_parts)));
    final int topLevel = layerTop();
    for (int level = topLevel; level >= 0; level--) {
      final List<String> keys = layerKeys(level);
      if (keys.isEmpty()) continue;
      final int lv = level;
      // the layer's name: its places (Body, Outfit …) as the pieces call them
      java.util.LinkedHashSet<String> places = new java.util.LinkedHashSet<>();
      for (String k : keys) places.add(slotName(byKey.get(k)[1]));
      boolean allHidden = true, hasPick = false;
      for (String k : keys) {
        allHidden &= partHidden.contains(k);
        hasPick |= k.equals(layerPick);
      }
      final boolean shut = allHidden;
      LinearLayout r = row();
      r.setGravity(Gravity.CENTER_VERTICAL);
      r.setPadding(dp(4), dp(4), dp(4), dp(4));
      GradientDrawable bg = new GradientDrawable();
      bg.setColor(hasPick ? 0xFF3A3326 : 0xFF23272E);
      bg.setCornerRadius(dp(8));
      r.setBackground(bg);
      TextView handle = text(lv > 0 ? "≡" : " ", 22, lv > 0 ? TEXT : DIM, true);
      handle.setPadding(dp(6), 0, dp(10), 0);
      r.addView(handle);
      Button eye = pill(shut ? "–" : "👁", !shut);
      eye.setOnClickListener(v -> {
        for (String k : keys) {
          if (shut) partHidden.remove(k);
          else partHidden.add(k);
        }
        showTab(3);
      });
      r.addView(eye, chip());
      android.widget.ImageView thumb = new android.widget.ImageView(this);
      String[] first = byKey.get(keys.get(0));
      thumb.setImageBitmap(paintBitmap(Integer.parseInt(first[2]), Integer.parseInt(first[3]), 96));
      LinearLayout.LayoutParams tl = new LinearLayout.LayoutParams(dp(40), dp(40));
      tl.setMargins(dp(6), 0, dp(8), 0);
      r.addView(thumb, tl);
      final boolean open = layerOpen.contains(lv);
      TextView name = text((lv == 0 ? t(R.string.studio_layer_out) : t(R.string.studio_layer_level, lv)
          + (lv == topLevel && topLevel > 1 ? t(R.string.studio_layer_top) : lv == 1 && topLevel > 1
              ? t(R.string.studio_layer_bottom) : "") + " · " + android.text.TextUtils.join(", ", places)) + "\n" + t(R.string.studio_layer_count, keys.size())
          + (open ? "  ▾" : "  ▸"), 13, shut ? DIM : TEXT, lv > 0);
      r.addView(name, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
      r.setOnClickListener(v -> {
        if (!layerOpen.remove(lv)) layerOpen.add(lv);
        showTab(3);
      });
      content.addView(r, item());
      if (lv > 0) {
        layerRows.add(new LayerRow(r, lv));
        handleDrag(handle, r, () -> {
          Taken k = new Taken();
          k.mine = k.layer = true;
          k.keys.addAll(keys);
          return k;
        });
      }
      if (!open) continue;
      for (final String key : keys) {
        final String[] f = byKey.get(key);
        final int n = Integer.parseInt(f[4]);
        final boolean hid = partHidden.contains(key);
        LinearLayout pr = row();
        pr.setGravity(Gravity.CENTER_VERTICAL);
        pr.setPadding(dp(34), 0, 0, 0);
        Button pe = pill(hid ? "–" : "👁", !hid);
        pe.setOnClickListener(v -> {
          if (!partHidden.remove(key)) partHidden.add(key);
          showTab(3);
        });
        pr.addView(pe, chip());
        android.widget.ImageView pt = new android.widget.ImageView(this);
        pt.setImageBitmap(paintBitmap(Integer.parseInt(f[2]), Integer.parseInt(f[3]), 96));
        LinearLayout.LayoutParams pl = new LinearLayout.LayoutParams(dp(32), dp(32));
        pl.setMargins(dp(6), 0, dp(6), 0);
        pr.addView(pt, pl);
        Button b = pill(partName(f) + " · "
            + t(n == 1 ? R.string.studio_layer_parts_one : R.string.studio_layer_parts, n), key.equals(layerPick));
        b.setAllCaps(false);
        b.setOnClickListener(v -> selectPart(key.equals(layerPick) ? "" : key));
        b.setOnLongClickListener(v -> {  // to another layer, or out to the other set: off the outfit
          Taken k = new Taken();
          k.mine = true;
          k.keys.add(key);
          return dragStart(pr, k);
        });
        pr.addView(b, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        content.addView(pr, item());
      }
    }
    StudioBridge.partsHidden(partHidden.toArray(new String[0]));
    if (topLevel >= 2) {
      // (DevJunior, 11.12.2026: "que las partes se pudieran autoajustar a los tamaños de las partes que están por debajo")
      LinearLayout how = row();
      Button grow = pill(t(R.string.studio_layers_grow), layerGrow), under = pill(t(R.string.studio_layers_under), !layerGrow);
      grow.setOnClickListener(v -> { layerGrow = true; showTab(3); });
      under.setOnClickListener(v -> { layerGrow = false; showTab(3); });
      how.addView(grow, chip());
      how.addView(under, chip());
      HorizontalScrollView hs = new HorizontalScrollView(this);
      hs.addView(how);
      content.addView(hs);
      content.addView(slider(t(R.string.studio_layer_gap), " mm", 1, 20, 1, layerGap, x -> layerGap = x));
      Button fit = card(t(R.string.studio_layers_fit), t(layerGrow ? R.string.studio_layers_fit_grow
          : R.string.studio_layers_fit_under, topLevel));
      fit.setOnClickListener(v -> {
        List<String> send = new ArrayList<>();
        for (java.util.Map.Entry<String, Integer> en : layerLevel.entrySet())
          if (en.getValue() > 0) send.add(en.getValue() + ":" + en.getKey());
        final String[] arr = send.toArray(new String[0]);
        final boolean g = layerGrow;
        final float gap = layerGap;
        pieceChange(o -> StudioBridge.layersApply(arr, g, gap, 90, o), t(R.string.studio_layers_fitted), null);
      });
      content.addView(fit, item());
    }

    // ---- the whole body's shape
    pieceSection(t(R.string.studio_shape));
    content.addView(note(t(R.string.studio_shape_note)));
    content.addView(slider(t(R.string.studio_upper_arms), " %", 70, 160, 1, shArms * 100, x -> { shArms = x / 100f; shapeLive(); }));
    content.addView(slider(t(R.string.studio_forearms), " %", 70, 160, 1, shForearms * 100, x -> { shForearms = x / 100f; shapeLive(); }));
    content.addView(slider(t(R.string.studio_shoulders_up), " mm", -30, 40, 1, shShoulders, x -> { shShoulders = x; shapeLive(); }));
    content.addView(slider(t(R.string.studio_shoulders_wide), " mm", -30, 40, 1, shWidth, x -> { shWidth = x; shapeLive(); }));
    content.addView(slider(t(R.string.studio_chest), " %", 80, 140, 1, shChest * 100, x -> { shChest = x / 100f; shapeLive(); }));
    content.addView(slider(t(R.string.studio_pecs), " %", 80, 140, 1, shPecs * 100, x -> { shPecs = x / 100f; shapeLive(); }));
    content.addView(slider(t(R.string.studio_waist), " %", 70, 130, 1, shWaist * 100, x -> { shWaist = x / 100f; shapeLive(); }));
    content.addView(slider(t(R.string.studio_hips), " %", 80, 130, 1, shHips * 100, x -> { shHips = x / 100f; shapeLive(); }));
    content.addView(slider(t(R.string.studio_glutes), " %", 80, 140, 1, shGlutes * 100, x -> { shGlutes = x / 100f; shapeLive(); }));
    content.addView(slider(t(R.string.studio_legs), " %", 80, 140, 1, shLegs * 100, x -> { shLegs = x / 100f; shapeLive(); }));
    content.addView(slider(t(R.string.studio_calves), " %", 80, 140, 1, shCalves * 100, x -> { shCalves = x / 100f; shapeLive(); }));
    LinearLayout shRow = row();
    Button shApply = pill(t(R.string.studio_apply), true);
    shApply.setOnClickListener(v -> {
      final int[] models = shapeModels();
      if (models.length == 0) { toast(t(R.string.studio_shape_none)); return; }
      final float[] vals = shapeValues();
      pieceChange(out -> StudioBridge.pieceShape(models, vals, null, out), t(R.string.studio_shape_applied),
          this::shapeReset);
    });
    Button shReset = pill(t(R.string.studio_sliders_back), false);
    shReset.setOnClickListener(v -> { shapeReset(); showTab(3); });
    shRow.addView(shApply, chip());
    shRow.addView(shReset, chip());
    content.addView(shRow);
    shapeLive();

    // (DevJunior, 01.01.2027: "ponle en la opción de cabeza … que pueda tomar cabeza de otros modelos instalados que yo
    // quiera") another model's head, face and hair in place of this outfit's
    if (viewFile.toLowerCase(Locale.ROOT).startsWith("pl")) {
      pieceSection(t(R.string.studio_head_title));
      content.addView(note(t(R.string.studio_head_note)));
      sourcePill();
      if (donorOpen()) {
        Button put = card(t(R.string.studio_head_go), donorName());
        put.setOnClickListener(v -> headPut());
        content.addView(put, item());
      }
    }

    if (viewFile.toLowerCase(Locale.ROOT).startsWith("pl")) {
      pieceSection(t(R.string.studio_weights_title));
      content.addView(note(t(R.string.studio_weights_note)));
      Button legs = card(t(R.string.studio_weights_go), t(R.string.studio_weights_detail));
      legs.setOnClickListener(v -> pieceChangeSlow(StudioBridge::legWeights, t(R.string.studio_weights_done), null));
      content.addView(legs, item());
    }
    alsoSection(path);

    // 4 · a piece of another outfit put on
    pieceSection(t(R.string.studio_put));
    sourcePill();
    // (DevJunior, 11.12.2026: "me falta el accesorio de las balas") pieces the Studio makes
    TextView acc = text(t(R.string.studio_bullets), 13, TEXT, true);
    acc.setPadding(0, dp(8), 0, 0);
    content.addView(acc);
    content.addView(note(t(R.string.studio_bullets_note)));
    content.addView(slider(t(R.string.studio_bullets_count), "", 3, 20, 1, bulletCount, x -> bulletCount = x));
    content.addView(slider(t(R.string.studio_bullets_spacing), " mm", 8, 24, 1, bulletSpacing, x -> bulletSpacing = x));
    content.addView(slider(t(R.string.studio_bullets_height), " mm", -80, 120, 1, bulletHeight, x -> bulletHeight = x));
    content.addView(slider(t(R.string.studio_bullets_size), " %", 60, 200, 5, bulletSize, x -> bulletSize = x));
    Button bulletsGo = pill(t(R.string.studio_bullets_go), false);
    bulletsGo.setOnClickListener(v -> {
      int into = -1, intoTpl = -1;
      for (String line : StudioBridge.pieceSlots()) {
        String[] f = line.split("\t", -1);
        if (f.length < 3) continue;
        boolean outfit = f[1].equalsIgnoreCase("Outfit");
        if (into < 0 || outfit) {
          into = Integer.parseInt(f[0]);
          intoTpl = Integer.parseInt(f[2]);
        }
        if (outfit) break;
      }
      if (into < 0 || intoTpl < 0) { toast(t(R.string.studio_put_no_palette)); return; }
      final int e = into, et = intoTpl, n = Math.round(bulletCount);
      final float sp = bulletSpacing, h = bulletHeight, sz = bulletSize / 100f;
      pieceChange(o -> StudioBridge.accessoryBullets(e, et, n, sp, h, sz, o), t(R.string.studio_bullets_done, n), null);
    });
    content.addView(bulletsGo, item());
    // (DevJunior, 11.12.2026: "no me deja quitar las manos que traen y modificarlas por otras") Leon's eight hands apart
    // from the body (open, fist, on the weapon ...): all of them at once, from the source or away
    if (isLeonOutfit()) {
      pieceSection(t(R.string.studio_hands_title));
      content.addView(note(t(R.string.studio_hands_note)));
      LinearLayout hr = row();
      if (sourceParts.length > 0) {
        Button take = pill(t(R.string.studio_hands_take, sourceName), false);
        take.setAllCaps(false);
        take.setOnClickListener(v -> pieceChange(StudioBridge::handsTake, t(R.string.studio_hands_taken, sourceName), null));
        hr.addView(take, chip());
      }
      Button cut = pill(t(R.string.studio_hands_cut), false);
      cut.setAllCaps(false);
      cut.setOnClickListener(v -> pieceChange(StudioBridge::handsCut, t(R.string.studio_hands_cut_done), null));
      hr.addView(cut, chip());
      Button away = pill(t(R.string.studio_hands_hide), false);
      away.setAllCaps(false);
      away.setOnClickListener(v -> pieceChange(StudioBridge::handsHide, t(R.string.studio_hands_hidden), null));
      hr.addView(away, chip());
      HorizontalScrollView hs = new HorizontalScrollView(this);
      hs.addView(hr);
      content.addView(hs);
    }
    content.addView(note(t(donorOpen() ? R.string.studio_two_note : R.string.studio_put_pick_source)));
  }

  // the shown archive is one of Leon's (pl00, pl08, pl09, pl10: eight hands at entries 14..21)
  private boolean isLeonOutfit() {
    String n = new java.io.File(StudioBridge.archivePath()).getName().toLowerCase(java.util.Locale.ROOT);
    for (String pl : GTA_ON) if (n.startsWith(pl) || n.contains(pl + ".")) return true;
    return false;
  }

  // the game's weapons go by their names; the plain words in the phone's language
  private String weaponWord(String name) {
    switch (name) {
      case "Handgun": return t(R.string.studio_wn_handgun);
      case "Shotgun": return t(R.string.studio_wn_shotgun);
      case "Rifle": return t(R.string.studio_wn_rifle);
      case "Semi-auto rifle": return t(R.string.studio_wn_semi);
      case "Riot gun": return t(R.string.studio_wn_riot);
      case "Red9 set": return t(R.string.studio_wn_red9);
      default: return name;
    }
  }

  private String t(int id, Object... args) { return args.length == 0 ? getString(id) : getString(id, args); }

  private void pieceSection(String title) {
    TextView h = text(title, 14, TEXT, true);
    h.setPadding(0, dp(14), 0, 0);
    content.addView(h);
  }

  // a part's name in the lists (pieceParts' fields): what it covers when the bones tell (studio_pieces PartPlaces:
  // "Ropa · pies · textura 21"), else only its place among the outfit's models
  private String partName(String[] f) {
    int[] places = {0, 0, 0, R.string.studio_place_torso, R.string.studio_place_arms, R.string.studio_place_hips,
        R.string.studio_place_legs, R.string.studio_place_feet};
    int at = 0;
    try { at = f.length > 6 ? Integer.parseInt(f[6]) : 0; } catch (NumberFormatException e) { at = 0; }
    String slot = slotName(f[1]);
    if (at > 0 && at < places.length && places[at] != 0) slot += " · " + t(places[at]);
    return t(R.string.studio_layer_item, slot, Integer.parseInt(f[3]));
  }

  // the outfit's places (GameParts' names) in the phone's language
  private String slotName(String s) {
    switch (s) {
      case "Body": return t(R.string.studio_slot_body);
      case "Outfit": return t(R.string.studio_slot_outfit);
      case "Outfit 2": return t(R.string.studio_slot_outfit_n, 2);
      case "Outfit 3": return t(R.string.studio_slot_outfit_n, 3);
      case "Costume": return t(R.string.studio_slot_costume);
      case "Face": return t(R.string.studio_slot_face);
      case "Head": return t(R.string.studio_slot_head);
      case "Hair": return t(R.string.studio_slot_hair);
      case "Right hand": return t(R.string.studio_slot_right_hand);
      case "Left hand": return t(R.string.studio_slot_left_hand);
      default:
        if (s.startsWith("Model #")) return t(R.string.studio_slot_model, s.substring(7));
        if (s.startsWith("#")) return t(R.string.studio_slot_model, s.substring(1));
        return s;
    }
  }

  // the first level of a part: the body at the bottom, the outfits over it, the costume on top; the head and the
  // hands (by their bones) left out of the layers
  private static int layerFirst(String place, String region) {
    if ("1".equals(region) || "2".equals(region)) return 0;
    switch (place) {
      case "Body": return 1;
      case "Outfit": case "Outfit 2": case "Outfit 3": return 2;
      case "Costume": return 3;
      default: return 0;
    }
  }

  private int layerTop() {
    int top = 0;
    for (int l : layerLevel.values()) top = Math.max(top, l);
    return top;
  }

  private List<String> layerKeys(int level) {
    List<String> out = new ArrayList<>();
    for (java.util.Map.Entry<String, Integer> e : layerLevel.entrySet()) if (e.getValue() == level) out.add(e.getKey());
    return out;
  }

  // the levels in use numbered 1, 2, 3 … from the bottom (0 stays: left out)
  private void layersNormalize() {
    java.util.TreeSet<Integer> used = new java.util.TreeSet<>();
    for (int l : layerLevel.values()) if (l > 0) used.add(l);
    java.util.Map<Integer, Integer> to = new java.util.HashMap<>();
    int n = 0;
    for (int l : used) to.put(l, ++n);
    for (java.util.Map.Entry<String, Integer> e : layerLevel.entrySet()) if (e.getValue() > 0) e.setValue(to.get(e.getValue()));
  }

  // a part one level up or down; past the top or the bottom it gets a level of its own
  private void layerMove(String key, boolean up) {
    int l = layerLevel.get(key);
    if (up) {
      layerLevel.put(key, l + 1);
    } else if (l > 1) {
      layerLevel.put(key, l - 1);
    } else {  // under the lowest: everything else one up
      for (java.util.Map.Entry<String, Integer> e : layerLevel.entrySet())
        if (e.getValue() > 0 && !e.getKey().equals(key)) e.setValue(e.getValue() + 1);
    }
    layersNormalize();
  }

  // the layers kept while the outfit changes: parts gone are dropped, a piece put on goes on top
  private void layersSync(String path, java.util.Map<String, String[]> byKey) {
    if (!path.equals(layerOrderOf)) {
      layerLevel.clear();
      partHidden.clear();
      layerOpen.clear();
      layerOrderOf = path;
      layerPick = "";
      pieceGizmoMode = 0;
      placeReset();
    }
    boolean first = layerLevel.isEmpty();
    layerLevel.keySet().retainAll(byKey.keySet());
    partHidden.retainAll(byKey.keySet());
    int top = layerTop();
    boolean placed = false;
    boolean made = false;  // the place for what was dropped: one layer, however many parts
    for (java.util.Map.Entry<String, String[]> e : byKey.entrySet()) {
      if (layerLevel.containsKey(e.getKey())) continue;
      String[] f = e.getValue();
      String region = f.length > 5 ? f[5] : "0";
      int level = layerFirst(f[1], region);
      if (!first && level > 0) {
        if (dropLevel < 0) {
          level = top + 1;
        } else {
          if (dropNew && !made)
            for (java.util.Map.Entry<String, Integer> l : layerLevel.entrySet()) if (l.getValue() > dropLevel) l.setValue(l.getValue() + 1);
          made = true;
          level = dropNew ? dropLevel + 1 : Math.max(1, dropLevel);
        }
      }
      layerLevel.put(e.getKey(), level);
      placed = true;
    }
    if (placed) dropLevel = -1;
    layersNormalize();
    if (!byKey.containsKey(layerPick)) layerPick = "";
    if (!byKey.containsKey(cutPick)) cutPick = "";
    if (layerPick.isEmpty()) {
      shapeWhole = true;
      pieceGizmoMode = 0;
    }
  }

  // the models the body's sliders change: the outfit's body, outfits and costume
  private int[] shapeModels() {
    java.util.LinkedHashSet<Integer> ms = new java.util.LinkedHashSet<>();
    for (String line : StudioBridge.pieceParts()) {
      String[] f = line.split("\t", -1);
      if (f.length < 2) continue;
      String n = f[1].toLowerCase(Locale.ROOT);
      if (n.equals("body") || n.startsWith("outfit") || n.equals("costume")) ms.add(Integer.parseInt(f[0]));
    }
    int[] out = new int[ms.size()];
    int k = 0;
    for (int m : ms) out[k++] = m;
    return out;
  }

  // the body's sliders (studio_pieces Shape: 8 values, the placement: none, then hips and calves)
  private float[] shapeValues() {
    return new float[] {shArms, shForearms, shShoulders, shWidth, shChest, shWaist, shLegs, 0,
        0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, shHips, shCalves, shPecs, shGlutes};
  }

  // the picked part's change: its thickness and the gizmo's placement
  private float[] pieceValues() {
    float[] v = {1, 1, 0, 0, 1, 1, 1, pThick, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 0, 1, pSmooth, pLength};
    System.arraycopy(pMove, 0, v, 8, 3);
    System.arraycopy(pSize, 0, v, 11, 3);
    System.arraycopy(pTurn, 0, v, 14, 9);
    return v;
  }

  private boolean piecePending() {
    return pThick != 0 || pSmooth != 0 || pLength != 0 || pMove[0] != 0 || pMove[1] != 0 || pMove[2] != 0 || pSize[0] != 1 || pSize[1] != 1
        || pSize[2] != 1 || !java.util.Arrays.equals(pTurn, new float[] {1, 0, 0, 0, 1, 0, 0, 0, 1});
  }

  private void pieceReset() {
    pThick = 0;
    pSmooth = 0;
    pLength = 0;
    pMove = new float[] {0, 0, 0};
    pSize = new float[] {1, 1, 1};
    pTurn = new float[] {1, 0, 0, 0, 1, 0, 0, 0, 1};
  }

  private void placeReset() { pieceReset(); }

  private void shapeReset() {
    shArms = shForearms = shChest = shWaist = shLegs = shHips = shCalves = shPecs = shGlutes = 1;
    shShoulders = shWidth = shThick = 0;
  }

  // a part picked (from the list or by a tap on the model; "" none): what was not applied to the last one is dropped
  private void selectPart(String key) {
    if (!key.equals(layerPick) && piecePending()) {
      pieceReset();
      toast(t(R.string.studio_pending_dropped));
    }
    layerPick = key;
    if (key.isEmpty()) pieceGizmoMode = 0;
    showTab(3);
    if (panelScroll != null) panelScroll.post(() -> panelScroll.smoothScrollTo(0, 0));
  }

  // the placement in words under the gizmo's buttons
  private void placeShow() {
    if (placeInfo == null) return;
    // the turn as angles about x, y, z (the matrix's own, for reading only)
    double ry = Math.asin(Math.max(-1, Math.min(1, pTurn[2])));
    double rx = Math.atan2(-pTurn[5], pTurn[8]), rz = Math.atan2(-pTurn[1], pTurn[0]);
    placeInfo.setText(t(R.string.studio_place_info, Math.round(pMove[0]), Math.round(pMove[1]), Math.round(pMove[2]),
        Math.round(Math.toDegrees(rx)), Math.round(Math.toDegrees(ry)), Math.round(Math.toDegrees(rz)),
        Math.round(pSize[0] * 100), Math.round(pSize[1] * 100), Math.round(pSize[2] * 100)));
  }

  // the body's sliders and the picked part's change on the model at once (the viewer's positions; nothing written
  // until "Apply"); the gizmo stands on the picked part
  private void shapeLive() {
    boolean pieces = tab == 3 && editModel && editPieces;
    String[] k = layerPick.isEmpty() ? null : layerPick.split(":");
    StudioBridge.pieceGizmo(pieces && k != null ? pieceGizmoMode : 0);
    StudioBridge.shapePreview(pieces ? shapeModels() : new int[0], shapeValues(),
        pieces && k != null ? Integer.parseInt(k[0]) : -1, pieces && k != null ? Integer.parseInt(k[1]) : -1,
        pieceValues());
  }

  private boolean pieceTouchOn() {
    return tab == 3 && editModel && editPieces && modelLoaded && pieceGizmoMode > 0 && !layerPick.isEmpty();
  }

  private int pieceAxis = -1;
  private float pieceX0, pieceY0;
  private boolean tapOn;
  private float tapX, tapY;
  private long tapT;

  // a touch on the view in Edit › Model › Pieces: a drag on the gizmo changes the picked part; a short tap on the
  // model picks the part under the finger; anything else turns the camera as before
  private boolean piecesTouch(MotionEvent e) {
    if (!(tab == 3 && editModel && editPieces && modelLoaded)) return false;
    if ((pieceTouchOn() || pieceAxis >= 0) && pieceTouch(e)) {
      tapOn = false;
      return true;
    }
    final float x = e.getX(), y = e.getY();
    switch (e.getActionMasked()) {
      case MotionEvent.ACTION_DOWN:
        tapOn = true;
        tapX = x;
        tapY = y;
        tapT = e.getEventTime();
        break;
      case MotionEvent.ACTION_POINTER_DOWN:
        tapOn = false;
        break;
      case MotionEvent.ACTION_MOVE:
        if (Math.abs(x - tapX) + Math.abs(y - tapY) > dp(14)) tapOn = false;
        break;
      case MotionEvent.ACTION_UP:
        if (tapOn && e.getEventTime() - tapT < 400) {
          String k = StudioBridge.pickPart(x, y);
          if (!k.isEmpty()) selectPart(k);
        }
        tapOn = false;
        break;
      default:
        break;
    }
    return false;
  }

  // a drag on the layer's gizmo: an arrow moves it, a ring turns it, a cube sizes it along its axis (the middle cube:
  // all three); shown live, kept when the finger lifts (written by "Apply")
  private boolean pieceTouch(MotionEvent e) {
    final float x = e.getX(), y = e.getY();
    switch (e.getActionMasked()) {
      case MotionEvent.ACTION_DOWN: {
        int hit = StudioBridge.editPick(x, y);
        if (hit >= 100) pieceAxis = hit - 100;
        else if (hit == 0 && pieceGizmoMode == 3) pieceAxis = 3;
        else return false;
        pieceX0 = x;
        pieceY0 = y;
        dragMove = pMove.clone();
        dragSize = pSize.clone();
        dragTurn = pTurn.clone();
        playing = false;
        play.setText(t(R.string.studio_v_play));
        return true;
      }
      case MotionEvent.ACTION_MOVE: {
        if (pieceAxis < 0) return false;
        float amount = pieceAxis < 3 ? StudioBridge.editDrag(pieceAxis, pieceX0, pieceY0, x, y) : 0;
        if (pieceGizmoMode == 1) {
          pMove = dragMove.clone();
          pMove[pieceAxis] += amount;
        } else if (pieceGizmoMode == 2) {
          pTurn = turnAbout(pieceAxis, -amount, dragTurn);
        } else {
          pSize = dragSize.clone();
          if (pieceAxis == 3) {
            float k = Math.max(0.2f, 1 + (pieceY0 - y) / Math.max(1, view.getHeight() * 0.4f));
            for (int a = 0; a < 3; a++) pSize[a] = dragSize[a] * k;
          } else {
            float g = Math.max(1, StudioBridge.gizmoSize());
            pSize[pieceAxis] = dragSize[pieceAxis] * Math.max(0.2f, 1 + amount / g);
          }
        }
        StudioBridge.editDragLive(pieceAxis, amount);
        shapeLive();
        placeShow();
        return true;
      }
      case MotionEvent.ACTION_UP:
      case MotionEvent.ACTION_CANCEL:
        if (pieceAxis < 0) return false;
        pieceAxis = -1;
        StudioBridge.editDragLive(-1, 0);
        return true;
      default:
        return pieceAxis >= 0;
    }
  }

  // a turn by `a` radians about the model's axis (0 x, 1 y, 2 z), after the turn `r` (3×3 row-major)
  private static float[] turnAbout(int axis, float a, float[] r) {
    float c = (float) Math.cos(a), s = (float) Math.sin(a);
    float[] m = axis == 0 ? new float[] {1, 0, 0, 0, c, -s, 0, s, c}
        : axis == 1 ? new float[] {c, 0, s, 0, 1, 0, -s, 0, c} : new float[] {c, -s, 0, s, c, 0, 0, 0, 1};
    float[] o = new float[9];
    for (int i = 0; i < 3; i++)
      for (int j = 0; j < 3; j++) o[i * 3 + j] = m[i * 3] * r[j] + m[i * 3 + 1] * r[3 + j] + m[i * 3 + 2] * r[6 + j];
    return o;
  }

  private interface PieceOp { String run(String out); }

  // one change: the outfit's file kept for Undo, the change written to a new file, which takes its place and is shown
  // (`done`: run once it is in, before the outfit is shown again)
  private void pieceChange(PieceOp op, String what, Runnable done) {
    final String path = StudioBridge.archivePath();
    java.io.File tmp = new java.io.File(path + ".change");
    String r = op.run(tmp.getPath());
    if (!r.startsWith("ok\n")) {
      tmp.delete();
      dropLevel = -1;
      toast(t(R.string.studio_not_done, r.contains("another skeleton") ? t(R.string.studio_put_other_skeleton)
          : r.contains("no feet in") || r.contains("nothing on the legs") ? t(R.string.studio_legs_none)
          : r.contains("corners") ? t(R.string.studio_put_full) : r));
      log("model editor: " + what + ": " + r);
      return;
    }
    if (!historyPut(path, tmp)) {
      toast(t(R.string.studio_not_done, t(R.string.studio_file_not_replaced)));
      return;
    }
    log("model editor: " + what + "\n" + r.substring(3).trim());
    if (done != null) done.run();
    StudioBridge.shapePreview(null, null, -1, -1, null);
    paintReopen(path);
    toast(what);
    packSave(true);
  }

  // as pieceChange for what takes a while: the panel says so meanwhile, the change is put in when it is ready
  private void pieceChangeSlow(PieceOp op, String what, java.util.function.Consumer<String> done) {
    if (busy) return;
    final String path = StudioBridge.archivePath();
    final java.io.File tmp = new java.io.File(path + ".change");
    final String[] r = {"?"};
    work(t(R.string.studio_working), 3, () -> r[0] = op.run(tmp.getPath()), () -> {
      if (!path.equals(StudioBridge.archivePath())) {  // another model opened meanwhile
        tmp.delete();
        return;
      }
      pieceChange(out -> r[0], what, done == null ? null : () -> done.accept(r[0]));
    });
  }

  private History history(String path) {
    History h = histories.get(path);
    if (h == null) {
      histories.put(path, h = new History());
      java.io.File f = new java.io.File(path);  // steps of an earlier run: their order is not known any more
      java.io.File[] old = f.getParentFile() == null ? null : f.getParentFile().listFiles();
      if (old != null) for (java.io.File o : old) if (o.getName().startsWith(f.getName() + ".step")) o.delete();
    }
    return h;
  }

  private void historyDrop(String path) {
    History h = histories.remove(path);
    if (h == null) return;
    for (java.io.File f : h.undo) f.delete();
    for (java.io.File f : h.redo) f.delete();
  }

  // `next` in the place of the outfit's file, which is kept for Undo
  private boolean historyPut(String path, java.io.File next) {
    History h = history(path);
    java.io.File target = new java.io.File(path), keep = new java.io.File(path + ".step" + historyNo++);
    if (!target.renameTo(keep)) return false;
    if (!next.renameTo(target)) {
      keep.renameTo(target);
      return false;
    }
    h.undo.add(keep);
    while (h.undo.size() > STEPS) h.undo.remove(0).delete();
    for (java.io.File f : h.redo) f.delete();
    h.redo.clear();
    return true;
  }

  private void historyStep(boolean back) {
    final String path = StudioBridge.archivePath();
    History h = history(path);
    List<java.io.File> from = back ? h.undo : h.redo, to = back ? h.redo : h.undo;
    if (from.isEmpty()) return;
    java.io.File next = from.get(from.size() - 1), target = new java.io.File(path),
        keep = new java.io.File(path + ".step" + historyNo++);
    if (!target.renameTo(keep)) {
      toast(t(R.string.studio_cannot_undo));
      return;
    }
    if (!next.renameTo(target)) {
      keep.renameTo(target);
      toast(t(R.string.studio_cannot_undo));
      return;
    }
    from.remove(from.size() - 1);
    to.add(keep);
    StudioBridge.shapePreview(null, null, -1, -1, null);
    paintReopen(path);
    toast(t(back ? R.string.studio_undone : R.string.studio_redone));
    packSave(true);
  }

  // Undo, Redo, and how much of the game's place for a character the outfit takes, with what takes the most
  private void outfitBar(String path) {
    History h = history(path);
    if (!h.undo.isEmpty() || !h.redo.isEmpty()) {
      LinearLayout steps = row();
      Button undo = pill(t(R.string.studio_undo, h.undo.size()), false), redo = pill(t(R.string.studio_redo, h.redo.size()), false);
      undo.setEnabled(!h.undo.isEmpty());
      redo.setEnabled(!h.redo.isEmpty());
      undo.setAlpha(h.undo.isEmpty() ? 0.4f : 1);
      redo.setAlpha(h.redo.isEmpty() ? 0.4f : 1);
      undo.setOnClickListener(v -> historyStep(true));
      redo.setOnClickListener(v -> historyStep(false));
      steps.addView(undo, chip());
      steps.addView(redo, chip());
      content.addView(steps);
    }
    String[] sizes = sizes();
    if (sizes.length == 0) return;
    String[] all = sizes[0].split("\t");
    final long used = Long.parseLong(all[0]), most = Long.parseLong(all[1]);
    final boolean character = viewFile.toLowerCase(Locale.ROOT).startsWith("pl");
    final boolean over = character && used > most;
    content.addView(text(character ? t(R.string.studio_room, viewFile, mb(used), mb(most)) + (over ? t(R.string.studio_room_over) : "")
        : t(R.string.studio_size_mb, viewFile, mb(used)), 12, over ? 0xFFE05A4A : DIM, over));
    if (character) {
      LinearLayout bar = new LinearLayout(this);
      bar.setBackground(round(CARD, 0));
      View fill = new View(this);
      fill.setBackground(round(over ? 0xFFE05A4A : ACCENT, 0));
      float share = Math.max(0.01f, Math.min(1f, used / (float) most));
      bar.addView(fill, new LinearLayout.LayoutParams(0, dp(6), share));
      bar.addView(new View(this), new LinearLayout.LayoutParams(0, dp(6), 1f - share));
      LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(6));
      lp.setMargins(0, dp(4), 0, dp(4));
      content.addView(bar, lp);
    }
    LinearLayout r = row();
    Button what = pill(t(R.string.studio_room_what) + (sizeOpen ? " ▾" : "…"), sizeOpen);
    what.setOnClickListener(v -> { sizeOpen = !sizeOpen; showTab(3); });
    r.addView(what, chip());
    if (character) {
      Button tidy = pill(t(R.string.studio_room_tidy), false);
      tidy.setOnClickListener(v -> pieceChangeSlow(StudioBridge::tidy, t(R.string.studio_room_tidied), x -> roomGiven(used)));
      r.addView(tidy, chip());
    }
    content.addView(wrap(r));
    if (!sizeOpen) return;
    content.addView(note(t(R.string.studio_room_note)));
    for (int i = 1; i < sizes.length && i <= 12; i++) {
      final String[] f = sizes[i].split("\t", -1);
      if (f.length < 6) continue;
      final int entry = Integer.parseInt(f[1]), image = Integer.parseInt(f[2]), w = Integer.parseInt(f[3]), hh = Integer.parseInt(f[4]);
      LinearLayout line = row();
      StringBuilder names = new StringBuilder();
      for (String n : f[5].split(", ")) names.append(names.length() > 0 ? ", " : "").append(slotName(n));
      if (image >= 0) {
        android.widget.ImageView thumb = new android.widget.ImageView(this);
        thumb.setImageBitmap(paintBitmap(entry, image, 64));
        line.addView(thumb, new LinearLayout.LayoutParams(dp(36), dp(36)));
      }
      line.addView(text("  " + mb(Long.parseLong(f[0])) + " MB · " + (image < 0 ? t(R.string.studio_room_model, names)
          : t(R.string.studio_pic_item, image, f[3], f[4]) + "\n  " + names), 12, TEXT, false),
          new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
      if (image >= 0 && w >= 32 && hh >= 32) {
        Button half = pill(t(R.string.studio_half), false);
        half.setOnClickListener(v -> pictureHalf(entry, image, used));
        line.addView(half, chip());
      }
      content.addView(line, item());
    }
  }

  // (read again only when the outfit's file changed: each tap builds the panel anew)
  private String sizesOf = "";
  private String[] sizesNow = {};

  private String[] sizes() {
    java.io.File f = new java.io.File(StudioBridge.archivePath());
    String key = f.getPath() + "|" + f.length() + "|" + f.lastModified() + "|" + historyNo;
    if (!key.equals(sizesOf)) {
      sizesNow = StudioBridge.sizeList();
      sizesOf = key;
    }
    return sizesNow;
  }

  // the model's numbers under its name, in the phone's language
  private String viewInfo() {
    String raw = StudioBridge.info();
    java.util.regex.Matcher m = java.util.regex.Pattern.compile("(\\d+) bones . (\\d+) triangles . (\\d+) pieces . (-?\\d+) mm tall").matcher(raw);
    return m.matches() ? t(R.string.studio_v_info, m.group(1), m.group(2), m.group(3), m.group(4)) : raw;
  }

  private static String mb(long bytes) { return String.format(Locale.ROOT, "%.2f", bytes / 1048576.0); }

  private void pictureHalf(int tpl, int image, long before) {
    pieceChange(o -> StudioBridge.pictureHalf(tpl, image, o), t(R.string.studio_halved, image), () -> main.post(() -> roomGiven(before)));
  }

  // how much room a change gave back
  private void roomGiven(long before) {
    main.post(() -> {
      String[] sizes = sizes();
      if (sizes.length == 0) return;
      long now = Long.parseLong(sizes[0].split("\t")[0]);
      toast(now < before ? t(R.string.studio_room_given, mb(before - now)) : t(R.string.studio_room_none));
    });
  }

  // ---- where pieces and heads are taken from: every character's model the Studio can read (DevJunior, 01.01.2027: "que
  // pueda tomar cabeza de otros modelos instalados que yo quiera"; "cuando están sin convertir no me deja tomar una en
  // específico")
  private void chooseSource() {
    if (busy) return;
    final List<String> names = new ArrayList<>();
    final List<Runnable> acts = new ArrayList<>();
    List<String[]> found = new ArrayList<>();  // rel, file, pack
    java.util.Set<String> onDisc = new java.util.HashSet<>();
    for (StudioFiles.Item p : files.list("mods")) {
      if (!p.dir) continue;
      collect("mods/" + p.name + "/em", p.name, found);
      collect("mods/" + p.name + "/files/em", p.name, found);
    }
    for (String disc : new String[] {"disc1", "disc2"}) collect(disc + "/files/em", "", found);
    // models opened in Convert: piece by piece, converted or not
    java.util.Set<String> seen = new java.util.HashSet<>();
    for (String[] u : udasFiles) {
      if (u[0].endsWith(REMAKE_WEAPON) || !seen.add(u[0] + "\n" + u[1])) continue;
      names.add(t(R.string.studio_src_raw, u[0].replaceAll("\\.(dff|fbx|mesh)$", "")));
      acts.add(() -> rawOpen(u));
    }
    for (java.util.Map.Entry<String, String> e : results.entrySet()) {
      final String file = e.getValue();
      if (!new java.io.File(file).getName().startsWith("pl") || e.getKey().indexOf('\n') < 0) continue;
      final String label = e.getKey().substring(0, e.getKey().indexOf('\n')) + " · " + new java.io.File(file).getName();
      names.add(t(R.string.studio_src_converted, label));
      acts.add(() -> sourceShow(file, new java.io.File(file).getName(), label));
    }
    for (String[] f : found) {
      String stem = f[1].toLowerCase(Locale.ROOT).replaceAll("\\..*$", "");
      boolean known = false;
      for (String[] c : CHARACTERS) known |= c[0].equals(stem);
      if (!known || (f[2].isEmpty() && !onDisc.add(stem))) continue;
      final String label = (f[2].isEmpty() ? t(R.string.studio_src_disc) : f[2]) + " · " + character(stem) + " (" + stem + ")";
      names.add(label);
      acts.add(() -> sourceFromRel(f[0], f[1], label));
    }
    names.add(t(R.string.studio_put_phone));
    acts.add(() -> {
      android.content.Intent i = new android.content.Intent(android.content.Intent.ACTION_OPEN_DOCUMENT);
      i.addCategory(android.content.Intent.CATEGORY_OPENABLE);
      i.setType("*/*");
      try { startActivityForResult(i, PICK_SOURCE); } catch (Exception e) { toast(t(R.string.studio_no_picker, e.getMessage())); }
    });
    names.add(t(R.string.studio_src_import));
    acts.add(() -> {
      pieceImport = true;
      pickMod();
    });
    Immersive.show(new android.app.AlertDialog.Builder(this).setTitle(t(R.string.studio_src_title))
        .setItems(names.toArray(new String[0]), (d, i) -> acts.get(i).run()).create());
  }

  // ---- the second set: the other model's pieces as layers, to drag onto the outfit's

  private boolean donorOpen() { return rawSource != null || sourceParts.length > 0; }

  private String donorName() { return rawSource != null ? rawSource[0] : sourceName; }

  private void donorClose() {
    rawSource = null;
    sourceParts = new String[0];
    sourceName = "";
    sourcePicked.clear();
    rawPicked.clear();
    showTab(3);
  }

  private void donorShow() {
    if (donorPanel == null) return;
    boolean on = tab == 3 && editModel && editPieces && modelLoaded && donorOpen() && paintWritable(StudioBridge.archivePath());
    if (busy && on && donorPanel.getVisibility() == View.VISIBLE) return;  // (a piece being made: the set stays as it is)
    donorPanel.setVisibility(on ? View.VISIBLE : View.GONE);
    ((LinearLayout.LayoutParams) leftPanel.getLayoutParams()).weight = on ? 0.35f : 0.36f;
    ((LinearLayout.LayoutParams) stageView.getLayoutParams()).weight = on ? 0.37f : 0.64f;
    donorPanel.removeAllViews();
    if (!on) return;
    String stem = viewFile.toLowerCase(Locale.ROOT).replaceAll("\\..*$", "");
    if (rawSource != null && !rawSource[4].equals(stem)) {  // another outfit opened: prepared for that one from now on
      String[] k = rawRow(new String[] {rawSource[0], rawSource[1]});
      if (k != null) rawSource = k;
    }
    LinearLayout head = row();
    TextView name = text(donorName(), 14, ACCENT, true);
    name.setMaxLines(2);
    name.setEllipsize(android.text.TextUtils.TruncateAt.END);
    head.addView(name, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
    Button other = pill("⇄", false), close = pill("✕", false);
    other.setContentDescription(t(R.string.studio_src_choose));
    close.setContentDescription(t(R.string.studio_crash_close));
    other.setOnClickListener(v -> chooseSource());
    close.setOnClickListener(v -> donorClose());
    head.addView(other, chip());
    head.addView(close, chip());
    donorPanel.addView(head);
    final ScrollView scroll = new ScrollView(this);
    LinearLayout list = new LinearLayout(this);
    list.setOrientation(LinearLayout.VERTICAL);
    scroll.addView(list);
    donorPanel.addView(scroll, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
    LinearLayout keep = content;  // (the helpers write into `content`)
    content = list;
    try {
      content.addView(note(t(R.string.studio_two_drag)));
      if (rawSource != null) donorRaw();
      else donorParts();
    } finally {
      content = keep;
    }
    final int at = donorScroll;
    scroll.post(() -> scroll.scrollTo(0, at));
    scroll.getViewTreeObserver().addOnScrollChangedListener(() -> { if (scroll.isShown()) donorScroll = scroll.getScrollY(); });
    // without dragging: what is lit goes on top
    final int lit = rawSource != null ? rawPicked.size() : sourcePicked.size();
    LinearLayout foot = row();
    Button arms = pill(t(R.string.studio_put_arms), pieceArms);
    arms.setOnClickListener(v -> { pieceArms = !pieceArms; style(arms, pieceArms); });
    if (lit > 0) {
      Button go = pill(t(R.string.studio_two_put, lit), true);
      go.setOnClickListener(v -> {
        dropLevel = -1;
        putOn(litParts(null));
      });
      foot.addView(go, chip());
    }
    foot.addView(arms, chip());
    donorPanel.addView(wrap(foot));
  }

  // the lit parts, or `key` alone when it is not one of them
  private Taken litParts(String key) {
    java.util.Set<String> lit = rawSource != null ? rawPicked : sourcePicked;
    Taken k = new Taken();
    if (key == null || lit.contains(key)) k.keys.addAll(lit);
    else k.keys.add(key);
    return k;
  }

  // one row of the second set, as the outfit's layers look: ≡ to drag (or a long press), the picture, the name
  private LinearLayout donorRow(android.graphics.Bitmap look, String name, boolean lit, boolean inner, Runnable tap,
      java.util.function.Supplier<Taken> what) {
    LinearLayout r = row();
    r.setPadding(dp(inner ? 14 : 4), dp(4), dp(4), dp(4));
    GradientDrawable bg = new GradientDrawable();
    bg.setColor(lit ? 0xFF3A3326 : 0xFF23272E);
    bg.setCornerRadius(dp(8));
    if (lit) bg.setStroke(dp(1), ACCENT);
    r.setBackground(bg);
    TextView handle = text("≡", inner ? 18 : 22, TEXT, true);
    handle.setPadding(dp(6), dp(4), dp(10), dp(4));
    r.addView(handle);
    if (look != null) {
      android.widget.ImageView thumb = new android.widget.ImageView(this);
      thumb.setImageBitmap(look);
      LinearLayout.LayoutParams tl = new LinearLayout.LayoutParams(dp(inner ? 36 : 40), dp(inner ? 36 : 40));
      tl.setMargins(0, 0, dp(8), 0);
      r.addView(thumb, tl);
    }
    r.addView(text(name, 12, TEXT, !inner), new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
    r.setOnClickListener(v -> tap.run());
    r.setOnLongClickListener(v -> dragStart(r, what.get()));
    handleDrag(handle, r, what);
    content.addView(r, item());
    return r;
  }

  @SuppressLint("ClickableViewAccessibility")
  private void handleDrag(View handle, View rowView, java.util.function.Supplier<Taken> what) {
    handle.setOnTouchListener((v, e) -> {
      if (e.getActionMasked() == MotionEvent.ACTION_DOWN) dragStart(rowView, what.get());
      return true;
    });
  }

  private void donorHead() {
    donorRow(null, t(R.string.studio_two_head), false, false, () -> toast(t(R.string.studio_two_head_tap)), () -> {
      Taken k = new Taken();
      k.head = true;
      return k;
    });
  }

  // a model of the discs, of a pack or converted: its models (body, clothes, hair ...) and their parts
  private void donorParts() {
    if (viewFile.toLowerCase(Locale.ROOT).startsWith("pl")) donorHead();
    java.util.LinkedHashMap<String, List<String[]>> models = new java.util.LinkedHashMap<>();
    for (String line : sourceParts) {
      String[] f = line.split("\t", -1);
      if (f.length >= 5) models.computeIfAbsent(f[0], x -> new ArrayList<>()).add(f);
    }
    for (List<String[]> parts : models.values()) {
      final List<String> keys = new ArrayList<>();
      for (String[] f : parts) keys.add(f[0] + ":" + f[2] + ":" + f[3]);
      if (parts.size() > 1)
        donorRow(donorLook(parts.get(0)), slotName(parts.get(0)[1]) + "\n" + t(R.string.studio_layer_count, parts.size()),
            sourcePicked.containsAll(keys), false, () -> {
              if (sourcePicked.containsAll(keys)) sourcePicked.removeAll(keys);
              else sourcePicked.addAll(keys);
              showTab(3);
            }, () -> {
              Taken k = new Taken();
              k.keys.addAll(keys);
              return k;
            });
      for (String[] f : parts) {
        final String key = f[0] + ":" + f[2] + ":" + f[3];
        donorRow(donorLook(f), partName(f), sourcePicked.contains(key),
            parts.size() > 1, () -> {
              if (!sourcePicked.remove(key)) sourcePicked.add(key);
              showTab(3);
            }, () -> litParts(key));
      }
    }
  }

  private android.graphics.Bitmap donorLook(String[] f) {
    int[] px = StudioBridge.sourcePixels(Integer.parseInt(f[2]), Integer.parseInt(f[3]), 96);
    return px.length <= 2 || px[0] <= 0 || px[1] <= 0 ? null
        : android.graphics.Bitmap.createBitmap(px, 2, px[0], px[0], px[1], android.graphics.Bitmap.Config.ARGB_8888);
  }

  private String rawKey(String[] k) {
    String key = rePartsKey(k);
    return key + "\n" + (reCostume.containsKey(key) ? reCostume.get(key) : "") + "\n" + (reVariant.containsKey(key) ? reVariant.get(key) : "");
  }

  // an RE4 Remake mod not converted: its pieces with their pictures, read once in the background
  private void donorRaw() {
    final String[] k = rawSource;
    addReCostumes(k);
    final String key = rawKey(k);
    List<RawPiece> pieces = rawLooks.get(key);
    if (pieces == null) {
      content.addView(note(t(R.string.studio_re_parts_reading)));
      main.post(() -> {
        if (busy || tab != 3 || rawSource != k || rawLooks.containsKey(key)) return;
        rawPicked.clear();
        final List<RawPiece> got = new ArrayList<>();
        final String[] why = {""};
        final String base = rePartsKey(k);
        work(t(R.string.studio_re_parts_reading), 3, () -> {
          java.io.File f = new java.io.File(getCacheDir(), "looks.bin");
          why[0] = StudioBridge.reLooks(k[1].split("\n"), k[3], reCostume.containsKey(base) ? reCostume.get(base) : "",
              reVariant.containsKey(base) ? reVariant.get(base) : "", 96, f.getPath());
          if (!why[0].isEmpty()) return;
          try (java.io.DataInputStream in = new java.io.DataInputStream(new java.io.BufferedInputStream(new java.io.FileInputStream(f)))) {
            for (int n = in.readInt(); n > 0; n--) {
              RawPiece p = new RawPiece();
              byte[] name = new byte[in.readInt()];
              in.readFully(name);
              String full = new String(name, java.nio.charset.StandardCharsets.UTF_8);
              p.key = full.toLowerCase(Locale.ROOT);
              p.name = full.substring(full.indexOf('|') + 1).replaceAll("(?i)_?mat$", "").replace('_', ' ').trim();
              p.triangles = in.readInt();
              int w = in.readInt(), h = in.readInt();
              int[] px = new int[w * h];
              for (int i = 0; i < px.length; i++) px[i] = in.readInt();
              p.look = android.graphics.Bitmap.createBitmap(px, w, h, android.graphics.Bitmap.Config.ARGB_8888);
              got.add(p);
            }
          } catch (java.io.IOException e) {
            why[0] = String.valueOf(e.getMessage());
          }
          f.delete();
        }, () -> {
          rawLooks.put(key, got);
          if (!why[0].isEmpty()) toast(t(R.string.studio_not_done, why[0]));
          showTab(3);
        });
      });
      return;
    }
    if (pieces.isEmpty()) {
      content.addView(note(t(R.string.studio_re_parts_none)));
      return;
    }
    if (viewFile.toLowerCase(Locale.ROOT).startsWith("pl")) donorHead();
    for (final RawPiece p : pieces) {
      donorRow(p.look, p.name + "\n" + t(R.string.studio_two_tris, p.triangles), rawPicked.contains(p.key), false, () -> {
        if (!rawPicked.remove(p.key)) rawPicked.add(p.key);
        showTab(3);
      }, () -> litParts(p.key));
    }
  }

  // ---- dragging between the two

  private boolean dragStart(View rowView, Taken what) {
    if (busy || what.keys.isEmpty() && !what.head) return false;
    View.DragShadowBuilder shadow = new View.DragShadowBuilder(rowView);
    android.content.ClipData none = android.content.ClipData.newPlainText("", "");
    boolean ok = android.os.Build.VERSION.SDK_INT >= 24 ? rowView.startDragAndDrop(none, shadow, what, 0)
        : rowView.startDrag(none, shadow, what, 0);
    // the layers into sight, so there is somewhere to drop
    if (ok && !what.head && panelScroll != null && layersHead != null && (layerRows.isEmpty() || !layerRows.get(0).view.getGlobalVisibleRect(new android.graphics.Rect())))
      panelScroll.smoothScrollTo(0, layersHead.getTop());
    return ok;
  }

  // the layer under the finger (`y` on the screen): its upper part a new layer above it, its lower part one below it,
  // its middle into it; null no layer there
  private int[] dropPlace(float y, boolean between) {
    int[] at = new int[2];
    for (LayerRow l : layerRows) {
      l.view.getLocationOnScreen(at);
      float in = (y - at[1]) / Math.max(1, l.view.getHeight());
      if (in < 0 || in > 1) continue;
      return in < (between ? 0.5f : 0.3f) ? new int[] {l.level, 1} : in > (between ? 0.5f : 0.7f) || between ? new int[] {l.level - 1, 1} : new int[] {l.level, 0};
    }
    return null;
  }

  private void dropMark(int[] place, boolean on) {
    for (LayerRow l : layerRows) {
      GradientDrawable bg = l.view.getBackground() instanceof GradientDrawable ? (GradientDrawable) l.view.getBackground() : null;
      if (bg == null) continue;
      boolean into = on && place != null && place[1] == 0 && l.level == place[0];
      bg.setStroke(into ? dp(2) : 0, ACCENT);
      // a gap opens where the new layer goes
      boolean above = on && place != null && place[1] == 1 && l.level == place[0];
      boolean below = on && place != null && place[1] == 1 && l.level == place[0] + 1;
      l.view.setTranslationY(above ? dp(7) : below ? -dp(7) : 0);
    }
  }

  private boolean dropOnOutfit(View v, android.view.DragEvent e) {
    if (!(e.getLocalState() instanceof Taken)) return false;
    final Taken what = (Taken) e.getLocalState();
    int[] at = new int[2];
    v.getLocationOnScreen(at);
    final float y = at[1] + e.getY();
    switch (e.getAction()) {
      case android.view.DragEvent.ACTION_DRAG_STARTED:
        return true;
      case android.view.DragEvent.ACTION_DRAG_LOCATION: {
        if (!what.head) dropMark(dropPlace(y, what.layer), true);
        else v.setBackgroundColor(0xFF2A2E26);
        int edge = dp(56);
        if (panelScroll != null) {
          if (e.getY() < edge) panelScroll.scrollBy(0, -dp(8));
          else if (e.getY() > v.getHeight() - edge) panelScroll.scrollBy(0, dp(8));
        }
        return true;
      }
      case android.view.DragEvent.ACTION_DRAG_EXITED:
      case android.view.DragEvent.ACTION_DRAG_ENDED:
        dropMark(null, false);
        v.setBackgroundColor(PANEL);
        return true;
      case android.view.DragEvent.ACTION_DROP: {
        final int[] place = dropPlace(y, what.layer);
        dropMark(null, false);
        v.setBackgroundColor(PANEL);
        content.post(() -> {  // the panel is built anew once the drag is over
          if (what.head) {
            headPut();
          } else if (what.mine) {
            if (place != null) layerTo(what.keys, place);
          } else {
            dropLevel = place == null ? -1 : place[0];
            dropNew = place != null && place[1] == 1;
            putOn(what);
          }
        });
        return true;
      }
      default:
        return true;
    }
  }

  // the other model's pieces let go on the model itself: on top of its layers
  private boolean dropOnModel(View v, android.view.DragEvent e) {
    if (!(e.getLocalState() instanceof Taken) || ((Taken) e.getLocalState()).mine) return false;
    if (e.getAction() == android.view.DragEvent.ACTION_DROP) {
      final Taken what = (Taken) e.getLocalState();
      content.post(() -> {
        dropLevel = -1;
        if (what.head) headPut();
        else putOn(what);
      });
    }
    return true;
  }

  // a part of the outfit let go over the other set: off the outfit
  private boolean dropOnDonor(View v, android.view.DragEvent e) {
    if (!(e.getLocalState() instanceof Taken) || !((Taken) e.getLocalState()).mine) return false;
    switch (e.getAction()) {
      case android.view.DragEvent.ACTION_DRAG_ENTERED:
        v.setBackgroundColor(0xFF3A2424);
        return true;
      case android.view.DragEvent.ACTION_DRAG_EXITED:
      case android.view.DragEvent.ACTION_DRAG_ENDED:
        v.setBackgroundColor(0xFF1E2127);
        return true;
      case android.view.DragEvent.ACTION_DROP: {
        final List<String> keys = ((Taken) e.getLocalState()).keys;
        v.setBackgroundColor(0xFF1E2127);
        content.post(() -> takeOff(keys));
        return true;
      }
      default:
        return true;
    }
  }

  // parts of the outfit to another layer
  private void layerTo(List<String> keys, int[] place) {
    List<String> open = new ArrayList<>();  // the layers open stay open under their new numbers
    for (java.util.Map.Entry<String, Integer> l : layerLevel.entrySet()) if (l.getValue() > 0 && layerOpen.contains(l.getValue())) open.add(l.getKey());
    if (place[1] == 1)
      for (java.util.Map.Entry<String, Integer> l : layerLevel.entrySet()) if (l.getValue() > place[0]) l.setValue(l.getValue() + 1);
    for (String k : keys) if (layerLevel.containsKey(k)) layerLevel.put(k, place[1] == 1 ? place[0] + 1 : Math.max(1, place[0]));
    layersNormalize();
    boolean out = layerOpen.contains(0);
    layerOpen.clear();
    if (out) layerOpen.add(0);
    for (String k : open) layerOpen.add(layerLevel.get(k));
    showTab(3);
  }

  // parts taken off, one model after another (each a step for Undo)
  private void takeOff(List<String> keys) {
    java.util.LinkedHashMap<String, List<Integer>> by = new java.util.LinkedHashMap<>();  // "entry:tpl" -> colours
    for (String line : StudioBridge.pieceParts()) {
      String[] f = line.split("\t", -1);
      if (f.length >= 5 && keys.contains(f[0] + ":" + f[3])) by.computeIfAbsent(f[0] + ":" + f[2], x -> new ArrayList<>()).add(Integer.parseInt(f[3]));
    }
    for (java.util.Map.Entry<String, List<Integer>> e : by.entrySet()) {
      final String[] m = e.getKey().split(":");
      final int[] colours = ints(e.getValue());
      pieceChange(o -> StudioBridge.pieceRemove(Integer.parseInt(m[0]), Integer.parseInt(m[1]), colours, o),
          t(R.string.studio_two_off, colours.length), null);
    }
  }

  private static int[] ints(List<Integer> l) {
    int[] a = new int[l.size()];
    for (int i = 0; i < a.length; i++) a[i] = l.get(i);
    return a;
  }

  private void headPut() {
    final String whose = donorName();
    final Runnable put = () -> pieceChangeSlow(StudioBridge::headTake, t(R.string.studio_head_done, whose),
        x -> { if (x.startsWith("ok\nstill")) main.post(() -> toast(t(R.string.studio_head_still))); });
    if (rawSource == null) {
      put.run();
      return;
    }
    final String file = rawSource[3];
    rawConvert(rawSource, null, f -> {
      String[] parts = StudioBridge.sourceOpen(f.getPath(), file);
      if (parts.length == 1 && parts[0].startsWith("!")) toast(t(R.string.studio_not_done, parts[0].substring(1)));
      else put.run();
    });
  }

  // the other model's parts onto the outfit, to the layer in dropLevel / dropNew
  private void putOn(Taken what) {
    if (what.keys.isEmpty()) return;
    if (rawSource == null) {
      putParts(new ArrayList<>(what.keys), sourceName);
      return;
    }
    final String file = rawSource[3], name = rawSource[0];
    rawConvert(rawSource, new ArrayList<>(what.keys), f -> {  // only these pieces, then all of what came out
      String[] parts = StudioBridge.sourceOpen(f.getPath(), file);
      if (parts.length == 1 && parts[0].startsWith("!")) {
        toast(t(R.string.studio_not_done, parts[0].substring(1)));
        return;
      }
      List<String> keys = new ArrayList<>();
      for (String line : parts) {
        String[] p = line.split("\t", -1);
        if (p.length >= 5 && p[0].equals("0")) keys.add(p[0] + ":" + p[2] + ":" + p[3]);  // (the picked ones lie in the body's place)
      }
      putParts(keys, name);
    });
  }

  private void putParts(List<String> keys, String from) {
    final java.util.LinkedHashMap<String, List<Integer>> by = new java.util.LinkedHashMap<>();  // "entry:tpl" -> colours
    for (String key : keys) {
      String[] p = key.split(":");
      by.computeIfAbsent(p[0] + ":" + p[1], x -> new ArrayList<>()).add(Integer.parseInt(p[2]));
    }
    if (by.isEmpty()) return;
    final java.util.Iterator<java.util.Map.Entry<String, List<Integer>>> it = by.entrySet().iterator();
    final int level = dropLevel;
    final boolean[] fresh = {dropNew};
    final boolean arms = pieceArms;
    final Runnable[] next = {null};
    next[0] = () -> {
      if (!it.hasNext()) return;
      java.util.Map.Entry<String, List<Integer>> e = it.next();
      final String[] m = e.getKey().split(":");
      final int[] colours = ints(e.getValue());
      final List<int[]> places = putPlaces();
      dropLevel = level;
      dropNew = fresh[0];
      pieceChangeSlow(o -> {
        // the first place of the outfit with room for it (the game draws only so many models, each of 65 535 corners)
        String first = "";
        for (int[] p : places) {
          String r = StudioBridge.pieceTake(Integer.parseInt(m[0]), Integer.parseInt(m[1]), colours, p[0], p[1], true, arms, o);
          if (r.startsWith("ok\n")) return r;
          if (first.isEmpty()) first = r;
        }
        return first.isEmpty() ? "no place" : first;
      }, t(R.string.studio_put_done, from), x -> main.post(next[0]));
    };
    next[0].run();
  }

  // where a piece can go, the best first: clothes' places, then the body itself; "entry, palette"
  private List<int[]> putPlaces() {
    List<int[]> out = new ArrayList<>();
    for (String want : new String[] {"Outfit", "Costume", "Outfit 2", "Outfit 3", "Body"})
      for (String line : StudioBridge.pieceSlots()) {
        String[] f = line.split("\t", -1);
        if (f.length >= 3 && f[1].equals(want) && !f[2].equals("-1")) out.add(new int[] {Integer.parseInt(f[0]), Integer.parseInt(f[2])});
      }
    return out;
  }

  // the model pieces are taken from, and the button for another
  private void sourcePill() {
    Button b = card(t(R.string.studio_src_choose), rawSource != null ? rawSource[0]
        : sourceParts.length > 0 ? sourceName : t(R.string.studio_src_none));
    b.setOnClickListener(v -> chooseSource());
    content.addView(b, item());
  }

  // a model of Convert as a row for the outfit being edited: put on that character's own archive of the disc
  private String[] rawRow(String[] u) {
    boolean any = u[0].endsWith(".dff") || u[0].endsWith(".fbx") || u[0].endsWith(".mesh") || u[0].endsWith(REMAKE);
    String stem = viewFile.toLowerCase(Locale.ROOT).replaceAll("\\..*$", "");
    boolean takes = false;
    for (String[] on : new String[][] {GTA_ON, ASHLEY_ON, ADA_ON}) takes |= java.util.Arrays.asList(on).contains(stem);
    if (any && takes)
      for (String ext : new String[] {".drs", ".das"}) {
        String rel = discFile("em/" + stem + ext);
        if (rel != null) return new String[] {u[0], u[1], rel, stem + ext, stem, ""};
      }
    for (String[] k : skins) if (k[0].equals(u[0]) && k[1].equals(u[1]) && !k[2].isEmpty()) return k;
    return null;
  }

  private void rawOpen(String[] u) {
    String[] k = rawRow(u);
    if (k == null) {
      toast(t(R.string.studio_raw_no_disc));
      return;
    }
    if (!k[0].endsWith(REMAKE)) {  // no list of pieces before converting: whole, then its parts
      rawConvert(k, null, f -> sourceShow(f.getPath(), k[3], k[0].replaceAll("\\.(dff|fbx|mesh)$", "")));
      return;
    }
    rawSource = k;
    rawPicked.clear();
    donorScroll = 0;
    sourceParts = new String[0];
    sourceName = "";
    sourcePicked.clear();
    showTab(3);
  }

  // converted aside (the outfit being edited stays on the view) and opened as the model to take from; `only`: those
  // pieces, picked at once
  private void rawConvert(String[] k, List<String> only, java.util.function.Consumer<java.io.File> then) {
    if (busy) return;
    final java.io.File dir = new java.io.File(getCacheDir(), "piece_raw");
    dir.mkdirs();
    final java.io.File dest = new java.io.File(dir, k[3]);
    final String[] r = {""};
    work(t(R.string.studio_raw_working), 3, () -> {
      java.io.File disc = new java.io.File(dir, "disc_" + k[3]);
      String why = files.copy(k[2], disc);
      if (!why.isEmpty()) {
        r[0] = "error\n" + why;
        return;
      }
      String[] packNames = new java.io.File(convertDir, "packs").list();
      List<String> packs = new ArrayList<>();
      if (packNames != null) for (String n : packNames) if (n.endsWith(".pack")) packs.add(new java.io.File(new java.io.File(convertDir, "packs"), n).getAbsolutePath());
      List<String> how = new ArrayList<>();  // the costume and colours picked, and the pieces
      for (String h : reHide(k)) if (h.startsWith("@")) how.add(h);
      if (only != null) for (String p : only) how.add("@only=" + p);
      for (int tex : convertTex == 0 ? new int[] {512, 256, 128} : new int[] {convertTex}) {
        r[0] = k[0].endsWith(REMAKE) ? StudioBridge.convertReMod(disc.getAbsolutePath(), k[3], k[1].split("\n"), tex, false, fitLeon,
            how.toArray(new String[0]), dest.getAbsolutePath()) : convertOne(k, disc, dest, packs, tex);
        if (r[0].startsWith("ok\n") || !r[0].contains("too large")) break;
      }
      disc.delete();
      log("── " + k[0] + " → " + k[3] + "\n" + r[0].substring(r[0].indexOf('\n') + 1).trim());
    }, () -> {
      if (!r[0].startsWith("ok\n")) {
        String why = r[0].substring(r[0].indexOf('\n') + 1).trim();
        toast(t(R.string.studio_not_done, why.contains("\n") ? why.substring(0, why.indexOf('\n')) : why));
        return;
      }
      then.accept(dest);
    });
  }

  // an outfit edited in Convert's own folder, which the next mod read empties: moved where edited outfits are kept
  private void keepEdited() {
    final String old = StudioBridge.archivePath();
    final java.io.File from = new java.io.File(getCacheDir(), "convert");
    java.util.Set<String> paths = new java.util.LinkedHashSet<>();
    if (pieceWorkPath != null) paths.add(pieceWorkPath);
    if (modelLoaded && old != null) paths.add(old);
    for (String p : paths) {
      java.io.File f = new java.io.File(p);
      if (!p.startsWith(from.getPath() + "/") || !f.isFile()) continue;
      java.io.File dir = new java.io.File(new java.io.File(getFilesDir(), "edited"), Integer.toHexString(p.hashCode()));
      dir.mkdirs();
      java.io.File dest = new java.io.File(dir, f.getName());
      historyDrop(dest.getPath());
      try (java.io.InputStream in = new java.io.FileInputStream(f)) {
        store(in, dest);
      } catch (java.io.IOException e) {
        toast(t(R.string.studio_cannot_copy, e.getMessage()));
        continue;
      }
      setEditPack(dest.getPath(), editPack(p));
      historyDrop(p);
      if (p.equals(pieceWorkPath)) pieceWorkPath = dest.getPath();
      if (p.equals(old) && StudioBridge.openArchive(dest.getPath(), viewFile).isEmpty()) StudioBridge.loadComplete();
    }
  }

  private void sourceShow(String path, String name, String key) {
    String[] parts = StudioBridge.sourceOpen(path, name);
    if (parts.length == 1 && parts[0].startsWith("!")) {
      toast(name + ": " + parts[0].substring(1));
      return;
    }
    sourceParts = parts;
    rawSource = null;
    donorScroll = 0;
    sourceName = key;
    sourcePicked.clear();
    showTab(3);
  }

  private void sourceFromRel(String rel, String name, String label) {
    java.io.File dest = new java.io.File(getCacheDir(), "piece_source_" + name);
    String why = files.copy(rel, dest);
    if (!why.isEmpty()) {
      toast(label + ": " + why);
      return;
    }
    sourceShow(dest.getPath(), name, label);
  }

  private void sourceFromPhone(android.net.Uri u) {
    String name = displayName(u);
    java.io.File dest = new java.io.File(getCacheDir(), "piece_source_phone.drs");
    try (java.io.InputStream in = getContentResolver().openInputStream(u);
         java.io.OutputStream out = new java.io.FileOutputStream(dest)) {
      byte[] buf = new byte[1 << 16];
      for (int n; (n = in.read(buf)) > 0;) out.write(buf, 0, n);
    } catch (Exception e) {
      toast(t(R.string.studio_cannot_read, e.getMessage()));
      return;
    }
    sourceShow(dest.getPath(), name, name);
  }


  private void showWeaponEdit() {
    content.addView(note(t(R.string.studio_w_intro)));
    if (!modelLoaded) {
      String leon = discFile("em/pl00.drs");
      Button load = card(t(R.string.studio_e_load), leon == null ? t(R.string.studio_e_load_first) : t(R.string.studio_e_load_detail));
      load.setEnabled(leon != null);
      load.setOnClickListener(v -> { openArchive(leon, "pl00.drs"); if (modelLoaded) showTab(3); });
      content.addView(load, item());
      return;
    }
    content.addView(section(t(R.string.studio_w_weapon)));
    LinearLayout ws = row();
    for (String[] w : LEON_WEAPONS) {
      Button b = pill(weaponWord(w[1]), w[0].equals(fitWeapon));
      b.setOnClickListener(v -> openFit(w[0]));
      ws.addView(b, chip());
    }
    content.addView(wrap(ws));
    if (fitWeapon.isEmpty()) return;

    // its archive: the disc's or a pack's
    List<String> froms = new ArrayList<>();
    if (discFile("em/" + fitWeapon + ".drs") != null) froms.add("disc");
    List<String> packs = new ArrayList<>();
    for (StudioFiles.Item p : files.list("mods")) {
      if (!p.dir) continue;
      packs.add(p.name);
      if (files.size("mods/" + p.name + "/em/" + fitWeapon + ".drs") >= 0) froms.add(p.name);
    }
    content.addView(note(t(R.string.studio_w_from, fitWeapon)));
    LinearLayout fr = row();
    for (String f : froms) {
      Button b = pill(f.equals("disc") ? t(R.string.studio_w_disc) : f, f.equals(fitFrom));
      b.setOnClickListener(v -> { fitFrom = f; resetFit(); fitPreview(); showTab(3); });
      fr.addView(b, chip());
    }
    content.addView(wrap(fr));
    if (froms.isEmpty()) {
      content.addView(note(t(R.string.studio_w_nowhere, fitWeapon)));
      return;
    }

    content.addView(section(t(R.string.studio_w_hand)));
    String[] labels = t(R.string.studio_w_sliders).split("\\|");
    String[] units = {" mm", " mm", " mm", "°", "°", "°", " %"};
    float[][] ranges = {{-300, 300, 2}, {-200, 200, 2}, {-200, 200, 2}, {-180, 180, 1}, {-180, 180, 1}, {-180, 180, 1},
        {50, 200, 1}};
    for (int k = 0; k < 7; k++) {
      final int kk = k;
      float shown = k == 6 ? fitValues[6] * 100f : fitValues[k];
      content.addView(slider(labels[k], units[k], ranges[k][0], ranges[k][1], ranges[k][2], shown, x -> {
        fitValues[kk] = kk == 6 ? x / 100f : x;
        fitDirty = true;
        fitPreview();
      }));
    }
    LinearLayout act = row();
    Button reset = pill(t(R.string.studio_w_reset), false);
    reset.setOnClickListener(v -> { resetFit(); fitPreview(); showTab(3); });
    act.addView(reset, chip());
    content.addView(wrap(act));

    content.addView(section(t(R.string.studio_save)));
    content.addView(note(t(R.string.studio_w_save, fitWeapon)));
    LinearLayout ps = row();
    for (String p : packs) {
      Button b = pill(p, p.equals(fitPack));
      b.setOnClickListener(v -> { fitPack = p; showTab(3); });
      ps.addView(b, chip());
    }
    content.addView(wrap(ps));
    if (packs.isEmpty()) content.addView(note("No mod pack in CubeEvil4 Mods yet: import one there first."));
    Button save = card(fitDirty ? "Save ●" : "Save", fitPack.isEmpty() ? "pick a pack" : "mods/" + fitPack + "/em/"
        + fitWeapon + ".drs");
    save.setEnabled(!fitPack.isEmpty());
    save.setOnClickListener(v -> saveFit());
    content.addView(save, item());
    if (!fitLog.isEmpty()) {
      TextView log = text(fitLog, 11, DIM, false);
      log.setTypeface(android.graphics.Typeface.MONOSPACE);
      log.setTextIsSelectable(true);
      content.addView(log);
    }
  }

  private void openFit(String stem) {
    fitWeapon = stem;
    fitFrom = "";
    if (discFile("em/" + stem + ".drs") != null) fitFrom = "disc";
    for (StudioFiles.Item p : files.list("mods"))  // a pack's own copy first (it is what the game shows)
      if (p.dir && files.size("mods/" + p.name + "/em/" + stem + ".drs") >= 0) { fitFrom = p.name; break; }
    if (fitPack.isEmpty() && !fitFrom.isEmpty() && !fitFrom.equals("disc")) fitPack = fitFrom;
    resetFit();
    fitPreview();
    showTab(3);
  }

  private void resetFit() {
    for (int k = 0; k < 6; k++) fitValues[k] = 0;
    fitValues[6] = 1;
    fitDirty = false;
    fitLog = "";
  }

  // the weapon as the sliders have it, in Leon's right hand: "" or why not (its archive written to the cache)
  private String fitWrite(java.io.File out) {
    String rel = fitSource();
    if (rel.isEmpty()) return "the weapon's archive is not there";
    String path = files.path(rel);
    if (path == null) return "cannot be read: " + files.lastError;
    String r = StudioBridge.weaponFit(path, fitWeapon + ".drs", out.getPath(), fitValues.clone());
    String[] lines = r.split("\n", 3);
    if (!lines[0].equals("ok")) return lines.length > 1 ? lines[1] : r;
    fitModels = lines.length > 1 ? lines[1] : "";
    fitLog = lines.length > 2 ? lines[2].trim() : "";
    return "";
  }
  private String fitModels = "";

  private void fitPreview() {
    java.io.File out = new java.io.File(getCacheDir(), "weapon_fit.drs");
    String why = fitWrite(out);
    if (!why.isEmpty()) { toast(t(R.string.studio_w_weapon) + ": " + why); return; }
    int bin = 1;
    try { bin = Integer.parseInt(fitModels.split(",")[0]); } catch (NumberFormatException e) { /* the first */ }
    why = StudioBridge.editWeapon(out.getPath(), fitWeapon + ".drs", bin, -1);
    if (!why.isEmpty()) toast(t(R.string.studio_w_weapon) + ": " + why);
    shownWeapon = "fit";  // the animations' weapon comes back when another is picked there
  }

  private void saveFit() {
    java.io.File out = new java.io.File(getCacheDir(), "weapon_save.drs");
    String why = fitWrite(out);
    if (why.isEmpty()) {
      try {
        byte[] b = java.nio.file.Files.readAllBytes(out.toPath());
        why = files.writeBytes("mods/" + fitPack + "/em/" + fitWeapon + ".drs", b);
      } catch (java.io.IOException e) {
        why = e.getMessage() != null ? e.getMessage() : e.toString();
      }
    }
    if (!why.isEmpty()) { toast("Not saved: " + why); return; }
    toast("Saved to " + fitPack + "/em/" + fitWeapon + ".drs");
    // what was saved is now the pack's weapon: the sliders start from it
    fitFrom = fitPack;
    resetFit();
    fitPreview();
    showTab(3);
  }

  private void showEdit() {
    if (busy) {  // a piece or a head being made: the panel comes back with it
      content.addView(card(t(R.string.studio_working), t(R.string.studio_working_detail)), item());
      return;
    }
    LinearLayout modes = row();
    Button modeAnims = pill(t(R.string.studio_mode_animations), !editWeapons && !editModel),
        modeWeps = pill(t(R.string.studio_mode_weapons), editWeapons), modeModel = pill(t(R.string.studio_mode_model), editModel);
    modeAnims.setOnClickListener(v -> { editWeapons = editModel = false; shownWeapon = ""; updateWeapon(); showTab(3); });
    modeWeps.setOnClickListener(v -> {
      editWeapons = true;
      editModel = false;
      if (!fitWeapon.isEmpty()) fitPreview();
      showTab(3);
    });
    modeModel.setOnClickListener(v -> { editModel = true; editWeapons = false; shownWeapon = ""; updateWeapon(); showTab(3); });
    modes.addView(modeAnims, chip());
    modes.addView(modeWeps, chip());
    modes.addView(modeModel, chip());
    content.addView(modes);
    if (editModel) {
      showModelEdit();
      return;
    }
    if (editWeapons) {
      showWeaponEdit();
      return;
    }
    content.addView(note(t(R.string.studio_e_intro)));
    if (!modelLoaded) {
      String leon = discFile("em/pl00.drs");
      Button load = card(t(R.string.studio_e_load), leon == null ? t(R.string.studio_e_load_first) : t(R.string.studio_e_load_detail));
      load.setEnabled(leon != null);
      load.setOnClickListener(v -> { openArchive(leon, "pl00.drs"); if (modelLoaded) showTab(3); });
      content.addView(load, item());
    }
    TextView head = text(t(R.string.studio_e_open), 14, TEXT, true);
    content.addView(head);
    for (String[] f : packMotions()) {
      Button b = pill(f[1], f[1].equals(editName));
      b.setOnClickListener(v -> openEdit(files.path(f[0]), f[1]));
      content.addView(b, item());
    }
    Button pick = pill(t(R.string.studio_e_phone), false);
    pick.setOnClickListener(v -> {
      android.content.Intent i = new android.content.Intent(android.content.Intent.ACTION_OPEN_DOCUMENT);
      i.addCategory(android.content.Intent.CATEGORY_OPENABLE);
      i.setType("*/*");
      try { startActivityForResult(i, PICK_ANIM); } catch (Exception e) { toast(t(R.string.studio_no_picker, e.getMessage())); }
    });
    content.addView(pick, item());
    if (editName.isEmpty()) return;

    TextView open = text(editName, 14, ACCENT, true);
    open.setPadding(0, dp(10), 0, dp(2));
    content.addView(open);
    Button clip = card(t(R.string.studio_e_anim), editClip < 0 ? t(R.string.studio_e_tap) : clipLabel(editClip));
    clip.setOnClickListener(v -> chooseClip());
    content.addView(clip, item());
    // (DevJunior, 13.12.2026: "no puedo editar las animaciones de las demás armas … y falta las poses idle de las
    // armas") any weapon's draw, aim and fire poses into this move.dat, then listed under Animation ("TMP: aim 2" …);
    // the game holds them in place of the weapon's own (patch 0984)
    if (editName.equals("move.dat")) {
      Button poses = card(t(R.string.studio_e_poses), t(R.string.studio_e_poses_detail));
      poses.setOnClickListener(v -> chooseWeaponPoses());
      content.addView(poses, item());
    }
    if (editClip < 0) return;
    final int last = clipLast();
    if (editTo < 0 || editTo > last) editTo = last;

    Button bone = card(t(R.string.studio_e_bone), boneName(editPart));
    bone.setOnClickListener(v -> chooseBone());
    content.addView(bone, item());
    content.addView(note(t(R.string.studio_e_bone_note)));
    LinearLayout giz = row();
    Button move = pill(t(R.string.studio_gizmo_move), editGizmo == 1), turn = pill(t(R.string.studio_gizmo_turn), editGizmo == 2);
    move.setOnClickListener(v -> { editGizmo = 1; showTab(3); });
    turn.setOnClickListener(v -> { editGizmo = 2; showTab(3); });
    giz.addView(move, chip());
    giz.addView(turn, chip());
    content.addView(giz);
    // what a drag changes: the whole animation by default (a twisted hand stays fixed in every frame)
    LinearLayout scope = row();
    String[] scopes = t(R.string.studio_e_scopes).split("\\|");
    int[] scopeOf = {3, 2, 1, 0};
    for (int k = 0; k < scopes.length; k++) {
      final int sc = scopeOf[k];
      Button b = pill(scopes[k], editScope == sc);
      b.setOnClickListener(v -> { editScope = sc; showTab(3); });
      scope.addView(b, chip());
    }
    HorizontalScrollView sscroll = new HorizontalScrollView(this);
    sscroll.addView(scope);
    content.addView(note(t(R.string.studio_e_drag)));
    content.addView(sscroll);
    LinearLayout weps = row();
    for (int k = 0; k < EDIT_WEAPONS.length; k++) {
      final int weaponPick = k;
      Button b = pill(k == 1 ? t(R.string.studio_gizmo_off) : k == 0 ? EDIT_WEAPONS[k][0] : weaponWord(EDIT_WEAPONS[k][0]), editWeaponPick == k);
      b.setOnClickListener(v -> { editWeaponPick = weaponPick; updateWeapon(); showTab(3); });
      weps.addView(b, chip());
    }
    HorizontalScrollView wscroll = new HorizontalScrollView(this);
    wscroll.addView(weps);
    content.addView(note(t(R.string.studio_e_in_hand)));
    content.addView(wscroll);

    boolean body = editPart < 0, ik = editPart <= -10;
    if (ik) content.addView(note(t(R.string.studio_e_ik_note)));
    String unit = body ? " mm" : "°";
    int range = body ? 300 : 90;
    String[] axes = body ? t(R.string.studio_e_axes).split("\\|") : new String[] {"X", "Y", "Z"};
    for (int a = 0; a < 3; a++) content.addView(slider(axes[a], -range, range, Math.round(editDelta[a]), unit, a));

    TextView frames = text(t(R.string.studio_e_frames), 13, TEXT, true);
    frames.setPadding(0, dp(8), 0, 0);
    content.addView(frames);
    content.addView(note(t(R.string.studio_e_frames_note)));
    LinearLayout fr = row();
    Button from = pill(t(R.string.studio_e_from, editFrom), false);
    from.setOnClickListener(v -> { editFrom = Math.min((int) frame, last); if (editFrom > editTo) editTo = editFrom; showTab(3); });
    Button to = pill(t(R.string.studio_e_to, editTo), false);
    to.setOnClickListener(v -> { editTo = Math.min((int) frame, last); if (editTo < editFrom) editFrom = editTo; showTab(3); });
    Button all = pill(t(R.string.studio_e_whole), editFrom == 0 && editTo == last);
    all.setOnClickListener(v -> { editFrom = 0; editTo = last; showTab(3); });
    fr.addView(from, chip());
    fr.addView(to, chip());
    fr.addView(all, chip());
    content.addView(fr);
    Button cut = pill(t(R.string.studio_e_cut, editFrom, editTo), false);
    cut.setOnClickListener(v -> {
      dropKeys();
      String why = StudioBridge.editTrim(clipEntry(), editFrom, editTo);
      if (!why.isEmpty()) { toast(why); return; }
      editClips = StudioBridge.editClips();
      editFrom = 0;
      editTo = -1;
      frame = 0;
      preview();
      showTab(3);
    });
    content.addView(cut, item());
    // (DevJunior, 03.12.2026: "modificar animaciones quitándoles cuadros y así") the marked frames taken out, played
    // twice or backwards; the joins smoothed over "Adapt"
    LinearLayout frameOps = row();
    String[] opNames = t(R.string.studio_e_ops, editFrom, editTo).split("\\|");
    for (int k = 0; k < opNames.length; k++) {
      final int op = k;
      Button b = pill(opNames[k], false);
      b.setOnClickListener(v -> {
        dropKeys();
        String why = StudioBridge.editSplice(clipEntry(), op, editFrom, editTo, editFade);
        if (!why.isEmpty()) { toast(why); return; }
        editClips = StudioBridge.editClips();
        editFrom = 0;
        editTo = -1;
        frame = Math.min(frame, clipLast());
        preview();
        showTab(3);
      });
      frameOps.addView(b, chip());
    }
    HorizontalScrollView opScroll = new HorizontalScrollView(this);
    opScroll.addView(frameOps);
    content.addView(opScroll);
    content.addView(note(t(R.string.studio_e_ops_note)));
    content.addView(slider(t(R.string.studio_e_adapt), 0, 30, editFade, " " + t(R.string.studio_e_around), 3));

    LinearLayout act = row();
    Button apply = pill(t(R.string.studio_apply), true);
    apply.setOnClickListener(v -> {
      float k = body ? 1f : (float) (Math.PI / 180.0);
      String why = ik
          ? StudioBridge.editReach(clipEntry(), -10 - editPart, editDelta[0], editDelta[1], editDelta[2], editFrom,
              editTo, editFade, -1)
          : StudioBridge.editAdjust(clipEntry(), body ? 0 : editPart, body, editDelta[0] * k, editDelta[1] * k,
              editDelta[2] * k, editFrom, editTo, editFade, -1);
      if (why.startsWith("!")) toast(why.substring(1));
      else if (!why.isEmpty()) { toast(why); return; }
      editDelta[0] = editDelta[1] = editDelta[2] = 0;
      preview();
      showTab(3);
    });
    // (DevJunior, 13.12.2026: "sigue agitando la mano") the picked bone, hand or foot keeps this frame's pose over the
    // whole animation (From–To with that choice), its own swinging taken out; the edges ease over "Adapt"
    Button hold = pill(t(R.string.studio_e_hold), false);
    hold.setOnClickListener(v -> {
      if (body && !ik) { toast(t(R.string.studio_e_hold_pick)); return; }
      int part = overlayPart(), f = Math.round(frame), last2 = clipLast();
      int h0 = editScope == 1 ? editFrom : 0, h1 = editScope == 1 ? (editTo < 0 ? last2 : editTo) : last2;
      String why = StudioBridge.editHold(clipEntry(), part, f, h0, h1, editFade, -1);
      if (why.startsWith("!")) toast(why.substring(1));
      else if (!why.isEmpty()) { toast(why); return; }
      else toast(t(R.string.studio_e_held, f, h0, h1));
      preview();
      frame = f;
      showTab(3);
    });
    Button undo = pill(t(R.string.studio_e_undo), false);
    undo.setOnClickListener(v -> {
      if (StudioBridge.editUndo() < 0) { toast(t(R.string.studio_e_undo_none)); return; }
      preview();
      showTab(3);
    });
    Button zero = pill(t(R.string.studio_sliders_back), false);
    zero.setOnClickListener(v -> { editDelta[0] = editDelta[1] = editDelta[2] = 0; showTab(3); });
    act.addView(apply, chip());
    act.addView(hold, chip());
    act.addView(undo, chip());
    act.addView(zero, chip());
    content.addView(act);

    TextView sp = text(t(R.string.studio_e_speed), 13, TEXT, true);
    sp.setPadding(0, dp(8), 0, 0);
    content.addView(sp);
    content.addView(slider(t(R.string.studio_e_speed), 50, 200, editSpeedPct, " %", 4));
    Button speedApply = pill(t(R.string.studio_e_speed_go), false);
    speedApply.setOnClickListener(v -> {
      if (editSpeedPct == 100) { toast(t(R.string.studio_e_speed_same)); return; }
      dropKeys();
      String why = StudioBridge.editSpeed(clipEntry(), editSpeedPct / 100f);
      if (!why.isEmpty()) { toast(why); return; }
      editSpeedPct = 100;
      editClips = StudioBridge.editClips();
      preview();
      showTab(3);
    });
    content.addView(speedApply, item());

    Button save = card(t(R.string.studio_e_save), t(R.string.studio_e_save_detail, editName));
    save.setOnClickListener(v -> {
      android.content.Intent i = new android.content.Intent(android.content.Intent.ACTION_CREATE_DOCUMENT);
      i.addCategory(android.content.Intent.CATEGORY_OPENABLE);
      i.setType("application/octet-stream");
      i.putExtra(android.content.Intent.EXTRA_TITLE, editName);
      try { startActivityForResult(i, SAVE_ANIM); } catch (Exception e) { toast(t(R.string.studio_no_picker, e.getMessage())); }
    });
    content.addView(save, item());
  }

  // a labelled slider: which 0..2 the bone's X, Y, Z, 3 the soft edge, 4 the speed
  private LinearLayout slider(String label, int min, int max, int value, String unit, int which) {
    LinearLayout box = new LinearLayout(this);
    box.setOrientation(LinearLayout.VERTICAL);
    TextView t = text(label + ": " + value + unit, 12, DIM, false);
    SeekBar s = new SeekBar(this);
    s.setMax(max - min);
    s.setProgress(value - min);
    s.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
      @Override public void onProgressChanged(SeekBar b, int p, boolean user) {
        int v = p + min;
        t.setText(label + ": " + v + unit);
        if (which < 3) editDelta[which] = v;
        else if (which == 3) editFade = v;
        else editSpeedPct = v;
      }
      @Override public void onStartTrackingTouch(SeekBar b) {}
      @Override public void onStopTrackingTouch(SeekBar b) {}
    });
    box.addView(t);
    box.addView(s);
    return box;
  }

  private void chooseClip() {
    String[] names = new String[editClips.length];
    for (int i = 0; i < names.length; i++) names[i] = clipLabel(i);
    Immersive.show(new android.app.AlertDialog.Builder(this).setTitle(t(R.string.studio_e_anim)).setItems(names, (d, i) -> {
      editClip = i;
      editFrom = 0;
      editTo = clipLast();
      editDelta[0] = editDelta[1] = editDelta[2] = 0;
      preview();
      showTab(3);
    }).create());
  }

  private void chooseBone() {
    int[] parts = StudioBridge.editParts(clipEntry(), false);
    int[] moves = StudioBridge.editParts(clipEntry(), true);
    boolean root = false;
    for (int p : moves) root |= p == 0;
    List<Integer> list = new ArrayList<>();
    for (int k = 0; k < IK_ENDS; k++) list.add(-10 - k);
    if (root) list.add(-1);
    for (int p : parts) list.add(p);
    String[] names = new String[list.size()];
    for (int i = 0; i < names.length; i++) names[i] = boneName(list.get(i));
    Immersive.show(new android.app.AlertDialog.Builder(this).setTitle(t(R.string.studio_e_bone)).setItems(names, (d, i) -> {
      editPart = list.get(i);
      editDelta[0] = editDelta[1] = editDelta[2] = 0;
      showTab(3);
    }).create());
  }

  private void chooseWeaponPoses() {
    String[] names = new String[LEON_WEAPONS.length];
    for (int i = 0; i < names.length; i++) names[i] = weaponWord(LEON_WEAPONS[i][1]);
    Immersive.show(new android.app.AlertDialog.Builder(this).setTitle(t(R.string.studio_w_weapon)).setItems(names, (d, i) -> {
      String stem = LEON_WEAPONS[i][0];
      // the disc's archive: the poses the game reads (a pack's model mod keeps the weapon's own motions)
      String rel = discFile("em/" + stem + ".drs");
      String path = rel == null ? null : files.path(rel);
      if (path == null) { toast(t(R.string.studio_e_not_on, stem)); return; }
      String r = StudioBridge.editAddWeaponPoses(path, Integer.parseInt(stem.substring(3)));
      if (r.startsWith("!")) { toast(r.substring(1)); return; }
      editClips = StudioBridge.editClips();
      toast(r.equals("0") ? t(R.string.studio_e_poses_there, weaponWord(LEON_WEAPONS[i][1]))
          : t(R.string.studio_e_poses_added, weaponWord(LEON_WEAPONS[i][1]), r));
      showTab(3);
    }).create());
  }

  private void openEdit(String path, String name) {
    String why = path == null ? "cannot be read" : StudioBridge.editOpen(path);
    if (!why.isEmpty()) { toast(name + ": " + why); return; }
    editName = name.contains(" · ") ? name.substring(name.lastIndexOf(" · ") + 3) : name;
    editClips = StudioBridge.editClips();
    editClip = editClips.length > 0 ? 0 : -1;
    editFrom = 0;
    editTo = -1;
    editDelta[0] = editDelta[1] = editDelta[2] = 0;
    editKeys.clear();
    toast(t(R.string.studio_e_opened, name, editClips.length));
    preview();
    showTab(3);
  }

  // the edited archive on the model (cache/edit_preview.dat), the chosen animation playing
  private void preview() {
    if (editClip < 0 || !modelLoaded) return;
    String why = StudioBridge.editPreview(new java.io.File(getCacheDir(), "edit_preview.dat").getPath(), clipEntry());
    if (!why.isEmpty()) { toast(why); return; }
    length = StudioBridge.motionLength();
    if (frame > length) frame = 0;
    updateWeapon();
    info.setText(viewInfo() + " · " + clipLabel(editClip));
  }

  // ---- actions
  // an archive opened shows its whole model at once, as the game puts it together (DevJunior, 19.11.2026: "the models
  // should open complete, easily")
  private void openArchive(String rel, String name) {
    String path = files.path(rel);
    String why = path == null ? "cannot be read" : StudioBridge.openArchive(path, name);
    if (!why.isEmpty()) {
      toast(name + ": " + why);
      return;
    }
    archivePath = rel;
    archiveName = name;
    viewFile = name;
    loadComplete();
  }

  private void loadComplete() {
    String why = StudioBridge.loadComplete();
    shownWeapon = "";
    highlighted = -1;
    if (!why.isEmpty()) {
      toast(archiveName + ": " + why);
      modelLoaded = false;
      showTab(0);
      return;
    }
    modelLoaded = true;
    length = 0;
    frame = 0;
    title.setText(archiveName);
    updateInfo();
    frameModel();
    showTab(0);
  }

  private void loadModel(int index, String label) {
    String why = StudioBridge.loadModel(index, -1);
    shownWeapon = "";
    highlighted = -1;
    if (!why.isEmpty()) {
      toast(label + ": " + why);
      return;
    }
    modelLoaded = true;
    length = 0;
    frame = 0;
    title.setText(archiveName + " · " + label + " alone");
    updateInfo();
    frameModel();
    showTab(0);
  }

  private void pickMotion(int clip, String label) {
    String why = StudioBridge.setMotion(clip);
    if (!why.isEmpty()) {
      toast(label + ": " + why);
      return;
    }
    frame = 0;
    length = StudioBridge.motionLength();
    playing = true;
    play.setText(t(R.string.studio_v_pause));
    updateInfo();
    info.setText(info.getText() + (clip >= 0 ? " · " + label : ""));
  }

  private void updateInfo() { info.setText(viewInfo()); }

  // ---- files (below the game's folder game/, StudioFiles)
  // the archives of the source: rel, file name, pack name ("" none), size
  private List<String[]> archives() {
    List<String[]> out = new ArrayList<>();
    files.lastError = "";
    if (source.equals("mods")) {
      for (StudioFiles.Item p : files.list("mods")) {
        if (!p.dir) continue;
        collect("mods/" + p.name + "/em", p.name, out);
        collect("mods/" + p.name + "/files/em", p.name, out);
      }
    } else {
      collect(source + "/files/em", "", out);
      collect(source + "/files/etc", "", out);  // the core (etc/core.das: the HUD's textures), under "Other"
      // the game's fonts (DevJunior, 26.11.2026: the inventory in the game's own letters), under "Other" to save a copy
      collect(source + "/files/Font", "", out);
      collect(source + "/files/font", "", out);
    }
    List<String[]> kept = new ArrayList<>();
    for (String[] f : out) {
      String n = f[1].toLowerCase(Locale.ROOT);
      boolean pl = n.startsWith("pl"), em = n.startsWith("em"), wep = n.startsWith("wep");
      if (kind.equals("all") || (kind.equals("pl") && pl) || (kind.equals("em") && em) || (kind.equals("wep") && wep)
          || (kind.equals("other") && !pl && !em && !wep)) kept.add(f);
    }
    return kept;
  }

  private void collect(String dir, String pack, List<String[]> out) {
    for (StudioFiles.Item f : files.list(dir)) {
      String n = f.name.toLowerCase(Locale.ROOT);
      if (!f.dir && (n.endsWith(".drs") || n.endsWith(".das") || n.endsWith(".fnt"))) {
        out.add(new String[] {dir + "/" + f.name, f.name, pack, String.valueOf(f.size)});
      }
    }
  }

  private String discFile(String rel) {
    for (String disc : new String[] {"disc1", "disc2"}) {
      String r = disc + "/files/" + rel;
      if (files.size(r) >= 0) return r;
    }
    return null;
  }

  // the mod packs' animation archives (melee/*.dat: moves, reactions, finishers, kicks): rel, label
  private List<String[]> packMotions() {
    List<String[]> out = new ArrayList<>();
    for (StudioFiles.Item p : files.list("mods")) {
      if (!p.dir) continue;
      for (StudioFiles.Item f : files.list("mods/" + p.name + "/melee")) {
        if (!f.dir && f.name.toLowerCase(Locale.ROOT).endsWith(".dat")) {
          out.add(new String[] {"mods/" + p.name + "/melee/" + f.name, p.name + " · " + f.name});
        }
      }
    }
    return out;
  }

  // ---- the look
  private int dp(float v) {
    return Math.round(TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v, getResources().getDisplayMetrics()));
  }

  private TextView text(String s, float sp, int color, boolean bold) {
    TextView t = new TextView(this);
    t.setText(s);
    t.setTextSize(sp);
    t.setTextColor(color);
    if (bold) t.setTypeface(t.getTypeface(), android.graphics.Typeface.BOLD);
    return t;
  }

  private TextView note(String s) {
    TextView t = text(s, 12, DIM, false);
    t.setPadding(dp(2), dp(6), dp(2), dp(8));
    return t;
  }

  private GradientDrawable round(int color, int stroke) {
    GradientDrawable g = new GradientDrawable();
    g.setColor(color);
    g.setCornerRadius(dp(12));
    if (stroke != 0) g.setStroke(dp(1), stroke);
    return g;
  }

  private Button pill(String s, boolean on) {
    Button b = new Button(this);
    b.setText(s);
    b.setAllCaps(false);
    b.setTextSize(13);
    b.setPadding(dp(12), 0, dp(12), 0);
    b.setMinHeight(0);
    b.setMinimumHeight(0);
    b.setMinWidth(0);
    b.setMinimumWidth(0);
    style(b, on);
    return b;
  }

  private void style(Button b, boolean on) {
    b.setSelected(on);
    b.setTextColor(on ? 0xFF15171B : TEXT);
    b.setBackground(round(on ? ACCENT : CARD, on ? 0 : 0xFF2C313A));
  }

  // an RE4 Remake outfit in the list: the mod's own preview picture (pic.jpg of the variant, else of the base) above
  // its colours as squares ("#RRGGBB,...", the first its main one); null with neither
  private final java.util.Map<String, android.graphics.Bitmap> previewCache = new java.util.HashMap<>();

  private android.graphics.drawable.Drawable outfitLook(String folders, String colours) {
    android.graphics.Bitmap pic = null;
    String[] dirs = folders.split("\n");
    for (int i = dirs.length - 1; i >= 0 && pic == null; i--) {
      for (String ext : new String[] {".jpg", ".png", ".jpeg"}) {
        java.io.File f = new java.io.File(dirs[i], "_preview" + ext);
        if (!f.isFile()) continue;
        String key = f.getAbsolutePath();
        pic = previewCache.get(key);
        if (pic == null) {
          android.graphics.BitmapFactory.Options o = new android.graphics.BitmapFactory.Options();
          o.inSampleSize = 4;  // a thumbnail
          pic = android.graphics.BitmapFactory.decodeFile(key, o);
          if (pic != null) previewCache.put(key, pic);
        }
        if (pic != null) break;
      }
    }
    android.graphics.Bitmap sw = colours == null || colours.isEmpty() ? null : swatchBitmap(colours);
    if (pic == null && sw == null) return null;
    int picH = dp(72), picW = pic == null ? 0 : Math.round(picH * pic.getWidth() / (float) Math.max(1, pic.getHeight()));
    int w = Math.max(picW, sw == null ? 0 : sw.getWidth()), h = (pic == null ? 0 : picH) + (sw == null ? 0 : sw.getHeight())
        + (pic != null && sw != null ? dp(6) : 0);
    android.graphics.Bitmap bm = android.graphics.Bitmap.createBitmap(w, h, android.graphics.Bitmap.Config.ARGB_8888);
    android.graphics.Canvas cv = new android.graphics.Canvas(bm);
    if (pic != null) {
      cv.drawBitmap(pic, null, new android.graphics.Rect(0, 0, picW, picH),
          new android.graphics.Paint(android.graphics.Paint.FILTER_BITMAP_FLAG));
    }
    if (sw != null) cv.drawBitmap(sw, 0, pic == null ? 0 : picH + dp(6), null);
    return new android.graphics.drawable.BitmapDrawable(getResources(), bm);
  }

  // an outfit's colours as squares side by side ("#RRGGBB,..."), the first (its main one) the largest
  private android.graphics.Bitmap swatchBitmap(String colours) {
    String[] c = colours.split(",");
    int big = dp(30), small = dp(18), gap = dp(4);
    int w = big + (c.length - 1) * (small + gap);
    android.graphics.Bitmap bm = android.graphics.Bitmap.createBitmap(w, big, android.graphics.Bitmap.Config.ARGB_8888);
    android.graphics.Canvas cv = new android.graphics.Canvas(bm);
    android.graphics.Paint fill = new android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG);
    android.graphics.Paint edge = new android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG);
    edge.setStyle(android.graphics.Paint.Style.STROKE);
    edge.setStrokeWidth(dp(1));
    edge.setColor(0x66FFFFFF);
    float x = 0;
    for (int i = 0; i < c.length; i++) {
      int side = i == 0 ? big : small;
      float top = (big - side) / 2f;
      try {
        fill.setColor(android.graphics.Color.parseColor(c[i].trim()));
      } catch (IllegalArgumentException e) {
        continue;
      }
      android.graphics.RectF r = new android.graphics.RectF(x, top, x + side, top + side);
      cv.drawRoundRect(r, dp(4), dp(4), fill);
      cv.drawRoundRect(r, dp(4), dp(4), edge);
      x += side + gap;
    }
    return bm;
  }

  private Button card(String head, String detail) {
    Button b = new Button(this);
    b.setAllCaps(false);
    b.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
    b.setText(detail.isEmpty() ? head : head + "\n" + detail);
    b.setTextSize(13);
    b.setTextColor(TEXT);
    b.setPadding(dp(14), dp(10), dp(14), dp(10));
    b.setBackground(round(CARD, 0xFF2C313A));
    return b;
  }

  private void toggle(LinearLayout row, String label, int bit) {
    Button b = pill(label, (flags & bit) != 0);
    b.setOnClickListener(v -> {
      flags ^= bit;
      style(b, (flags & bit) != 0);
    });
    row.addView(b, chip());
  }

  private LinearLayout row() {
    LinearLayout r = new LinearLayout(this);
    r.setOrientation(LinearLayout.HORIZONTAL);
    r.setGravity(Gravity.CENTER_VERTICAL);
    r.setPadding(0, dp(2), 0, dp(4));
    return r;
  }

  private LinearLayout.LayoutParams chip() {
    LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, dp(34));
    lp.setMargins(0, 0, dp(6), 0);
    return lp;
  }

  private LinearLayout.LayoutParams item() {
    LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
        ViewGroup.LayoutParams.WRAP_CONTENT);
    lp.setMargins(0, dp(3), 0, dp(3));
    return lp;
  }

  private void toast(String s) {
    Log.i(TAG, s);
    Toast.makeText(this, s, Toast.LENGTH_SHORT).show();
  }

  // Android's buttons lay over the left panel (DevJunior's screenshot, 01.01.2027): hidden as in the game, a swipe from
  // the edge shows them for a moment; asked again whenever the window gets the focus back (file picker, a dialog)
  @Override public void onWindowFocusChanged(boolean focus) {
    super.onWindowFocusChanged(focus);
    if (focus) Immersive.apply(getWindow());
  }

  @Override protected void onResume() {
    super.onResume();
    view.onResume();
    lastNanos = 0;
    // back from the game app's StudioWakeActivity (StudioFiles.wake): its files now
    if (files != null && !files.lastError.isEmpty() && !busy) {
      if (!udasFiles.isEmpty()) listSkins();
      showTab(tab);
    }
  }

  @Override protected void onPause() {
    autosaveNow();
    view.onPause();
    super.onPause();
  }

  @Override protected void onDestroy() {
    main.removeCallbacks(ticker);
    if (files != null) files.close();
    super.onDestroy();
  }
}
