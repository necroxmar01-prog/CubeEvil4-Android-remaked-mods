package com.ast.re4decomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.LayerDrawable;
import android.graphics.drawable.StateListDrawable;
import android.text.InputType;
import android.view.Gravity;
import android.view.View;
import android.view.inputmethod.EditorInfo;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

/**
 * Two players in one window (DevJunior, 26.12.2026, his picture; from the title's row of its own or the app menu): on the left the
 * connection, host or join, the code and the mods to share; on the right who one is, the other player and how the connection stands,
 * read again each second. It only shows; CoreActivity does, and it goes on with the window closed. What the core does not know is
 * not made up: the other one's character is chosen on his own device. The app menu's page (CoreMenu.twoPlayers) keeps the rest:
 * Ashley's look, the long codes by hand, the app for the other phone.
 */
final class CoopScreen extends AppWindow {
  interface Host {
    boolean internet();
    /** The role now (TwoPlayers.OFF, HOST, JOIN) and the connection's kind; the kind is kept. */
    void choose(int role, boolean internet);
    /** The short codes; null: this build knows no server. */
    CoopRoom room();
    int state();
    TwoPlayers.Mods mods();
    int shared();
    void chooseShared(Runnable then);
    void share(String text);
    /** The character's place in CHARACTERS. */
    int character();
    void character(int index);
    /** TwoPlayers.READY_LAST ... START. */
    void room(int command);
    /** What one begins with (TwoPlayers.BEGIN_LAST ...). */
    int begin();
    void begin(int what);
    /** The place the two were at is noted. */
    boolean hasPlace();
    /** A game to go back to, and back: the same role, connection and letters. */
    boolean hasBack();
    void goBack();
    /** Back to the game, the app menu too. */
    void game();
    /** The app menu's page with the rest. */
    void more();
    void closed();
  }

  /** As on the CHEATS page (CoreMenu.playerCharacter): the names and their values in the cheats' bits. */
  static final String[] CHARACTERS = {"Leon S. Kennedy", "Ada Wong", "HUNK", "Jack Krauser", "Albert Wesker"};
  static final int[] CHARACTER_VALUES = {0, 2, 3, 4, 5};
  private static final int GOLD_FILL = 0xff3a3521;

  private final Host host;
  private final LinearLayout columns, left, right, codeBox, codeButtons;
  private final LinearLayout[] cards = new LinearLayout[4];
  private final TextView[] ticks = new TextView[4];
  private final TextView codeTitle, code, codeLine, letters, who, second, secondLine, state, delay, info;
  private final Button share, copy, type, mods, go, begin;
  private final LinearLayout lobby;
  private final TextView goLine, hints;
  private long lookingSince;
  private int character;
  private boolean warned, characterChanged, goingBack;

  CoopScreen(Activity activity, String version, Host host) {
    super(activity);
    this.host = host;
    character = host.character();
    LinearLayout root = column();
    root.setPadding(dp(14), dp(8), dp(14), dp(6));
    root.setBackground(shape(PANEL, BORDER, 10));

    LinearLayout head = row();
    head.addView(button(s(R.string.ingame_return), 15, v -> dismiss()));
    TextView title = text(s(R.string.ingame_coop_title) + " · CubeEvil4 by Andiweli&DevParalax", 17, CoreMenu.INK, true);
    title.setMaxLines(2);
    title.setPadding(dp(12), 0, dp(10), 0);
    head.addView(title, new LinearLayout.LayoutParams(0, -2, 1));
    if (version != null) head.addView(text("v" + version, 13, CoreMenu.MUTED, false));
    LinearLayout.LayoutParams end = new LinearLayout.LayoutParams(-2, -2);
    end.setMarginStart(dp(12));
    head.addView(button(s(R.string.ingame_back), 15, v -> toGame()), end);
    root.addView(head, new LinearLayout.LayoutParams(-1, -2));
    line(root, 6, 6);

    columns = row();
    columns.setGravity(Gravity.TOP);
    left = column();
    right = column();

    // ---- the connection, the role, the code, the mods ----
    left.addView(heading(R.string.ingame_coop_mode));
    pair(card(0, "📶", R.string.ingame_two_lan, R.string.ingame_coop_lan_line, v -> connection(false)),
        card(1, "🌐", R.string.ingame_two_internet, R.string.ingame_coop_far_line, v -> connection(true)));
    pair(card(2, "🏠", R.string.ingame_two_host, R.string.ingame_coop_host_line, v -> role(TwoPlayers.HOST)),
        card(3, "🔗", R.string.ingame_two_join, R.string.ingame_coop_join_line, v -> role(TwoPlayers.JOIN)));
    codeBox = row();
    codeBox.setPadding(dp(12), dp(6), dp(12), dp(8));
    codeBox.setBackground(shape(0xff121614, CoreMenu.GOLD, 6));
    codeTitle = text("", 12, CoreMenu.MUTED, false);
    code = text("", 26, CoreMenu.GOLD, true);
    code.setIncludeFontPadding(false);
    code.setLetterSpacing(.12f);
    code.setTextDirection(View.TEXT_DIRECTION_LTR);  // (it reads from left to right in every language)
    codeLine = text("", 12, CoreMenu.INK, false);
    codeButtons = column();
    share = button(s(R.string.ingame_two_code_share), 13, v -> give(false));
    copy = button(s(R.string.ingame_two_code_copy), 13, v -> give(true));
    type = button(s(R.string.ingame_coop_type_go), 13, v -> askCode());
    for (Button b : new Button[] {share, copy, type}) {
      LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(-1, -2);
      if (b == copy) at.topMargin = dp(5);
      codeButtons.addView(b, at);
    }
    LinearLayout said = column();
    said.addView(codeTitle); said.addView(code, new LinearLayout.LayoutParams(-1, -2)); said.addView(codeLine);
    LinearLayout.LayoutParams saidAt = new LinearLayout.LayoutParams(0, -2, 1);
    saidAt.setMarginEnd(dp(10));
    codeBox.addView(said, saidAt);
    codeBox.addView(codeButtons, new LinearLayout.LayoutParams(-2, -2));
    left.addView(codeBox, below(6));
    mods = button("", 13, v -> host.chooseShared(this::countShared));
    Button more = button(s(R.string.ingame_coop_more), 13, v -> { tellCharacter(); dismiss(); host.more(); });
    LinearLayout rest = row();
    LinearLayout.LayoutParams wide = new LinearLayout.LayoutParams(0, -2, 1);
    wide.setMarginEnd(dp(8));
    rest.addView(mods, wide);
    rest.addView(more, new LinearLayout.LayoutParams(-2, -2));
    left.addView(rest, below(6));

    // ---- ready, and off (DevJunior, 27.12.2026: "tengas el botón de iniciar partida cuando estés listo y los demás también") ----
    // (a bar of its own under the lists: below the code it was off the screen)
    lobby = row();
    lobby.setPadding(dp(12), dp(5), dp(6), dp(5));
    lobby.setBackground(shape(0xff121614, CoreMenu.GOLD, 6));
    go = button("", 17, v -> go());
    begin = button("", 13, v -> { host.begin((host.begin() + 1) % (host.hasPlace() ? 3 : 2)); if ((host.state() & TwoPlayers.READY) != 0) ready(); refresh(); });
    goLine = text("", 12, CoreMenu.MUTED, false);
    LinearLayout.LayoutParams lineAt = new LinearLayout.LayoutParams(0, -2, 1);
    lineAt.setMarginEnd(dp(8));
    lobby.addView(goLine, lineAt);
    lobby.addView(begin, new LinearLayout.LayoutParams(-2, -2));
    LinearLayout.LayoutParams goAt = new LinearLayout.LayoutParams(-2, dp(44));
    goAt.setMarginStart(dp(6));
    go.setMinWidth(dp(150));
    lobby.addView(go, goAt);

    // ---- the players and the connection ----
    right.addView(heading(R.string.ingame_coop_players));
    LinearLayout me = row();
    me.setPadding(dp(10), dp(6), dp(10), dp(6));
    me.setBackground(shape(SURFACE, BORDER, 6));
    letters = text("", 22, CoreMenu.GOLD, true);
    letters.setGravity(Gravity.CENTER);
    letters.setBackground(shape(0xff121614, CoreMenu.GOLD, 24));
    me.addView(letters, new LinearLayout.LayoutParams(dp(48), dp(48)));
    LinearLayout name = column();
    name.addView(text(s(R.string.ingame_cheat_character), 11, CoreMenu.MUTED, false));
    who = text("", 15, CoreMenu.INK, true);
    name.addView(who);
    LinearLayout.LayoutParams nameAt = new LinearLayout.LayoutParams(0, -2, 1);
    nameAt.setMargins(dp(10), 0, dp(6), 0);
    me.addView(name, nameAt);
    Button before = button("‹", 20, v -> step(-1)), after = button("›", 20, v -> step(1));
    before.setContentDescription("L1"); after.setContentDescription("R1");
    LinearLayout.LayoutParams stepAt = new LinearLayout.LayoutParams(dp(44), -2);
    stepAt.setMarginStart(dp(6));
    me.addView(before, new LinearLayout.LayoutParams(dp(44), -2));
    me.addView(after, stepAt);
    right.addView(me, below(4));

    LinearLayout other = box();
    other.addView(text(s(R.string.ingame_coop_second), 11, CoreMenu.MUTED, false));
    second = text("", 15, CoreMenu.INK, true);
    secondLine = text("", 12, CoreMenu.MUTED, false);
    other.addView(second); other.addView(secondLine);
    right.addView(other, below(6));

    LinearLayout how = box();
    how.addView(text(s(R.string.ingame_two_connection), 11, CoreMenu.MUTED, false));
    state = text("", 14, CoreMenu.GOLD, false);
    state.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
    delay = text("", 12, CoreMenu.MUTED, false);
    how.addView(state); how.addView(delay);
    right.addView(how, below(6));
    info = text(s(R.string.ingame_coop_info), 12, 0xffd0d4c8, false);
    right.addView(info, below(8));

    ScrollView scroll = new ScrollView(activity);
    scroll.setFocusable(false);
    scroll.setVerticalScrollBarEnabled(false);
    scroll.addView(columns, new ScrollView.LayoutParams(-1, -2));
    root.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));
    line(root, 4, 4);
    root.addView(lobby, below(6));
    hints = text(s(R.string.ingame_coop_hints), 12, CoreMenu.MUTED, false);
    hints.setGravity(Gravity.CENTER);
    root.addView(hints, new LinearLayout.LayoutParams(-1, -2));
    setContentView(root);
    arrange(true);
    setOnDismissListener(d -> {
      gone = true;
      main.removeCallbacksAndMessages(null);
      tellCharacter();
      host.closed();
    });
    countShared();
    refresh();
    main.postDelayed(new Runnable() {
      @Override public void run() {
        if (gone) return;
        refresh();
        main.postDelayed(this, TwoPlayers.together(host.state()) ? 400 : 1000);
      }
    }, 1000);
  }

  // ---- what it shows ----

  private void countShared() { mods.setText(s(R.string.ingame_two_mods) + ": " + host.shared()); }

  void refresh() {
    if (gone) return;
    final int role = TwoPlayers.chosen(), now = host.state();
    final boolean far = host.internet(), together = TwoPlayers.together(now);
    final CoopRoom room = host.room();
    final boolean[] on = {!far, far, role == TwoPlayers.HOST, role == TwoPlayers.JOIN};
    for (int i = 0; i < cards.length; i++) {
      cards[i].setSelected(on[i]);
      ticks[i].setVisibility(on[i] ? View.VISIBLE : View.INVISIBLE);
    }
    // the code: over the internet only, and with a role chosen
    codeBox.setVisibility(far && role != TwoPlayers.OFF ? View.VISIBLE : View.GONE);
    final boolean hosts = role == TwoPlayers.HOST, codes = room != null;
    final String mine = codes ? room.code() : "", theirs = !codes || room.wanted().isEmpty() ? typed : room.wanted();
    codeTitle.setText(hosts ? R.string.ingame_coop_your_code : R.string.ingame_coop_their_code);
    code.setText(!codes ? "" : hosts ? (mine.isEmpty() ? "···" : CoopRoom.pretty(mine)) : theirs.isEmpty() ? "– – –" : CoopRoom.pretty(theirs));
    code.setVisibility(codes ? View.VISIBLE : View.GONE);
    codeLine.setText(!codes ? R.string.ingame_two_need_code : hosts ? R.string.ingame_coop_give : R.string.ingame_coop_type);
    share.setVisibility(codes && hosts ? View.VISIBLE : View.GONE);
    copy.setVisibility(codes && hosts ? View.VISIBLE : View.GONE);
    share.setEnabled(!mine.isEmpty()); copy.setEnabled(!mine.isEmpty());
    type.setVisibility(codes && !hosts ? View.VISIBLE : View.GONE);
    codeButtons.setVisibility(codes ? View.VISIBLE : View.GONE);

    who.setText(CHARACTERS[character]);
    letters.setText(ShopScreen.letters(CHARACTERS[character]));
    second.setText(together ? R.string.ingame_coop_here : role == TwoPlayers.OFF ? R.string.ingame_coop_nobody : R.string.ingame_coop_waiting);
    second.setTextColor(together ? GREEN_INK : CoreMenu.INK);
    final boolean here = (now & TwoPlayers.HERE) != 0, there = together && (now & TwoPlayers.THERE) != 0;
    final boolean ready = (now & TwoPlayers.READY) != 0, his = together && (now & TwoPlayers.HIS_READY) != 0;
    // (looking on the same Wi-Fi: this device's address, above the long texts that scroll)
    final String at = together || far || role == TwoPlayers.OFF ? "" : TwoPlayers.here();
    if (!at.isEmpty()) secondLine.setText(s(R.string.ingame_two_here, at));
    else secondLine.setText(!together ? R.string.ingame_coop_second_line : there ? R.string.ingame_lobby_he_plays
        : his ? R.string.ingame_lobby_he_ready : R.string.ingame_lobby_he_not);
    secondLine.setTextColor(his || there ? GREEN_INK : at.isEmpty() ? CoreMenu.MUTED : CoreMenu.INK);
    final boolean back = role == TwoPlayers.OFF && !here && host.hasBack();
    lobby.setVisibility((role == TwoPlayers.OFF || here) && !back ? View.GONE : View.VISIBLE);
    begin.setVisibility(back ? View.GONE : View.VISIBLE);
    hints.setVisibility(lobby.getVisibility() == View.VISIBLE ? View.GONE : View.VISIBLE);
    info.setVisibility(together ? View.GONE : View.VISIBLE);
    if (together) codeBox.setVisibility(View.GONE);  // nobody else can come: the room for the rest
    go.setText(back ? R.string.ingame_lobby_back : there ? R.string.ingame_lobby_enter : ready && his && hosts ? R.string.ingame_lobby_start : ready ? R.string.ingame_lobby_ready_on : R.string.ingame_lobby_ready);
    go.setSelected(ready);
    begin.setText(host.begin() == TwoPlayers.BEGIN_NEW ? R.string.ingame_lobby_with_new : host.begin() == TwoPlayers.BEGIN_BACK ? R.string.ingame_lobby_with_back : R.string.ingame_lobby_with_last);
    goLine.setText(back ? R.string.ingame_lobby_back_line : there ? R.string.ingame_lobby_enter_line : !ready ? R.string.ingame_lobby_line : !his ? R.string.ingame_lobby_wait_other
        : hosts ? R.string.ingame_lobby_both : R.string.ingame_lobby_wait_host);
    if (goingBack && together && !here && (now & TwoPlayers.STARTS) == 0 && (there || hosts && his)) {
      goingBack = false;  // (both came back, or the other one never left: no more buttons)
      if (!ready) ready();
      host.room(TwoPlayers.START);
    }
    if ((now & TwoPlayers.STARTS) != 0 && !here) { toGame(); return; }  // (the title's menu does the rest by itself)
    // (DevJunior, 27.12.2026: "nunca se encontraban, seguían buscando") after a while what to look at, and this device's address
    if (role == TwoPlayers.OFF || far || !TwoPlayers.looksHere(now)) lookingSince = 0;
    else if (lookingSince == 0) lookingSince = android.os.SystemClock.uptimeMillis();
    final boolean late = lookingSince != 0 && android.os.SystemClock.uptimeMillis() - lookingSince > 15000;
    state.setText(together && !here ? s(R.string.ingame_coop_here) : late ? s(R.string.ingame_two_not_found) : told(role, far, now, room));
    final TwoPlayers.Mods m = host.mods();
    final String ms = TwoPlayers.delay(now);
    delay.setText(m != null && m.phase == TwoPlayers.MODS_LOADING
        ? s(R.string.ingame_two_mods_loading, TwoPlayers.megabytes(m.done), TwoPlayers.megabytes(m.total))
        : s(R.string.ingame_coop_delay, ms.isEmpty() ? "--" : ms));
  }

  private String told(int role, boolean far, int now, CoopRoom room) {
    if (far && room != null) {
      if (!room.problem().isEmpty()) return s(problem(room.problem()));
      if (role != TwoPlayers.OFF && !TwoPlayers.together(now)) {
        if (room.offline()) return s(R.string.ingame_coop_offline);
        if (role == TwoPlayers.HOST && TwoPlayers.needsCode(now)) return s(room.code().isEmpty() ? R.string.ingame_two_code_wait : R.string.ingame_coop_open);
        if (role == TwoPlayers.JOIN && room.role() == CoopRoom.NONE) return s(R.string.ingame_coop_type);
        if (role == TwoPlayers.JOIN && !room.in()) return s(R.string.ingame_coop_asking);
      }
    }
    int label = role == TwoPlayers.OFF ? 0 : TwoPlayers.label(now);
    return s(label == 0 ? R.string.ingame_coop_off : label);
  }

  private static int problem(String type) {
    switch (type) {
      case "no-room": return R.string.ingame_coop_no_room;
      case "room-full": return R.string.ingame_coop_full;
      case "own-room": return R.string.ingame_coop_own;
      case "too-many": return R.string.ingame_shop_later;
      case "clock": return R.string.ingame_shop_clock;
      default: return R.string.ingame_coop_denied;
    }
  }

  // ---- what is chosen ----

  /** The letters typed last, also after they were refused. */
  private String typed = "";

  private void connection(boolean internet) {
    if (internet == host.internet()) return;
    typed = "";
    host.choose(TwoPlayers.chosen(), internet);
    refresh();
  }

  /** The chosen one again: off. */
  private void role(int role) {
    typed = "";
    goingBack = false;
    boolean on = TwoPlayers.chosen() != role;
    host.choose(on ? role : TwoPlayers.OFF, host.internet());
    refresh();
    if (on && role == TwoPlayers.JOIN && host.internet() && host.room() != null) askCode();
  }

  private void give(boolean board) {
    CoopRoom room = host.room();
    if (room == null || room.code().isEmpty()) return;
    String pretty = CoopRoom.pretty(room.code());
    if (!board) { host.share(s(R.string.ingame_coop_invite, pretty)); return; }
    ClipboardManager to = (ClipboardManager) activity.getSystemService(Context.CLIPBOARD_SERVICE);
    if (to == null) return;
    to.setPrimaryClip(ClipData.newPlainText("CubeEvil4", pretty));
    Toast.makeText(activity, R.string.ingame_two_code_copied, Toast.LENGTH_SHORT).show();
  }

  /** The host's code, typed (what was copied last is there already when it is one). */
  private void askCode() {
    final EditText field = new EditText(activity);
    field.setHint("K7M-4PX");
    field.setSingleLine(true);
    field.setTextSize(24);
    field.setGravity(Gravity.CENTER);
    field.setTextDirection(View.TEXT_DIRECTION_LTR);
    field.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_CHARACTERS | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
    field.setImeOptions(EditorInfo.IME_ACTION_DONE);
    ClipboardManager board = (ClipboardManager) activity.getSystemService(Context.CLIPBOARD_SERVICE);
    ClipData clip = board == null ? null : board.getPrimaryClip();
    CharSequence copied = clip == null || clip.getItemCount() == 0 ? null : clip.getItemAt(0).coerceToText(activity);
    if (copied != null && copied.length() < 40 && !CoopRoom.normal(copied.toString()).isEmpty()) field.setText(CoopRoom.pretty(CoopRoom.normal(copied.toString())));
    field.setSelectAllOnFocus(true);
    FrameLayout around = new FrameLayout(activity);
    around.setPadding(dp(20), dp(4), dp(20), 0);
    around.addView(field);
    AlertDialog dialog = new AlertDialog.Builder(activity).setTitle(R.string.ingame_coop_their_code).setView(around)
        .setNegativeButton(R.string.ingame_cancel, null)
        .setPositiveButton(R.string.ingame_coop_connect, (d, w) -> enter(field.getText().toString())).create();
    field.setOnEditorActionListener((v, action, e) -> { dialog.dismiss(); enter(field.getText().toString()); return true; });
    Immersive.show(dialog);
    field.requestFocus();
  }

  void enter(String text) {
    CoopRoom room = host.room();
    if (gone || room == null || TwoPlayers.chosen() != TwoPlayers.JOIN) return;
    if (room.join(text)) typed = CoopRoom.normal(text);
    else Toast.makeText(activity, R.string.ingame_coop_bad_code, Toast.LENGTH_LONG).show();
    refresh();
  }

  /** Told to the game when the window closes (each change loads the room again there); one other than Leon warns once. */
  private void step(int by) {
    character = (character + by + CHARACTERS.length) % CHARACTERS.length;
    characterChanged = character != host.character();
    refresh();
    if (character == 0 || warned) return;
    warned = true;
    Immersive.show(new AlertDialog.Builder(activity).setTitle(CHARACTERS[character]).setMessage(R.string.ingame_cheat_character_warning)
        .setPositiveButton(R.string.ingame_understood, null).create());
  }

  private void tellCharacter() {
    if (characterChanged) host.character(character);
    characterChanged = false;
  }

  private void ready() { host.room(TwoPlayers.ready(host.begin())); }

  /** The large button: ready, not any more, both off, or into the other one's running game. */
  private void go() {
    int now = host.state();
    if (TwoPlayers.chosen() == TwoPlayers.OFF) {
      if (!host.hasBack()) return;
      host.goBack();
      if (host.hasPlace()) host.begin(TwoPlayers.BEGIN_BACK);
      goingBack = true;
      ready();
      refresh();
      return;
    }
    boolean together = TwoPlayers.together(now), ready = (now & TwoPlayers.READY) != 0;
    if (together && (now & TwoPlayers.THERE) != 0) { ready(); host.room(TwoPlayers.START); }
    else if (!ready) ready();
    else if (together && (now & TwoPlayers.HIS_READY) != 0 && TwoPlayers.chosen() == TwoPlayers.HOST) host.room(TwoPlayers.START);
    else host.room(TwoPlayers.READY_OFF);
    refresh();
  }

  private void toGame() { tellCharacter(); dismiss(); host.game(); }

  // ---- the window ----

  @Override protected View first() { return cards[TwoPlayers.chosen() == TwoPlayers.JOIN ? 3 : 2]; }
  @Override protected void shoulder(int by) { step(by); }
  @Override protected boolean start() { toGame(); return true; }
  @Override protected void fitted(int w) { arrange(w >= dp(600)); }

  /** The two columns side by side, or one below the other on an upright screen. */
  private void arrange(boolean beside) {
    if (columns.getChildCount() > 0 && beside == (columns.getOrientation() == LinearLayout.HORIZONTAL)) return;
    columns.removeAllViews();
    columns.setOrientation(beside ? LinearLayout.HORIZONTAL : LinearLayout.VERTICAL);
    LinearLayout.LayoutParams l = beside ? new LinearLayout.LayoutParams(0, -2, 1.15f) : new LinearLayout.LayoutParams(-1, -2);
    LinearLayout.LayoutParams r = beside ? new LinearLayout.LayoutParams(0, -2, 1) : new LinearLayout.LayoutParams(-1, -2);
    if (beside) l.setMarginEnd(dp(14)); else r.topMargin = dp(10);
    columns.addView(left, l);
    columns.addView(right, r);
  }

  private TextView heading(int id) {
    TextView v = text(s(id).toUpperCase(activity.getResources().getConfiguration().getLocales().get(0)), 13, CoreMenu.GOLD, true);
    v.setPadding(dp(2), 0, 0, dp(2));
    return v;
  }
  private LinearLayout.LayoutParams below(int above) {
    LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(-1, -2);
    at.topMargin = dp(above);
    return at;
  }
  private LinearLayout box() {
    LinearLayout v = column();
    v.setPadding(dp(12), dp(6), dp(12), dp(6));
    v.setBackground(shape(SURFACE, BORDER, 6));
    return v;
  }
  private void pair(View a, View b) {
    LinearLayout v = row();
    v.setGravity(Gravity.FILL_VERTICAL);
    LinearLayout.LayoutParams x = new LinearLayout.LayoutParams(0, -1, 1), y = new LinearLayout.LayoutParams(0, -1, 1);
    y.setMarginStart(dp(8));
    v.addView(a, x);
    v.addView(b, y);
    left.addView(v, below(left.getChildCount() == 1 ? 4 : 6));
  }

  private View card(int i, String sign, int title, int line, View.OnClickListener click) {
    LinearLayout v = row();
    v.setPadding(dp(10), dp(6), dp(8), dp(6));
    v.setMinimumHeight(dp(58));
    boolean green = i < 2;
    GradientDrawable chosen = shape(green ? GREEN : GOLD_FILL, green ? GREEN_INK : CoreMenu.GOLD, 6);
    StateListDrawable d = new StateListDrawable();
    GradientDrawable ring = new GradientDrawable();
    ring.setColor(0);
    ring.setCornerRadius(dp(6));
    ring.setStroke(dp(FocusLook.EDGE_DP), FocusLook.EDGE);
    // (focused AND chosen both have to be seen)
    d.addState(new int[] {android.R.attr.state_focused, android.R.attr.state_selected}, new LayerDrawable(new android.graphics.drawable.Drawable[] {chosen, ring}));
    d.addState(new int[] {android.R.attr.state_focused}, new LayerDrawable(new android.graphics.drawable.Drawable[] {shape(SURFACE, BORDER, 6), ring}));
    d.addState(new int[] {android.R.attr.state_pressed}, chosen);
    d.addState(new int[] {android.R.attr.state_selected}, chosen);
    d.addState(new int[0], shape(SURFACE, BORDER, 6));
    v.setBackground(d);
    v.addView(text(sign, 20, CoreMenu.GOLD, false));
    LinearLayout col = column();
    col.addView(text(s(title), 14, CoreMenu.INK, true));
    col.addView(text(s(line), 11, CoreMenu.MUTED, false));
    LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(0, -2, 1);
    at.setMargins(dp(10), 0, dp(4), 0);
    v.addView(col, at);
    ticks[i] = text("✓", 18, green ? GREEN_INK : CoreMenu.GOLD, true);
    v.addView(ticks[i]);
    v.setFocusable(true);
    v.setClickable(true);
    v.setId(View.generateViewId());
    v.setOnClickListener(click);
    v.setContentDescription(s(title) + ", " + s(line));
    cards[i] = v;
    return v;
  }
}
