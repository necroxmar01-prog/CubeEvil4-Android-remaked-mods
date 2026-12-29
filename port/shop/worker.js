// The doorkeeper of the app's mod shop (DevJunior, 26.12.2026): a Cloudflare Worker in front of a private R2 bucket.
// Nobody downloads without the owner's yes: a phone asks for access with its name, the owner approves it in the app.
//
// Every request is signed by a key that never leaves the phone (Android Keystore, ECDSA P-256):
//   X-Device  SHA-256 of the public key, hex      X-Time  Unix seconds
//   X-Body    SHA-256 of the body, hex            X-Sign  the signature (r and s, hex) over "METHOD\npath?query\ntime\nbody"
//
//   POST   /v1/devices            {key, name, model}  asks for access (again: only the name changes)
//   GET    /v1/devices/me         this phone's role and status
//   POST   /v1/owner              {key}  makes this phone the owner's (the secret OWNER_KEY)
//   GET    /v1/devices            the owner: everybody
//   PUT    /v1/devices/<id>       the owner: {status: approved | blocked}
//   DELETE /v1/devices/<id>       the owner
//   GET    /v1/access             anybody: {open}; open, whoever asks is in at once (DevJunior, 27.12.2026: "será público")
//   PUT    /v1/access             the owner: {open: true | false}; opened, those who wait are in as well
//   GET    /v1/app                any phone that is not blocked: the newest app for it, {build, version, size, sha256, notes}; build 0: none.
//                                 The owner's phones get our own branch, everybody else what the owner gave out
//   GET    /v1/app/file?build=N   that APK (the owner: any)
//   GET    /v1/app/builds         the owner: all that are kept, and which one is public
//   PUT    /v1/app/public         the owner: {build}; 0 none
//   GET    /v1/mods               approved: the list
//   GET    /v1/mods/<id>/file     approved: the .zip
//   PUT    /v1/mods/<id>?version=&name=   the owner: the .zip as the body
//   DELETE /v1/mods/<id>          the owner
//   ...    /v1/mods/<id>/upload...  the owner: a mod of up to 4 GB in parts (parts())
//   GET    /v1/mods/<id>/picture  approved: its picture (JPEG)
//   PUT    /v1/mods/<id>/picture  the owner: the JPEG as the body
//   PUT    /v1/mods/<id>/card     the owner: {author, about, kind, details}; without `details` the page's text stays
//   GET    /v1/mods/<id>/picture/<1..4>  approved: a picture of its page; PUT, DELETE: the owner
//
// Two players meet by a code of six letters (any phone with the app that is not blocked; nothing of the mods opens by it):
//   POST   /v1/rooms              {key, link, code?}  opens one: {code}; `code` the letters of the host's room from before, if they are free
//   POST   /v1/rooms/<code>       {key, link}  goes in: {link: the host's}
//   PUT    /v1/rooms/<code>       {link}  either one: his own link now; the answer: {link: the other's or ''}
//   DELETE /v1/rooms/<code>       the host closes it, the guest leaves
// A room nobody has asked for in ROOM_LIFE seconds is gone, and the addresses with it.
// Errors: application/problem+json {type, title, status}, `type` one of the words the app knows.

const HOUR = 3600;
const HEX64 = /^[0-9a-f]{64}$/;
const MOD_ID = /^[a-z0-9][a-z0-9_-]{0,63}$/;
const MAX_MOD = 95 * 1024 * 1024;  // (a request body holds 100 MB on the free plan)
const MAX_BIG = 4 * 1024 * 1024 * 1024;  // (in parts)
const MAX_PICTURE = 256 * 1024;
const MAX_DETAILS = 1500;
const PLACE = /^[1-4]$/;
const ROOM_LIFE = 600;
const ROOM_LETTERS = '23456789ABCDEFGHJKMNPQRSTVWXYZ';  // (none that looks or sounds like another)
const ROOM = /^[2-9A-HJKMNP-TV-Z]{6}$/;
const LINK = /^CE4-[0-9A-Z-]{8,120}$/;
const KINDS = ['character', 'weapon', 'play', 'sound'];
const HEADERS = {
  'cache-control': 'no-store', 'x-content-type-options': 'nosniff',
  'strict-transport-security': 'max-age=31536000', 'content-security-policy': "default-src 'none'",
};

class Problem extends Error {
  constructor(status, type) { super(type); this.status = status; this.type = type; }
}

const json = (body, status = 200) => new Response(JSON.stringify(body), { status, headers: { ...HEADERS, 'content-type': 'application/json' } });
const hex = (buffer) => [...new Uint8Array(buffer)].map((b) => b.toString(16).padStart(2, '0')).join('');
const bytes = (text) => new Uint8Array((text.match(/../g) || []).map((b) => parseInt(b, 16)));
const sha256 = async (data) => hex(await crypto.subtle.digest('SHA-256', typeof data === 'string' ? new TextEncoder().encode(data) : data));
const now = () => Math.floor(Date.now() / 1000);
const isHex = (text, max) => typeof text === 'string' && text.length > 0 && text.length <= max && text.length % 2 === 0 && /^[0-9a-f]+$/.test(text);

/** A line of a person's own text: no control or direction characters, at most `max` letters; '' when nothing is left. */
function line(text, max) {
  if (typeof text !== 'string') return '';
  return [...text.replace(/[\u0000-\u001f\u007f-\u009f\u200b-\u200f\u2028-\u202e\u2060-\u206f\ufeff]/g, ' ').replace(/\s+/g, ' ').trim()].slice(0, max).join('');
}

async function verified(request, url, publicKey) {
  const time = request.headers.get('x-time') || '', body = request.headers.get('x-body') || '', sign = request.headers.get('x-sign') || '';
  if (!/^\d{9,11}$/.test(time) || !HEX64.test(body) || !isHex(sign, 128) || sign.length !== 128) throw new Problem(401, 'signature');
  if (Math.abs(now() - Number(time)) > 300) throw new Problem(401, 'clock');
  let ok = false;
  try {
    const key = await crypto.subtle.importKey('spki', bytes(publicKey), { name: 'ECDSA', namedCurve: 'P-256' }, false, ['verify']);
    const text = `${request.method}\n${url.pathname}${url.search}\n${time}\n${body}`;
    ok = await crypto.subtle.verify({ name: 'ECDSA', hash: 'SHA-256' }, key, bytes(sign), new TextEncoder().encode(text));
  } catch { ok = false; }
  if (!ok) throw new Problem(401, 'signature');
  return body;
}

/** The body as JSON, its hash the signed one. */
async function readJson(request, most = 4096) {
  if (Number(request.headers.get('content-length') || 0) > most) throw new Problem(413, 'too-large');
  const text = await request.text();
  if (text.length > most) throw new Problem(413, 'too-large');
  if ((await sha256(text)) !== request.headers.get('x-body')) throw new Problem(401, 'signature');
  try {
    const value = JSON.parse(text);
    if (value && typeof value === 'object') return value;
  } catch { /* below */ }
  throw new Problem(400, 'bad-request');
}

/** At most `each` of `what` an hour from one address and `total` from all. */
async function limited(env, request, what, each, total) {
  const who = (await sha256(`${env.OWNER_KEY || ''}|${request.headers.get('cf-connecting-ip') || ''}`)).slice(0, 32), at = now();
  await env.DB.prepare('DELETE FROM tries WHERE at < ?').bind(at - HOUR).run();
  const n = await env.DB.prepare('SELECT COUNT(*) AS n, SUM(who = ?2) AS mine FROM tries WHERE what = ?1').bind(what, who).first();
  if (n.n >= total || (n.mine || 0) >= each) throw new Problem(429, 'too-many');
  await env.DB.prepare('INSERT INTO tries (what, who, at) VALUES (?, ?, ?)').bind(what, who, at).run();
}

const view = (d) => ({ id: d.id, name: d.name, model: d.model, role: d.role, status: d.status, asked: d.asked, seen: d.seen });

const OURS = 'mods/free-movement';  // (DevJunior, 27.12.2026: "una rama para todos y otra para nosotros 2 solitos")
const APP = 'build, branch, commit_id, version, size, sha256, notes, made';

async function appFor(env, device) {
  return env.DB.prepare(`SELECT ${APP}, object FROM builds WHERE build = (SELECT CAST(value AS INTEGER) FROM settings WHERE name = 'public')
      OR (?1 = 'owner' AND branch = ?2) ORDER BY build DESC LIMIT 1`).bind(device.role, OURS).first();
}

async function app(request, env, url, device, id) {
  const method = request.method, owner = device.role === 'owner';
  if (device.status === 'blocked') throw new Problem(403, 'blocked');
  if (id === undefined && method === 'GET') {
    const b = await appFor(env, device);
    return json(b ? { build: b.build, version: b.version, size: b.size, sha256: b.sha256, notes: b.notes } : { build: 0 });
  }
  if (id === 'file' && method === 'GET') {
    const n = Number(url.searchParams.get('build'));
    const b = owner ? await env.DB.prepare('SELECT * FROM builds WHERE build = ?').bind(Number.isSafeInteger(n) ? n : 0).first() : await appFor(env, device);
    if (!b || b.build !== n) throw new Problem(404, 'not-found');
    return ranged(request, env, b, 'application/vnd.android.package-archive');
  }
  if (!owner) throw new Problem(403, 'not-owner');
  if (id === 'builds' && method === 'GET') {
    const { results } = await env.DB.prepare(`SELECT ${APP} FROM builds ORDER BY build DESC LIMIT 50`).all();
    const p = await env.DB.prepare("SELECT value FROM settings WHERE name = 'public'").first();
    return json({ builds: results, public: Number(p?.value || 0) });
  }
  if (id === 'public' && method === 'PUT') {
    const { build } = await readJson(request);
    if (!Number.isSafeInteger(build) || build < 0) throw new Problem(400, 'bad-request');
    if (build && !(await env.DB.prepare('SELECT 1 FROM builds WHERE build = ?').bind(build).first())) throw new Problem(404, 'not-found');
    await env.DB.prepare("INSERT INTO settings (name, value) VALUES ('public', ?1) ON CONFLICT (name) DO UPDATE SET value = ?1").bind(String(build)).run();
    return json({ public: build });
  }
  throw new Problem(404, 'not-found');
}

const isOpen = async (env) => (await env.DB.prepare("SELECT value FROM settings WHERE name = 'open'").first())?.value === '1';

async function setAccess(request, env) {
  const { open } = await readJson(request);
  if (typeof open !== 'boolean') throw new Problem(400, 'bad-request');
  await env.DB.prepare("INSERT INTO settings (name, value) VALUES ('open', ?1) ON CONFLICT (name) DO UPDATE SET value = ?1").bind(open ? '1' : '0').run();
  if (open) await env.DB.prepare("UPDATE devices SET status = 'approved' WHERE status = 'pending'").run();
  return json({ open });
}

async function askAccess(request, env, url) {
  // (the key comes with the request, so its signature is checked with the key itself)
  const copy = request.clone();
  const body = await readJson(request);
  const name = line(body.name, 40), model = line(body.model, 60);
  if (!isHex(body.key, 400) || !name) throw new Problem(400, 'bad-request');
  const id = await sha256(bytes(body.key));
  if (id !== request.headers.get('x-device')) throw new Problem(401, 'signature');
  await verified(copy, url, body.key);
  const old = await env.DB.prepare('SELECT * FROM devices WHERE id = ?').bind(id).first();
  const open = await isOpen(env);
  if (old) {
    if (open && old.status === 'pending') {
      await env.DB.prepare("UPDATE devices SET status = 'approved' WHERE id = ? AND status = 'pending'").bind(id).run();
      return json(view({ ...old, status: 'approved' }));
    }
    if (old.status === 'pending') await env.DB.prepare('UPDATE devices SET name = ?, model = ? WHERE id = ?').bind(name, model, id).run();
    return json(view({ ...old, ...(old.status === 'pending' ? { name, model } : {}) }));
  }
  // (open: one mobile network's address stands for many people)
  await limited(env, request, 'ask', open ? 60 : 5, open ? 3000 : 60);
  const waiting = await env.DB.prepare("SELECT COUNT(*) AS n FROM devices WHERE status = 'pending'").first();
  if (!open && waiting.n >= 100) throw new Problem(429, 'too-many');
  const d = { id, key: body.key, name, model, role: 'player', status: open ? 'approved' : 'pending', asked: now(), seen: now() };
  await env.DB.prepare('INSERT INTO devices (id, key, name, model, role, status, asked, seen) VALUES (?, ?, ?, ?, ?, ?, ?, ?)')
    .bind(d.id, d.key, d.name, d.model, d.role, d.status, d.asked, d.seen).run();
  return json(view(d), 201);
}

async function becomeOwner(request, env, device) {
  const body = await readJson(request);
  if (!env.OWNER_KEY || env.OWNER_KEY.length < 16) throw new Problem(503, 'no-owner-key');
  await limited(env, request, 'owner', 5, 30);
  // (hashes compared: the time taken says nothing about the key)
  if ((await sha256(line(body.key, 200))) !== (await sha256(line(env.OWNER_KEY, 200)))) throw new Problem(403, 'wrong-key');
  await env.DB.prepare("UPDATE devices SET role = 'owner', status = 'approved' WHERE id = ?").bind(device.id).run();
  return json(view({ ...device, role: 'owner', status: 'approved' }));
}

async function changeDevice(request, env, device, id) {
  if (!HEX64.test(id)) throw new Problem(404, 'not-found');
  if (id === device.id) throw new Problem(409, 'own-phone');  // (the owner never locks himself out)
  if (request.method === 'DELETE') {
    await env.DB.prepare('DELETE FROM devices WHERE id = ?').bind(id).run();
    return json({ id });
  }
  const { status } = await readJson(request);
  if (status !== 'approved' && status !== 'blocked') throw new Problem(400, 'bad-request');
  // (a blocked owner's phone, lost or sold, is no owner's any more)
  const d = await env.DB.prepare("UPDATE devices SET status = ?1, role = CASE WHEN ?1 = 'blocked' THEN 'player' ELSE role END WHERE id = ?2 RETURNING *").bind(status, id).first();
  if (!d) throw new Problem(404, 'not-found');
  return json(view(d));
}

async function putMod(request, env, url, id, bodyHash) {
  const version = url.searchParams.get('version') || '', name = line(url.searchParams.get('name'), 64);
  const size = Number(request.headers.get('content-length') || 0);
  if (!MOD_ID.test(id) || !/^[1-9]\d{0,5}$/.test(version) || !name || !request.body) throw new Problem(400, 'bad-request');
  if (!(size > 0)) throw new Problem(411, 'no-length');
  if (size > MAX_MOD) throw new Problem(413, 'too-large');
  const object = `${id}/${version}-${bodyHash.slice(0, 16)}.zip`;
  let stored;
  try {
    // R2 refuses a body that is not the signed one
    stored = await env.MODS.put(object, request.body, { sha256: bodyHash, httpMetadata: { contentType: 'application/zip' } });
  } catch (e) {
    console.log('put', id, String(e));
    throw new Problem(422, 'damaged');
  }
  return kept(env, id, name, version, stored.size, bodyHash, object);
}

/** The mod's new file is in the bucket: the list names it, the one before goes. */
async function kept(env, id, name, version, size, sha, object) {
  const old = await env.DB.prepare('SELECT * FROM mods WHERE id = ?').bind(id).first();
  await env.DB.prepare(`INSERT INTO mods (id, name, version, size, sha256, object, updated) VALUES (?, ?, ?, ?, ?, ?, ?)
      ON CONFLICT (id) DO UPDATE SET name = excluded.name, version = excluded.version, size = excluded.size,
      sha256 = excluded.sha256, object = excluded.object, updated = excluded.updated`)
    .bind(id, name, Number(version), size, sha, object, now()).run();
  if (old && old.object !== object) await env.MODS.delete(old.object);
  return json({ id, version: Number(version) }, old ? 200 : 201);
}

/**
 * A mod too large for one request (the free plan takes 100 MB), in parts of MIN_PART to MAX_MOD, all but the last of one size:
 * POST .../upload {version, sha256} -> {upload}; PUT .../upload/<n>?u=&version=&sha256= -> {etag}; POST .../upload/done
 * {upload, version, name, sha256, size, parts}; DELETE .../upload?u=&version=&sha256= gives it up. The whole file's sum is the
 * signed word of the owner's phone; every phone that downloads it checks it.
 */
async function parts(request, env, url, id, part) {
  const q = url.searchParams, body = request.method === 'POST' ? await readJson(request, 1 << 16) : {};
  const word = (n) => String(body[n] ?? q.get(n) ?? '');
  const version = word('version'), sha = word('sha256'), upload = word('upload') || q.get('u') || '';
  if (!MOD_ID.test(id) || !/^[1-9]\d{0,5}$/.test(version) || !HEX64.test(sha)) throw new Problem(400, 'bad-request');
  const object = `${id}/${version}-${sha.slice(0, 16)}.zip`;
  if (request.method === 'POST' && part === undefined) {
    const u = await env.MODS.createMultipartUpload(object, { httpMetadata: { contentType: 'application/zip' } });
    return json({ upload: u.uploadId }, 201);
  }
  if (!upload || upload.length > 1024) throw new Problem(400, 'bad-request');
  const u = env.MODS.resumeMultipartUpload(object, upload);
  try {
    if (request.method === 'PUT' && /^[1-9]\d{0,3}$/.test(part || '')) {
      const size = Number(request.headers.get('content-length') || 0);
      if (!(size > 0) || !request.body) throw new Problem(411, 'no-length');
      if (size > MAX_MOD) throw new Problem(413, 'too-large');
      return json({ etag: (await u.uploadPart(Number(part), request.body)).etag });
    }
    if (request.method === 'DELETE' && part === undefined) { await u.abort(); return json({ id }); }
    if (request.method === 'POST' && part === 'done') {
      const name = line(body.name, 64), all = Array.isArray(body.parts) ? body.parts : [];
      if (!name || !all.length || all.some((p) => !Number.isInteger(p.partNumber) || typeof p.etag !== 'string')) throw new Problem(400, 'bad-request');
      const stored = await u.complete(all.map((p) => ({ partNumber: p.partNumber, etag: p.etag })));
      if (stored.size !== body.size || stored.size > MAX_BIG) { await env.MODS.delete(object); throw new Problem(422, 'damaged'); }
      return kept(env, id, name, version, stored.size, sha, object);
    }
  } catch (e) {
    if (e instanceof Problem) throw e;
    console.log('upload', id, String(e));
    throw new Problem(422, 'damaged');
  }
  throw new Problem(404, 'not-found');
}

const LIST = `SELECT m.id, m.name, m.version, m.size, m.sha256, m.updated, COALESCE(c.author, '') AS author, COALESCE(c.about, '') AS about,
    COALESCE(c.kind, '') AS kind, COALESCE(c.picture, '') AS picture, (SELECT COUNT(*) FROM taken t WHERE t.mod = m.id) AS downloads,
    COALESCE(p.details, '') AS details, COALESCE((SELECT GROUP_CONCAT(s.place || ':' || s.picture, ' ') FROM shots s WHERE s.mod = m.id), '') AS shots
  FROM mods m LEFT JOIN cards c ON c.id = m.id LEFT JOIN pages p ON p.id = m.id ORDER BY m.name COLLATE NOCASE LIMIT 500`;

async function known(env, id) {
  if (!MOD_ID.test(id) || !(await env.DB.prepare('SELECT id FROM mods WHERE id = ?').bind(id).first())) throw new Problem(404, 'not-found');
}

async function putCard(request, env, id) {
  const body = await readJson(request, 8192);
  await known(env, id);
  const card = [line(body.author, 40), line(body.about, 200), KINDS.includes(body.kind) ? body.kind : ''];
  await env.DB.prepare(`INSERT INTO cards (id, author, about, kind) VALUES (?, ?, ?, ?)
      ON CONFLICT (id) DO UPDATE SET author = excluded.author, about = excluded.about, kind = excluded.kind`).bind(id, ...card).run();
  if (typeof body.details === 'string') {
    const details = body.details.replace(/\r\n?/g, '\n').split('\n').map((l) => line(l, MAX_DETAILS)).join('\n').replace(/\n{3,}/g, '\n\n').trim().slice(0, MAX_DETAILS);
    await env.DB.prepare('INSERT INTO pages (id, details) VALUES (?, ?) ON CONFLICT (id) DO UPDATE SET details = excluded.details').bind(id, details).run();
  }
  return json({ id, author: card[0], about: card[1], kind: card[2] });
}

async function putPicture(request, env, id, bodyHash, place) {
  await known(env, id);
  if (Number(request.headers.get('content-length') || 0) > MAX_PICTURE) throw new Problem(413, 'too-large');
  const data = new Uint8Array(await request.arrayBuffer());
  if (data.length > MAX_PICTURE) throw new Problem(413, 'too-large');
  if ((await sha256(data)) !== bodyHash) throw new Problem(422, 'damaged');
  if (!(data.length > 100 && data[0] === 0xff && data[1] === 0xd8 && data[2] === 0xff)) throw new Problem(400, 'no-jpeg');
  // (each place its own object: the same picture in two places goes from one alone)
  const object = `${id}/${place ? `${place}-` : ''}${bodyHash.slice(0, 16)}.jpg`;
  const old = await (place ? env.DB.prepare('SELECT picture FROM shots WHERE mod = ? AND place = ?').bind(id, place)
    : env.DB.prepare('SELECT picture FROM cards WHERE id = ?').bind(id)).first();
  await env.MODS.put(object, data, { httpMetadata: { contentType: 'image/jpeg' } });
  await (place ? env.DB.prepare('INSERT INTO shots (mod, place, picture) VALUES (?, ?, ?) ON CONFLICT (mod, place) DO UPDATE SET picture = excluded.picture').bind(id, place, object)
    : env.DB.prepare('INSERT INTO cards (id, picture) VALUES (?, ?) ON CONFLICT (id) DO UPDATE SET picture = excluded.picture').bind(id, object)).run();
  if (old && old.picture && old.picture !== object) await env.MODS.delete(old.picture);
  return json({ id, picture: object });
}

async function dropPicture(env, id, place) {
  const old = MOD_ID.test(id) ? await env.DB.prepare('DELETE FROM shots WHERE mod = ? AND place = ? RETURNING picture').bind(id, place).first() : null;
  if (!old) throw new Problem(404, 'not-found');
  await env.MODS.delete(old.picture);
  return json({ id, place });
}

async function getPicture(env, id, place) {
  const card = !MOD_ID.test(id) ? null : await (place ? env.DB.prepare('SELECT picture FROM shots WHERE mod = ? AND place = ?').bind(id, place)
    : env.DB.prepare('SELECT picture FROM cards WHERE id = ?').bind(id)).first();
  const object = card && card.picture && (await env.MODS.get(card.picture));
  if (!object) throw new Problem(404, 'not-found');
  return new Response(object.body, { headers: { ...HEADERS, 'content-type': 'image/jpeg', 'content-length': String(object.size) } });
}

/** From the start, or on from where a download broke off (Range: bytes=N-). */
async function getFile(request, env, id, device) {
  const mod = MOD_ID.test(id) ? await env.DB.prepare('SELECT * FROM mods WHERE id = ?').bind(id).first() : null;
  if (!mod) throw new Problem(404, 'not-found');
  const answer = await ranged(request, env, mod, 'application/zip');
  if (answer.status === 200) await env.DB.prepare('INSERT OR IGNORE INTO taken (mod, device) VALUES (?, ?)').bind(id, device.id).run();
  return answer;
}

/** A file of the bucket (a row with object, size, sha256), from "Range: bytes=n-" on where that is asked. */
async function ranged(request, env, row, type) {
  const from = Number((/^bytes=(\d{1,12})-$/.exec(request.headers.get('range') || '') || [0, 0])[1]);
  if (from >= row.size) throw new Problem(416, 'range');
  const object = await env.MODS.get(row.object, from ? { range: { offset: from } } : undefined);
  if (!object) throw new Problem(404, 'not-found');
  return new Response(object.body, { status: from ? 206 : 200, headers: { ...HEADERS, 'content-type': type,
    'content-length': String(object.size - from), 'x-sha256': row.sha256, ...(from ? { 'content-range': `bytes ${from}-${object.size - 1}/${object.size}` } : {}) } });
}

/** A request signed by a key that comes with it (a phone that never asked for access has none here). */
async function newcomer(request, url) {
  const copy = request.clone(), body = await readJson(request);
  if (!isHex(body.key, 400) || typeof body.link !== 'string' || !LINK.test(body.link)) throw new Problem(400, 'bad-request');
  const id = await sha256(bytes(body.key));
  if (id !== request.headers.get('x-device')) throw new Problem(401, 'signature');
  await verified(copy, url, body.key);
  return { id, key: body.key, link: body.link, code: typeof body.code === 'string' && ROOM.test(body.code) ? body.code : '' };
}

async function rooms(request, env, url, code) {
  const method = request.method, at = now();
  const sweep = () => env.DB.prepare('DELETE FROM rooms WHERE MAX(host_seen, guest_seen) < ?').bind(at - ROOM_LIFE).run();
  const blocked = async (id) => {
    const d = await env.DB.prepare('SELECT status FROM devices WHERE id = ?').bind(id).first();
    if (d && d.status === 'blocked') throw new Problem(403, 'blocked');
  };
  if (code === undefined) {
    if (method !== 'POST') throw new Problem(404, 'not-found');
    const p = await newcomer(request, url);
    await blocked(p.id);
    await limited(env, request, 'room', 30, 600);
    await sweep();
    await env.DB.prepare('DELETE FROM rooms WHERE host = ?').bind(p.id).run();
    for (let i = 0; i < 5; i++) {
      // (240 is a multiple of the letters' 30: each as likely as the others)
      const letters = i === 0 && p.code ? p.code : [...crypto.getRandomValues(new Uint8Array(64))].filter((b) => b < 240).slice(0, 6).map((b) => ROOM_LETTERS[b % 30]).join('');
      const made = await env.DB.prepare('INSERT OR IGNORE INTO rooms (code, host, host_key, host_link, host_seen) VALUES (?, ?, ?, ?, ?) RETURNING code')
        .bind(letters, p.id, p.key, p.link, at).first();
      if (made) return json({ code: made.code }, 201);
    }
    throw new Problem(503, 'server');
  }
  if (!ROOM.test(code)) throw new Problem(404, 'no-room');
  const room = await env.DB.prepare('SELECT * FROM rooms WHERE code = ? AND MAX(host_seen, guest_seen) >= ?').bind(code, at - ROOM_LIFE).first();
  if (method === 'POST') {
    const p = await newcomer(request, url);
    await blocked(p.id);
    if (!room || room.guest !== p.id) await limited(env, request, 'guess', 30, 600);
    if (!room) throw new Problem(404, 'no-room');
    if (room.host === p.id) throw new Problem(409, 'own-room');
    const got = await env.DB.prepare("UPDATE rooms SET guest = ?2, guest_key = ?3, guest_link = ?4, guest_seen = ?5 WHERE code = ?1 AND guest IN ('', ?2) RETURNING host_link")
      .bind(code, p.id, p.key, p.link, at).first();
    if (!got) throw new Problem(409, 'room-full');
    return json({ link: got.host_link });
  }
  const me = request.headers.get('x-device') || '';
  const side = room && HEX64.test(me) ? (room.host === me ? 'host' : room.guest === me ? 'guest' : '') : '';
  if (!side) throw new Problem(404, 'no-room');
  await verified(request.clone(), url, room[`${side}_key`]);
  if (method === 'DELETE') {
    await (side === 'host' ? env.DB.prepare('DELETE FROM rooms WHERE code = ?')
      : env.DB.prepare("UPDATE rooms SET guest = '', guest_key = '', guest_link = '', guest_seen = 0 WHERE code = ?")).bind(code).run();
    return json({ code });
  }
  if (method !== 'PUT') throw new Problem(404, 'not-found');
  const { link } = await readJson(request);
  if (typeof link !== 'string' || !LINK.test(link)) throw new Problem(400, 'bad-request');
  // (a write only when something changed or half a minute went by: the free plan counts them)
  if (room[`${side}_link`] !== link || at - room[`${side}_seen`] >= 30) {
    await env.DB.prepare(`UPDATE rooms SET ${side}_link = ?, ${side}_seen = ? WHERE code = ?`).bind(link, at, code).run();
  }
  return json({ link: side === 'host' ? room.guest_link : room.host_link });
}

async function route(request, env) {
  const url = new URL(request.url), method = request.method;
  const [v, what, id, more, extra, rest] = url.pathname.split('/').slice(1);
  const part = what === 'mods' && more === 'upload' && extra !== undefined ? extra : undefined;
  const place = extra !== undefined && what === 'mods' && more === 'picture' && PLACE.test(extra) ? Number(extra) : 0;
  if (v !== 'v1' || rest !== undefined || (extra !== undefined && !place && part === undefined)) throw new Problem(404, 'not-found');
  if (what === 'devices' && id === undefined && method === 'POST') return askAccess(request, env, url);
  if (what === 'access' && id === undefined && method === 'GET') return json({ open: await isOpen(env) });
  if (what === 'rooms' && more === undefined) return rooms(request, env, url, id);

  const device = HEX64.test(request.headers.get('x-device') || '')
    ? await env.DB.prepare('SELECT * FROM devices WHERE id = ?').bind(request.headers.get('x-device')).first() : null;
  if (!device) throw new Problem(401, 'unknown-phone');
  const bodyHash = await verified(request, url, device.key);
  if (now() - device.seen > HOUR) await env.DB.prepare('UPDATE devices SET seen = ? WHERE id = ?').bind(now(), device.id).run();

  if (what === 'devices' && id === 'me' && more === undefined && method === 'GET') return json(view(device));
  if (what === 'app' && more === undefined) return app(request, env, url, device, id);
  if (what === 'owner' && id === undefined && method === 'POST') return becomeOwner(request, env, device);

  if (device.status !== 'approved') throw new Problem(403, device.status);
  const owner = () => { if (device.role !== 'owner') throw new Problem(403, 'not-owner'); };
  if (what === 'mods') {
    if (id === undefined && method === 'GET') {
      const { results } = await env.DB.prepare(LIST).all();
      return json({ mods: results });
    }
    if (id !== undefined && more === 'file' && method === 'GET') return getFile(request, env, id, device);
    if (id !== undefined && more === 'picture' && method === 'GET') return getPicture(env, id, place);
    if (id !== undefined && more === 'picture' && method === 'PUT') { owner(); return putPicture(request, env, id, bodyHash, place); }
    if (id !== undefined && place && method === 'DELETE') { owner(); return dropPicture(env, id, place); }
    if (id !== undefined && more === 'upload') { owner(); return parts(request, env, url, id, part); }
    if (id !== undefined && more === 'card' && method === 'PUT') { owner(); return putCard(request, env, id); }
    if (id !== undefined && more === undefined && method === 'PUT') { owner(); return putMod(request, env, url, id, bodyHash); }
    if (id !== undefined && more === undefined && method === 'DELETE') {
      owner();
      const gone = await env.DB.prepare('DELETE FROM mods WHERE id = ? RETURNING object').bind(id).first();
      if (!gone) throw new Problem(404, 'not-found');
      await env.MODS.delete(gone.object);
      const card = await env.DB.prepare('DELETE FROM cards WHERE id = ? RETURNING picture').bind(id).first();
      if (card && card.picture) await env.MODS.delete(card.picture);
      const { results: shots } = await env.DB.prepare('DELETE FROM shots WHERE mod = ? RETURNING picture').bind(id).all();
      for (const s of shots) await env.MODS.delete(s.picture);
      await env.DB.prepare('DELETE FROM pages WHERE id = ?').bind(id).run();
      await env.DB.prepare('DELETE FROM taken WHERE mod = ?').bind(id).run();
      return json({ id });
    }
  }
  if (what === 'access' && id === undefined && method === 'PUT') { owner(); return setAccess(request, env); }
  if (what === 'devices') {
    owner();
    if (id === undefined && method === 'GET') {
      const { results } = await env.DB.prepare("SELECT * FROM devices ORDER BY status = 'pending' DESC, asked DESC LIMIT 500").all();
      return json({ devices: results.map(view) });
    }
    if (id !== undefined && more === undefined && (method === 'PUT' || method === 'DELETE')) return changeDevice(request, env, device, id);
  }
  throw new Problem(404, 'not-found');
}

export default {
  async fetch(request, env) {
    try {
      return await route(request, env);
    } catch (e) {
      const known = e instanceof Problem;
      if (!known) console.log('error', String(e && e.stack));
      else if (e.status === 401 || e.type === 'wrong-key' || e.status === 429) console.log('refused', e.type, request.method);
      const status = known ? e.status : 500, type = known ? e.type : 'server';
      return new Response(JSON.stringify({ type, title: type, status }), { status, headers: { ...HEADERS, 'content-type': 'application/problem+json' } });
    }
  },
};
