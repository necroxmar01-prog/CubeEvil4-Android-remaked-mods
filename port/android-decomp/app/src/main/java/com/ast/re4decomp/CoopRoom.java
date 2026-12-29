package com.ast.re4decomp;

import java.io.IOException;
import java.util.Locale;
import java.util.concurrent.Executor;

/**
 * Two players meet by a short code (DevJunior, 26.12.2026: "la función de códigos para jugar en linea como en halo recompiled
 * OpenCE"): the host's phone opens a room at the server (port/shop/worker.js, /v1/rooms) and shows its six letters, the other one
 * types them, and the server hands each the other's long code (TwoPlayers.code, its network address). The core connects the two
 * directly, as with the long codes entered by hand; nothing of the game goes through the server.
 *
 * All of it on one thread (the app's main one: tick(), once or twice a second, also with the window closed); only the server's
 * calls run on `worker`, one at a time.
 */
final class CoopRoom {
  /** The server's "no" in one word: no-room, room-full, own-room, blocked, too-many, clock ... */
  static final class No extends IOException {
    final String type;
    No(String type) { super(type); this.type = type; }
  }

  interface Server {
    /** Opens a room: its letters; `wanted` those of the room from before, "" any. */
    String open(String link, String wanted) throws IOException;
    /** Goes in: the host's long code. */
    String enter(String code, String link) throws IOException;
    /** Tells the own long code: the other one's, "" while nobody is there. */
    String keep(String code, String link) throws IOException;
    void leave(String code) throws IOException;
  }

  interface Net {
    /** This device's long code, "" while it is not known. */
    String link();
    boolean call(String link);
    boolean together();
  }

  static final int NONE = 0, HOST = 1, JOIN = 2;
  static final int LETTERS = 6;
  private static final String ALPHABET = "23456789ABCDEFGHJKMNPQRSTVWXYZ";

  private final Server server;
  private final Net net;
  private final Executor worker, main;
  private int role, turn;
  /** Host: the room's letters once it is open. Join: the letters typed. */
  private String code = "", called = "", problem = "";
  private boolean in, busy, offline, again;
  /** Host, going back to a game: the letters the other one knows. */
  private String wanted = "";
  private long next, since = -1, lastTick;
  private int misses;

  CoopRoom(Server server, Net net, Executor worker, Executor main) {
    this.server = server; this.net = net; this.worker = worker; this.main = main;
  }

  /** "k7m-4px", "K7M 4PX" or a message with nothing else in it: "K7M4PX"; "" when it is no code. */
  static String normal(String text) {
    StringBuilder b = new StringBuilder();
    for (char c : (text == null ? "" : text).toUpperCase(Locale.ROOT).toCharArray()) {
      if (c == '-' || c == '\u2013' || Character.isWhitespace(c)) continue;
      if (ALPHABET.indexOf(c) < 0) return "";
      b.append(c);
    }
    return b.length() == LETTERS ? b.toString() : "";
  }

  /** "K7M4PX" to "K7M-4PX". */
  static String pretty(String code) { return code.length() == LETTERS ? code.substring(0, 3) + "-" + code.substring(3) : code; }

  int role() { return role; }
  /** Host: the letters to give away, "" while the room is not open. */
  String code() { return role == HOST ? code : ""; }
  /** Join: the letters on their way or in use. */
  String wanted() { return role == JOIN ? code : ""; }
  /** Join: in the host's room. */
  boolean in() { return in; }
  /** The server's last word against it, "" none; the room is given up. */
  String problem() { return problem; }
  /** The server does not answer; it is asked again. */
  boolean offline() { return offline; }

  void host() { host(""); }

  /** The room of the game from before again, with the letters the other one has ("" none). */
  void host(String letters) { begin(HOST, ""); wanted = normal(letters); }

  /** Back into the host's room, who may come back later: a room that is not there yet is waited for. */
  boolean joinAgain(String text) {
    if (!join(text)) return false;
    again = true;
    return true;
  }

  /** false: that is no code. */
  boolean join(String text) {
    String letters = normal(text);
    if (letters.isEmpty()) return false;
    begin(JOIN, letters);
    return true;
  }

  private void begin(int role, String code) {
    stop();
    this.role = role;
    this.code = code;
  }

  /** Off: the server forgets the room (the host's) or this phone in it. */
  void stop() {
    final String left = role == HOST || in ? code : "";
    turn++;
    role = NONE;
    code = called = problem = wanted = "";
    in = busy = offline = again = false;
    next = 0;
    misses = 0;
    since = -1;
    if (left.isEmpty()) return;
    worker.execute(() -> { try { server.leave(left); } catch (IOException | RuntimeException e) { /* it forgets the room by itself */ } });
  }

  private interface Ask { String run() throws IOException; }

  /** `now` in ms, of a clock that only goes on. */
  void tick(long now) {
    lastTick = now;
    if (role == JOIN && !busy && next == Long.MAX_VALUE && !net.together()) {
      // the host's room is gone and now he is too: he may come back with the same letters
      in = false;
      again = true;
      next = now;
      since = now;
    }
    if (role == NONE || busy || now < next) return;
    final String link = net.link();
    if (link.isEmpty()) return;  // (the own address is still being asked for)
    if (since < 0) since = now;
    if (role == HOST && code.isEmpty()) {
      final String same = wanted;
      ask(now, () -> server.open(link, same), got -> code = wanted = got);
    } else if (role == JOIN && !in) {
      final String letters = code;
      ask(now, () -> server.enter(letters, link), got -> { in = true; called = ""; call(got); });
    } else {
      final String letters = code;
      ask(now, () -> server.keep(letters, link), this::call);
    }
  }

  private void call(String link) {
    // (while the two are together a new address is the core's own matter)
    if (link.isEmpty() || link.equals(called) || net.together()) return;
    if (net.call(link)) called = link;
  }

  private interface Got { void run(String text); }

  private void ask(final long now, final Ask ask, final Got then) {
    final int mine = turn;
    final boolean opening = role == HOST && code.isEmpty();
    busy = true;
    worker.execute(() -> {
      String text = null, no = null;
      try { text = ask.run(); }
      catch (No e) { no = e.type; }
      catch (IOException | RuntimeException e) { /* offline */ }
      final String got = text, refused = no;
      main.execute(() -> {
        if (mine != turn) {
          // stopped while the room was being opened: it is not left standing
          if (opening && got != null) worker.execute(() -> { try { server.leave(got); } catch (IOException | RuntimeException e) { /* gone by itself */ } });
          return;
        }
        busy = false;
        offline = got == null && refused == null;
        next = now + pause(now);
        if (got != null) then.run(got);
        else if (refused != null) refused(refused);
      });
    });
  }

  private void refused(String type) {
    if (type.equals("no-room") && (net.together() || role == HOST)) {
      // the host's room ran out while the phone slept: a new one with a new code; together: it is not needed any more
      if (role == HOST) code = "";
      else next = Long.MAX_VALUE;
      return;
    }
    if (type.equals("no-room") && role == JOIN && (again || in)) {
      in = false;
      again = true;
      next = Math.max(next, lastTick + 5_000);  // (30 tries an hour are allowed for letters that lead nowhere)
      if (++misses > 5) next = lastTick + 60_000 * 2;
      return;
    }
    if (type.startsWith("http-") || type.equals("server")) { offline = true; return; }
    stop();
    problem = type;
  }

  /** Quick while the other one is about to come, seldom after that. */
  private long pause(long now) {
    if (net.together()) return 60_000;
    if (offline) return 5_000;
    long waited = now - since;
    return waited < 180_000 ? 2_000 : waited < 900_000 ? 5_000 : 20_000;
  }
}
