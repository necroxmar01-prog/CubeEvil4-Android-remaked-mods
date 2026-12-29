package com.ast.re4decomp;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.net.URLEncoder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/** The shop's doorkeeper (port/shop/worker.js) as the app talks to it: every request signed by this phone's own key. */
final class ShopClient {
  /** The doorkeeper's "no": one of its words ("pending", "blocked", "wrong-key" ...). */
  static final class Refused extends IOException {
    final String type;
    Refused(String type) { super(type); this.type = type; }
  }

  static final class Person {
    final String id, name, model, status;
    final boolean owner;
    Person(JSONObject o) {
      id = o.optString("id"); name = o.optString("name"); model = o.optString("model"); status = o.optString("status");
      owner = o.optString("role").equals("owner");
    }
  }

  private static ShopCards.Card card(JSONObject o) {
    return new ShopCards.Card(o.optString("id"), o.optString("name"), o.optInt("version"), o.optLong("size"), o.optString("sha256"),
        o.optLong("updated"), o.optString("author"), o.optString("about"), o.optString("kind"), o.optString("picture"), o.optInt("downloads"), o.optString("details"), o.optString("shots"));
  }

  private static final String EMPTY = ShopFile.hex(ShopPacks.sha256().digest());
  private final String base;

  ShopClient(String base) { this.base = base; }

  private HttpURLConnection open(String method, String path, String bodySha) throws IOException {
    HttpURLConnection c = (HttpURLConnection) new URL(base + path).openConnection();
    c.setRequestMethod(method);
    c.setInstanceFollowRedirects(false);
    c.setConnectTimeout(15000);
    c.setReadTimeout(60000);
    c.setUseCaches(false);
    String time = String.valueOf(System.currentTimeMillis() / 1000);
    c.setRequestProperty("X-Device", ShopKeys.phoneId());
    c.setRequestProperty("X-Time", time);
    c.setRequestProperty("X-Body", bodySha);
    c.setRequestProperty("X-Sign", ShopKeys.sign((method + "\n" + path + "\n" + time + "\n" + bodySha).getBytes(StandardCharsets.UTF_8)));
    return c;
  }

  private static String text(InputStream in) throws IOException {
    if (in == null) return "";
    ByteArrayOutputStream out = new ByteArrayOutputStream();
    byte[] b = new byte[8192];
    for (int n; (n = in.read(b)) > 0 && out.size() < 1 << 20;) out.write(b, 0, n);
    return new String(out.toByteArray(), StandardCharsets.UTF_8);
  }

  private static void check(HttpURLConnection c) throws IOException {
    int code = c.getResponseCode();
    if (code >= 200 && code < 300) return;
    String type = "";
    try { type = new JSONObject(text(c.getErrorStream())).optString("type"); } catch (JSONException e) { /* no word of the shop's */ }
    c.disconnect();
    throw new Refused(type.isEmpty() ? "http-" + code : type);
  }

  private JSONObject json(String method, String path, JSONObject body) throws IOException {
    byte[] data = body == null ? null : body.toString().getBytes(StandardCharsets.UTF_8);
    HttpURLConnection c = open(method, path, data == null ? EMPTY : ShopFile.hex(ShopPacks.sha256().digest(data)));
    try {
      if (data != null) {
        c.setDoOutput(true);
        c.setRequestProperty("Content-Type", "application/json");
        c.setFixedLengthStreamingMode(data.length);
        try (OutputStream out = c.getOutputStream()) { out.write(data); }
      }
      check(c);
      try (InputStream in = c.getInputStream()) { return new JSONObject(text(in)); }
    } catch (JSONException e) {
      throw new IOException("no answer of the shop", e);
    } finally {
      c.disconnect();
    }
  }

  private static JSONObject with(String... pairs) throws IOException {
    JSONObject o = new JSONObject();
    try { for (int i = 0; i < pairs.length; i += 2) o.put(pairs[i], pairs[i + 1]); } catch (JSONException e) { throw new IOException(e); }
    return o;
  }

  Person ask(String name, String model) throws IOException {
    return new Person(json("POST", "/v1/devices", with("key", ShopKeys.publicKey(), "name", name, "model", model)));
  }

  /** null: this phone never asked. */
  Person me() throws IOException {
    try { return new Person(json("GET", "/v1/devices/me", null)); }
    catch (Refused e) { if (e.type.equals("unknown-phone")) return null; throw e; }
  }

  /** Whether anybody may in without being approved (the owner's switch). */
  boolean open() throws IOException { return json("GET", "/v1/access", null).optBoolean("open"); }
  boolean open(boolean on) throws IOException {
    try { return json("PUT", "/v1/access", new JSONObject().put("open", on)).optBoolean("open"); } catch (JSONException e) { throw new IOException(e); }
  }

  /** This phone, let in at once where the library is open to everybody: no question, and neither name nor model told. */
  Person meOrIn() throws IOException {
    Person p = me();
    return p == null && open() ? ask("Player", "") : p;
  }

  /** A build of the app itself (port/shop/app_build.sh). */
  static final class Build {
    final int build;
    final String version, sha, notes, branch, commit;
    final long size, made;
    Build(JSONObject o) {
      build = o.optInt("build"); version = o.optString("version"); sha = o.optString("sha256"); notes = o.optString("notes");
      branch = o.optString("branch"); commit = o.optString("commit_id"); size = o.optLong("size"); made = o.optLong("made");
    }
  }
  /** The newest app for this phone; null: none, or this phone is not known there. */
  Build app() throws IOException {
    if (meOrIn() == null) return null;
    Build b = new Build(json("GET", "/v1/app", null));
    return b.build > 0 && b.size > 0 && b.sha.length() == 64 ? b : null;
  }
  /** The owner's list; `open[0]` is the build everybody gets. */
  List<Build> builds(int[] open) throws IOException {
    JSONObject o = json("GET", "/v1/app/builds", null);
    JSONArray a = o.optJSONArray("builds");
    open[0] = o.optInt("public");
    List<Build> out = new ArrayList<>();
    for (int i = 0; a != null && i < a.length(); i++) if (a.optJSONObject(i) != null) out.add(new Build(a.optJSONObject(i)));
    return out;
  }
  void giveOut(int build) throws IOException {
    try { json("PUT", "/v1/app/public", new JSONObject().put("build", build)); } catch (JSONException e) { throw new IOException(e); }
  }
  /** The build's APK into `to`, checked; a damaged or stopped one is gone. */
  void app(Build b, File to, ShopPacks.Progress progress) throws IOException {
    boolean good = false;
    java.security.MessageDigest sum = ShopPacks.sha256();
    try (InputStream in = new Download("/v1/app/file?build=" + b.build, "app", b.size); OutputStream out = new java.io.FileOutputStream(to)) {
      byte[] buffer = new byte[1 << 16];
      long at = 0;
      for (int n; (n = in.read(buffer)) > 0;) {
        out.write(buffer, 0, n);
        sum.update(buffer, 0, n);
        if (!progress.at(at += n)) throw new java.io.InterruptedIOException("stopped");
      }
      if (at != b.size || !ShopFile.hex(sum.digest()).equals(b.sha)) throw new Refused("damaged");
      good = true;
    } finally {
      if (!good) to.delete();
    }
  }

  Person own(String key) throws IOException { return new Person(json("POST", "/v1/owner", with("key", key))); }

  List<Person> people() throws IOException {
    JSONArray a = json("GET", "/v1/devices", null).optJSONArray("devices");
    List<Person> out = new ArrayList<>();
    for (int i = 0; a != null && i < a.length(); i++) if (a.optJSONObject(i) != null) out.add(new Person(a.optJSONObject(i)));
    return out;
  }

  void setStatus(String id, String status) throws IOException { json("PUT", "/v1/devices/" + id, with("status", status)); }
  void forget(String id) throws IOException { json("DELETE", "/v1/devices/" + id, null); }
  void withdraw(String mod) throws IOException { json("DELETE", "/v1/mods/" + mod, null); }

  List<ShopCards.Card> mods() throws IOException {
    JSONArray a = json("GET", "/v1/mods", null).optJSONArray("mods");
    List<ShopCards.Card> out = new ArrayList<>();
    for (int i = 0; a != null && i < a.length(); i++) if (a.optJSONObject(i) != null) out.add(card(a.optJSONObject(i)));
    return out;
  }

  /** The mod's file as one stream; when the connection breaks it goes on from there (Range), a few times. */
  private final class Download extends InputStream {
    private final String path, id;
    private final long size;
    private HttpURLConnection c;
    private InputStream in;
    private long at;
    private int broken;
    Download(String path, String id, long size) throws IOException { this.path = path; this.id = id; this.size = size; connect(); }
    private void connect() throws IOException {
      c = open("GET", path, EMPTY);
      c.setRequestProperty("Accept-Encoding", "identity");
      if (at > 0) c.setRequestProperty("Range", "bytes=" + at + "-");
      check(c);
      if (at > 0 && c.getResponseCode() != 206) throw new Refused("range");
      in = c.getInputStream();
    }
    private void again(IOException why) throws IOException {
      while (true) {
        c.disconnect();
        if (++broken > RETRIES) throw why;
        android.util.Log.i("RE4Shop", "shop: " + id + " broke off at " + at + " (" + why + "), on from there");
        rest(broken);
        try { connect(); return; }
        catch (Refused e) { throw e; }
        catch (IOException e) { why = e; }
      }
    }
    @Override public int read() throws IOException { byte[] b = new byte[1]; return read(b, 0, 1) < 1 ? -1 : b[0] & 255; }
    @Override public int read(byte[] b, int off, int len) throws IOException {
      while (true) {
        try {
          int n = in.read(b, off, len);
          if (n > 0) { at += n; if (at % (8 << 20) < n) broken = 0; return n; }
          if (at >= size) return -1;
          again(new java.io.EOFException("the connection ended"));
        } catch (Refused | java.io.InterruptedIOException e) {
          if (!(e instanceof java.net.SocketTimeoutException)) throw e;
          again(e);
        } catch (IOException e) {
          again(e);
        }
      }
    }
    @Override public void close() { c.disconnect(); }
  }
  private static final int RETRIES = 6;
  private static void rest(int times) throws IOException {
    try { Thread.sleep(Math.min(20_000, 1500L << Math.min(times, 4))); }
    catch (InterruptedException e) { throw new java.io.InterruptedIOException("stopped"); }
  }

  ModPack.Done download(ShopCards.Card m, File shop, byte[] key, boolean gentle, ShopPacks.Progress progress, java.util.List<File> also) throws IOException {
    try (InputStream in = new Download("/v1/mods/" + m.id + "/file", m.id, m.size)) { return ShopPacks.install(in, m.sha, m.size, shop, key, gentle, progress, also); }
  }

  /** One request holds this much of a mod; a larger one goes up in parts (a request on Cloudflare's free plan: 100 MB). */
  private static final long PART = 32L << 20;

  void publish(ShopPacks.Ready r, ShopPacks.Progress progress) throws IOException {
    if (r.zip.length() > PART) { publishInParts(r, progress); return; }
    HttpURLConnection c = open("PUT", "/v1/mods/" + r.id + "?version=" + r.version + "&name="
        + URLEncoder.encode(r.name, "UTF-8").replace("+", "%20"), r.sha);
    try {
      c.setDoOutput(true);
      c.setRequestProperty("Content-Type", "application/zip");
      c.setReadTimeout(180000);
      c.setFixedLengthStreamingMode(r.zip.length());
      try (InputStream in = new FileInputStream(r.zip); OutputStream out = c.getOutputStream()) {
        byte[] b = new byte[1 << 16];
        long sent = 0;
        for (int n; (n = in.read(b)) > 0;) {
          out.write(b, 0, n);
          if (!progress.at(sent += n)) throw new java.io.InterruptedIOException("stopped");
        }
      }
      check(c);
    } finally {
      c.disconnect();
    }
  }

  private void publishInParts(ShopPacks.Ready r, ShopPacks.Progress progress) throws IOException {
    final String path = "/v1/mods/" + r.id + "/upload", version = String.valueOf(r.version);
    final String upload = json("POST", path, with("version", version, "sha256", r.sha)).optString("upload");
    if (upload.isEmpty()) throw new IOException("no upload");
    final String query = "?u=" + URLEncoder.encode(upload, "UTF-8") + "&version=" + version + "&sha256=" + r.sha;
    final long size = r.zip.length();
    boolean done = false;
    try {
      JSONArray parts = new JSONArray();
      for (int n = 1; (n - 1) * PART < size; n++) {
        String etag = null;
        for (int times = 1; etag == null; times++) {
          try { etag = part(path + "/" + n + query, r.zip, (n - 1) * PART, Math.min(PART, size - (n - 1) * PART), progress); }
          catch (Refused e) { if (!e.type.equals("server") && !e.type.startsWith("http-5") || times >= RETRIES) throw e; rest(times); }
          catch (java.net.SocketTimeoutException e) { if (times >= RETRIES) throw e; rest(times); }
          catch (java.io.InterruptedIOException e) { throw e; }
          catch (IOException e) { if (times >= RETRIES) throw e; rest(times); }
        }
        parts.put(new JSONObject().put("partNumber", n).put("etag", etag));
      }
      json("POST", path + "/done", with("upload", upload, "version", version, "name", r.name, "sha256", r.sha).put("size", size).put("parts", parts));
      done = true;
    } catch (JSONException e) {
      throw new IOException(e);
    } finally {
      if (!done) try { json("DELETE", path + query, null); } catch (IOException e) { /* the bucket drops it after a week */ }
    }
  }

  private String part(String path, File zip, long from, long size, ShopPacks.Progress progress) throws IOException {
    byte[] b = new byte[1 << 16];
    java.security.MessageDigest sum = ShopPacks.sha256();
    try (java.io.RandomAccessFile f = new java.io.RandomAccessFile(zip, "r")) {
      f.seek(from);
      for (long left = size; left > 0;) { int n = f.read(b, 0, (int) Math.min(b.length, left)); if (n <= 0) throw new IOException("short file"); sum.update(b, 0, n); left -= n; }
      HttpURLConnection c = open("PUT", path, ShopFile.hex(sum.digest()));
      try {
        c.setDoOutput(true);
        c.setRequestProperty("Content-Type", "application/zip");
        c.setReadTimeout(180000);
        c.setFixedLengthStreamingMode(size);
        f.seek(from);
        try (OutputStream out = c.getOutputStream()) {
          for (long left = size; left > 0;) {
            int n = f.read(b, 0, (int) Math.min(b.length, left));
            if (n <= 0) throw new IOException("short file");
            out.write(b, 0, n);
            left -= n;
            if (!progress.at(from + size - left)) throw new java.io.InterruptedIOException("stopped");
          }
        }
        check(c);
        try (InputStream in = c.getInputStream()) { return new JSONObject(text(in)).optString("etag"); }
        catch (JSONException e) { throw new IOException("no answer of the shop", e); }
      } finally {
        c.disconnect();
      }
    }
  }

  /** Two players meet by a code (CoopRoom); any phone with the app, access to the mods or not. */
  CoopRoom.Server rooms() {
    return new CoopRoom.Server() {
      private String ask(String method, String path, JSONObject body, String what) throws IOException {
        try { return json(method, path, body).optString(what); }
        catch (Refused e) { throw new CoopRoom.No(e.type); }
      }
      @Override public String open(String link, String wanted) throws IOException {
        return ask("POST", "/v1/rooms", wanted.isEmpty() ? with("key", ShopKeys.publicKey(), "link", link) : with("key", ShopKeys.publicKey(), "link", link, "code", wanted), "code");
      }
      @Override public String enter(String code, String link) throws IOException {
        return ask("POST", "/v1/rooms/" + code, with("key", ShopKeys.publicKey(), "link", link), "link");
      }
      @Override public String keep(String code, String link) throws IOException { return ask("PUT", "/v1/rooms/" + code, with("link", link), "link"); }
      @Override public void leave(String code) throws IOException { ask("DELETE", "/v1/rooms/" + code, null, "code"); }
    };
  }

  /** The card's words (kind: ShopCards.KINDS or ""). */
  void words(String id, String author, String about, String kind, String details) throws IOException {
    json("PUT", "/v1/mods/" + id + "/card", with("author", author, "about", about, "kind", kind, "details", details));
  }

  /** `place`: 0 the card's, 1 to ShopCards.SHOTS the page's. */
  private static String picturePath(String id, int place) { return "/v1/mods/" + id + "/picture" + (place == 0 ? "" : "/" + place); }

  void dropPicture(String id, int place) throws IOException { json("DELETE", picturePath(id, place), null); }

  void setPicture(String id, int place, byte[] jpeg) throws IOException {
    HttpURLConnection c = open("PUT", picturePath(id, place), ShopFile.hex(ShopPacks.sha256().digest(jpeg)));
    try {
      c.setDoOutput(true);
      c.setRequestProperty("Content-Type", "image/jpeg");
      c.setFixedLengthStreamingMode(jpeg.length);
      try (OutputStream out = c.getOutputStream()) { out.write(jpeg); }
      check(c);
    } finally {
      c.disconnect();
    }
  }

  byte[] picture(String id, int place) throws IOException {
    HttpURLConnection c = open("GET", picturePath(id, place), EMPTY);
    try {
      check(c);
      ByteArrayOutputStream out = new ByteArrayOutputStream();
      byte[] b = new byte[8192];
      try (InputStream in = c.getInputStream()) { for (int n; (n = in.read(b)) > 0 && out.size() < 1 << 20;) out.write(b, 0, n); }
      return out.toByteArray();
    } finally {
      c.disconnect();
    }
  }
}
