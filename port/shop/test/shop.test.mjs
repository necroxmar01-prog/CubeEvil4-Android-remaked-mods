// The shop's doorkeeper with a real D1 and R2 on this machine (Miniflare): node --test port/shop/test (after npm install miniflare@4)
import { test, before, after } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { createHash, generateKeyPairSync, sign as signIt } from 'node:crypto';
import { Miniflare } from 'miniflare';

const at = (name) => new URL(`../${name}`, import.meta.url);
const OWNER_KEY = 'la llave de prueba 1234';
let mf;
const sha = (d) => createHash('sha256').update(d).digest('hex');
let ip = 0;

class Phone {
  constructor(address) {
    const { publicKey, privateKey } = generateKeyPairSync('ec', { namedCurve: 'prime256v1' });
    this.key = publicKey.export({ type: 'spki', format: 'der' }).toString('hex');
    this.id = sha(Buffer.from(this.key, 'hex')); this.secret = privateKey; this.ip = address || `10.0.0.${++ip}`;
  }
  async call(method, path, body, change = {}) {
    const data = body === undefined ? Buffer.alloc(0) : Buffer.isBuffer(body) ? body : Buffer.from(JSON.stringify(body));
    const time = String(change.time ?? Math.floor(Date.now() / 1000)), hash = sha(data);
    const s = signIt('sha256', Buffer.from(`${method}\n${change.signedPath ?? path}\n${time}\n${hash}`), { key: this.secret, dsaEncoding: 'ieee-p1363' }).toString('hex');
    const r = await mf.dispatchFetch(`http://shop${path}`, { method, body: body === undefined ? undefined : change.send ?? data,
      headers: { 'x-device': change.id ?? this.id, 'x-time': time, 'x-body': hash, 'x-sign': change.sign ?? s, 'cf-connecting-ip': this.ip,
        ...(change.headers || {}), ...(body === undefined ? {} : { 'content-length': String((change.send ?? data).length) }) } });
    const raw = Buffer.from(await r.arrayBuffer());
    let value = null; try { value = JSON.parse(raw.toString()); } catch { /* a file */ }
    return { status: r.status, raw, value, headers: r.headers };
  }
  ask(name, model = 'Poco F7') { return this.call('POST', '/v1/devices', { key: this.key, name, model }); }
}

before(async () => {
  mf = new Miniflare({ modules: true, script: readFileSync(at('worker.js'), 'utf8'), compatibilityDate: '2026-01-01',
    d1Databases: ['DB'], r2Buckets: ['MODS'], bindings: { OWNER_KEY } });
  const db = await mf.getD1Database('DB');
  const sql = readFileSync(at('schema.sql'), 'utf8').replace(/--.*$/gm, '');
  for (const s of sql.split(';')) if (s.trim()) await db.prepare(s.trim()).run();
});
after(() => mf.dispose());
const refused = (r, status, type) => assert.deepEqual([r.status, r.value?.type], [status, type]);

test('asking, approving, downloading, blocking', async () => {
  const owner = new Phone(), pedro = new Phone(), zip = Buffer.from('PK the zip '.repeat(5000));
  refused(await pedro.call('GET', '/v1/mods'), 401, 'unknown-phone');
  assert.equal((await owner.ask('Jose')).status, 201);
  refused(await owner.call('POST', '/v1/owner', { key: 'otra' }), 403, 'wrong-key');
  assert.equal((await owner.call('POST', '/v1/owner', { key: ` ${OWNER_KEY}` })).value.role, 'owner');
  assert.equal((await owner.call('PUT', '/v1/mods/ashley-remake?version=5&name=Ashley%20Remake', zip)).status, 201);

  const asked = await pedro.ask('Pe\u202edro\n', 'Odin 2 Portal');
  assert.deepEqual([asked.status, asked.value.status, asked.value.name], [201, 'pending', 'Pe dro']);
  assert.equal((await pedro.ask('Pedro')).value.name, 'Pedro');
  refused(await pedro.call('GET', '/v1/mods'), 403, 'pending');
  refused(await pedro.call('GET', '/v1/mods/ashley-remake/file'), 403, 'pending');
  refused(await pedro.call('GET', '/v1/devices'), 403, 'pending');

  const list = (await owner.call('GET', '/v1/devices')).value.devices;
  assert.deepEqual(list.map((d) => [d.name, d.status]), [['Pedro', 'pending'], ['Jose', 'approved']]);
  assert.equal('key' in list[0], false);
  assert.equal((await owner.call('PUT', `/v1/devices/${pedro.id}`, { status: 'approved' })).value.status, 'approved');
  const mods = (await pedro.call('GET', '/v1/mods')).value.mods;
  assert.deepEqual([mods[0].id, mods[0].version, mods[0].size, mods[0].sha256], ['ashley-remake', 5, zip.length, sha(zip)]);
  const file = await pedro.call('GET', '/v1/mods/ashley-remake/file');
  assert.equal(file.status, 200); assert.deepEqual(file.raw, zip); assert.equal(file.headers.get('x-sha256'), sha(zip));

  // a player is no owner
  refused(await pedro.call('GET', '/v1/devices'), 403, 'not-owner');
  refused(await pedro.call('PUT', '/v1/mods/x?version=1&name=x', zip), 403, 'not-owner');
  refused(await pedro.call('DELETE', '/v1/mods/ashley-remake'), 403, 'not-owner');
  refused(await pedro.call('PUT', `/v1/devices/${owner.id}`, { status: 'blocked' }), 403, 'not-owner');

  // an update takes the old file's place in the bucket
  const zip6 = Buffer.from('PK six');
  assert.equal((await owner.call('PUT', '/v1/mods/ashley-remake?version=6&name=Ashley%20Remake', zip6)).status, 200);
  assert.deepEqual((await pedro.call('GET', '/v1/mods/ashley-remake/file')).raw, zip6);
  assert.equal((await (await mf.getR2Bucket('MODS')).list()).objects.length, 1);

  await owner.call('PUT', `/v1/devices/${pedro.id}`, { status: 'blocked' });
  refused(await pedro.call('GET', '/v1/mods/ashley-remake/file'), 403, 'blocked');
  assert.equal((await pedro.ask('Pedro otra vez')).value.status, 'blocked');  // asking anew opens nothing
  refused(await owner.call('PUT', `/v1/devices/${owner.id}`, { status: 'blocked' }), 409, 'own-phone');
  assert.equal((await owner.call('DELETE', '/v1/mods/ashley-remake')).status, 200);
  refused(await owner.call('GET', '/v1/mods/ashley-remake/file'), 404, 'not-found');
});

test('signatures', async () => {
  const a = new Phone(), b = new Phone();
  await a.ask('A'); await b.ask('B');
  refused(await b.call('GET', '/v1/devices/me', undefined, { id: a.id }), 401, 'signature');  // another's name on it
  refused(await a.call('GET', '/v1/devices/me', undefined, { time: Math.floor(Date.now() / 1000) - 900 }), 401, 'clock');
  refused(await a.call('GET', '/v1/devices/me', undefined, { signedPath: '/v1/mods' }), 401, 'signature');
  refused(await a.call('GET', '/v1/devices/me', undefined, { sign: '00'.repeat(64) }), 401, 'signature');
  refused(await a.call('GET', '/v1/devices/me', undefined, { sign: "' OR 1=1--" }), 401, 'signature');
  refused(await a.call('POST', '/v1/owner', { key: 'x' }, { send: Buffer.from('{"key":"y"}') }), 401, 'signature');
  const c = new Phone(); c.id = a.id;
  refused(await c.ask('C'), 401, 'signature');
  assert.equal((await a.call('GET', '/v1/devices/me')).value.name, 'A');
});

test('the cards: author, text, kind, picture, downloads', async () => {
  const owner = new Phone('10.7.7.7'), ana = new Phone('10.7.7.8');
  await owner.ask('Owner'); await owner.call('POST', '/v1/owner', { key: OWNER_KEY });
  await ana.ask('Ana'); await owner.call('PUT', `/v1/devices/${ana.id}`, { status: 'approved' });
  await owner.call('PUT', '/v1/mods/sg09?version=1&name=SG-09', Buffer.from('PK'));
  const one = async (p) => (await p.call('GET', '/v1/mods')).value.mods.find((m) => m.id === 'sg09');
  assert.deepEqual([(await one(ana)).author, (await one(ana)).picture, (await one(ana)).downloads], ['', '', 0]);
  const jpg = Buffer.concat([Buffer.from([0xff, 0xd8, 0xff, 0xe0]), Buffer.alloc(500, 7)]);
  refused(await ana.call('PUT', '/v1/mods/sg09/card', { author: 'x' }), 403, 'not-owner');
  refused(await ana.call('PUT', '/v1/mods/sg09/picture', jpg), 403, 'not-owner');
  refused(await owner.call('PUT', '/v1/mods/nada/card', { author: 'x' }), 404, 'not-found');
  refused(await owner.call('PUT', '/v1/mods/sg09/picture', Buffer.from('<svg onload=alert(1)>'.repeat(20))), 400, 'no-jpeg');
  refused(await owner.call('PUT', '/v1/mods/sg09/picture', Buffer.concat([jpg, Buffer.alloc(300 * 1024)])), 413, 'too-large');
  refused(await owner.call('PUT', '/v1/mods/sg09/picture', jpg, { send: Buffer.concat([jpg, jpg]) }), 422, 'damaged');
  assert.equal((await owner.call('PUT', '/v1/mods/sg09/picture', jpg)).status, 200);
  assert.deepEqual((await owner.call('PUT', '/v1/mods/sg09/card', { author: 'Dev\nParalax', about: 'La pistola', kind: 'otra' })).value.kind, '');
  await owner.call('PUT', '/v1/mods/sg09/card', { author: 'DevParalax', about: 'La pistola', kind: 'weapon' });
  const m = await one(ana);
  assert.deepEqual([m.author, m.about, m.kind], ['DevParalax', 'La pistola', 'weapon']);
  assert.ok(m.picture.startsWith('sg09/'));  // (the text keeps the picture)
  assert.deepEqual((await ana.call('GET', '/v1/mods/sg09/picture')).raw, jpg);
  refused(await new Phone().call('GET', '/v1/mods/sg09/picture'), 401, 'unknown-phone');
  await ana.call('GET', '/v1/mods/sg09/file'); await ana.call('GET', '/v1/mods/sg09/file'); await owner.call('GET', '/v1/mods/sg09/file');
  assert.equal((await one(ana)).downloads, 2);  // people, not taps
  await owner.call('PUT', '/v1/mods/sg09?version=2&name=SG-09', Buffer.from('PK two'));
  assert.deepEqual([(await one(ana)).version, (await one(ana)).author, (await one(ana)).downloads], [2, 'DevParalax', 2]);
  await owner.call('DELETE', '/v1/mods/sg09');
  refused(await owner.call('GET', '/v1/mods/sg09/picture'), 404, 'not-found');
  assert.equal((await (await mf.getR2Bucket('MODS')).list({ prefix: 'sg09/' })).objects.length, 0);
});

test('two players meet by a code', async () => {
  const ana = new Phone('10.6.0.1'), ben = new Phone('10.6.0.2'), eve = new Phone('10.6.0.3');
  const A = 'CE4-AAAA-BBBB-CCCC', B = 'CE4-DDDD-EEEE-FFFF';
  const open = await ana.call('POST', '/v1/rooms', { key: ana.key, link: A });
  assert.equal(open.status, 201);
  const code = open.value.code, room = `/v1/rooms/${code}`;
  assert.match(code, /^[2-9A-HJKMNP-TV-Z]{6}$/);
  assert.equal((await ana.call('PUT', room, { link: A })).value.link, '');
  refused(await eve.call('PUT', room, { link: B }), 404, 'no-room');  // the code alone tells no address without going in
  assert.equal((await ben.call('POST', room, { key: ben.key, link: B })).value.link, A);
  assert.equal((await ana.call('PUT', room, { link: A })).value.link, B);
  refused(await eve.call('POST', room, { key: eve.key, link: B }), 409, 'room-full');
  refused(await ana.call('POST', room, { key: ana.key, link: A }), 409, 'own-room');
  refused(await eve.call('PUT', room, { link: B }, { id: ana.id }), 401, 'signature');
  assert.equal((await ana.call('PUT', room, { link: 'CE4-NEUE-ADRESSE' })).status, 200);
  assert.equal((await ben.call('POST', room, { key: ben.key, link: B })).value.link, 'CE4-NEUE-ADRESSE');  // again after a break
  await ben.call('DELETE', room);
  assert.equal((await ana.call('PUT', room, { link: A })).value.link, '');
  assert.equal((await eve.call('POST', room, { key: eve.key, link: B })).status, 200);
  await ana.call('DELETE', room);
  refused(await ben.call('POST', room, { key: ben.key, link: B }), 404, 'no-room');
  refused(await ben.call('POST', '/v1/rooms', { key: ben.key, link: 'http://x' }), 400, 'bad-request');
  refused(await ben.call('GET', '/v1/mods'), 401, 'unknown-phone');  // the mods stay shut
  // an old one is gone, and its addresses with the next one opened
  const db = await mf.getD1Database('DB');
  // back to a game: the same letters again, unless somebody else has them
  assert.equal((await ana.call('POST', '/v1/rooms', { key: ana.key, link: A, code: 'K7M4PX' })).value.code, 'K7M4PX');
  assert.notEqual((await eve.call('POST', '/v1/rooms', { key: eve.key, link: B, code: 'K7M4PX' })).value.code, 'K7M4PX');
  await db.prepare('DELETE FROM rooms').run();
  const old = (await ana.call('POST', '/v1/rooms', { key: ana.key, link: A })).value.code;
  await db.prepare('UPDATE rooms SET host_seen = host_seen - 700').run();
  refused(await ben.call('POST', `/v1/rooms/${old}`, { key: ben.key, link: B }), 404, 'no-room');
  await ben.call('POST', '/v1/rooms', { key: ben.key, link: B });
  assert.equal((await db.prepare('SELECT COUNT(*) AS n FROM rooms').first()).n, 1);
  let last; for (let i = 0; i < 31; i++) last = await eve.call('POST', '/v1/rooms/222222', { key: eve.key, link: B });
  refused(last, 429, 'too-many');
});

test('a damaged upload, bad names, limits', async () => {
  const owner = new Phone('10.9.9.9'); await owner.ask('Owner');
  await owner.call('POST', '/v1/owner', { key: OWNER_KEY });
  const zip = Buffer.from('PK good');
  refused(await owner.call('PUT', '/v1/mods/bad?version=1&name=Bad', zip, { send: Buffer.from('PK evil') }), 422, 'damaged');
  refused(await owner.call('GET', '/v1/mods/bad/file'), 404, 'not-found');
  refused(await owner.call('PUT', '/v1/mods/..%2Fx?version=1&name=x', zip), 400, 'bad-request');
  refused(await owner.call('PUT', '/v1/mods/x?version=0&name=x', zip), 400, 'bad-request');
  refused(await owner.call('PUT', `/v1/devices/${new Phone().id}`, { status: 'approved' }), 404, 'not-found');
  refused(await owner.call('GET', '/v2/mods'), 404, 'not-found');
  for (let i = 0; i < 4; i++) refused(await owner.call('POST', '/v1/owner', { key: 'guess' }), 403, 'wrong-key');
  refused(await owner.call('POST', '/v1/owner', { key: OWNER_KEY }), 429, 'too-many');
  const many = [];
  for (let i = 0; i < 6; i++) many.push((await new Phone('10.8.8.8').ask(`P${i}`)).status);
  assert.deepEqual(many, [201, 201, 201, 201, 201, 429]);
});

test('a mod\'s page: the long text and its pictures', async () => {
  const owner = new Phone(), ana = new Phone(), jpg = (n) => Buffer.concat([Buffer.from([0xff, 0xd8, 0xff, 0xe0]), Buffer.alloc(400, n)]);
  await owner.ask('Jose'); await owner.call('POST', '/v1/owner', { key: OWNER_KEY });
  await ana.ask('Ana'); await owner.call('PUT', `/v1/devices/${ana.id}`, { status: 'approved' });
  await owner.call('PUT', '/v1/mods/iglesia?version=1&name=Iglesia', Buffer.from('PK iglesia'));
  const one = async () => (await ana.call('GET', '/v1/mods')).value.mods.find((m) => m.id === 'iglesia');
  assert.deepEqual([(await one()).details, (await one()).shots], ['', '']);
  const details = 'Ashley y Leon.\r\n\r\n\r\n\r\n- Animación nueva\n- ' + 'á'.repeat(1000);
  assert.equal((await owner.call('PUT', '/v1/mods/iglesia/card', { author: 'J', about: 'La escena', kind: 'play', details })).status, 200);
  assert.ok((await one()).details.startsWith('Ashley y Leon.\n\n- Animación nueva\n- ááá'));
  await owner.call('PUT', '/v1/mods/iglesia/card', { author: 'J', about: 'Otra', kind: 'play' });  // (an app from before)
  assert.ok((await one()).details.length > 900);
  refused(await ana.call('PUT', '/v1/mods/iglesia/picture/1', jpg(1)), 403, 'not-owner');
  refused(await owner.call('PUT', '/v1/mods/iglesia/picture/5', jpg(1)), 404, 'not-found');
  refused(await owner.call('GET', '/v1/mods/iglesia/file/1'), 404, 'not-found');
  for (const n of [1, 2]) assert.equal((await owner.call('PUT', `/v1/mods/iglesia/picture/${n}`, jpg(7))).status, 200);
  assert.match((await one()).shots, /^1:iglesia\/1-[0-9a-f]{16}\.jpg 2:iglesia\/2-[0-9a-f]{16}\.jpg$/);
  assert.equal((await one()).picture, '');
  refused(await ana.call('DELETE', '/v1/mods/iglesia/picture/1'), 403, 'not-owner');
  assert.equal((await owner.call('DELETE', '/v1/mods/iglesia/picture/1')).status, 200);
  refused(await ana.call('GET', '/v1/mods/iglesia/picture/1'), 404, 'not-found');
  assert.deepEqual((await ana.call('GET', '/v1/mods/iglesia/picture/2')).raw, jpg(7));
  assert.equal((await owner.call('DELETE', '/v1/mods/iglesia')).status, 200);
  assert.equal((await (await mf.getR2Bucket('MODS')).list({ prefix: 'iglesia/' })).objects.length, 0);
});

test('a mod in parts, and a download that goes on', async () => {
  const owner = new Phone(), ana = new Phone();
  await owner.ask('Jose'); await owner.call('POST', '/v1/owner', { key: OWNER_KEY });
  await ana.ask('Ana'); await owner.call('PUT', `/v1/devices/${ana.id}`, { status: 'approved' });
  const PART = 5 * 1024 * 1024, whole = Buffer.alloc(PART * 2 + 777); for (let i = 0; i < whole.length; i += 97) whole[i] = i % 251;
  const sha256 = sha(whole), at = '/v1/mods/doblaje/upload';
  refused(await ana.call('POST', at, { version: 1, sha256 }), 403, 'not-owner');
  refused(await owner.call('POST', at, { version: 0, sha256 }), 400, 'bad-request');
  const upload = (await owner.call('POST', at, { version: 1, sha256 })).value.upload, q = `?u=${encodeURIComponent(upload)}&version=1&sha256=${sha256}`;
  assert.ok(upload);
  const parts = [];
  for (let n = 1; n <= 3; n++) {
    const r = await owner.call('PUT', `${at}/${n}${q}`, whole.subarray((n - 1) * PART, n * PART));
    assert.equal(r.status, 200); parts.push({ partNumber: n, etag: r.value.etag });
  }
  refused(await ana.call('PUT', `${at}/1${q}`, Buffer.from('x')), 403, 'not-owner');
  assert.ok(!(await owner.call('GET', '/v1/mods')).value.mods.some((m) => m.id === 'doblaje'));
  assert.equal((await owner.call('POST', `${at}/done`, { upload, version: 1, name: 'Doblaje', sha256, size: whole.length, parts })).status, 201);
  const m = (await ana.call('GET', '/v1/mods')).value.mods.find((x) => x.id === 'doblaje');
  assert.deepEqual([m.size, m.sha256, m.version], [whole.length, sha256, 1]);
  const first = await ana.call('GET', '/v1/mods/doblaje/file');
  assert.equal(sha(first.raw), sha256);
  const rest = await ana.call('GET', '/v1/mods/doblaje/file', undefined, { headers: { range: `bytes=${PART + 5}-` } });
  assert.equal(rest.status, 206); assert.ok(rest.raw.equals(whole.subarray(PART + 5)));
  refused(await ana.call('GET', '/v1/mods/doblaje/file', undefined, { headers: { range: `bytes=${whole.length}-` } }), 416, 'range');
  // a wrong size: not kept, the one before stays; one given up
  const u2 = (await owner.call('POST', at, { version: 2, sha256 })).value.upload, q2 = `?u=${encodeURIComponent(u2)}&version=2&sha256=${sha256}`;
  const e2 = (await owner.call('PUT', `${at}/1${q2}`, Buffer.from('short'))).value.etag;
  refused(await owner.call('POST', `${at}/done`, { upload: u2, version: 2, name: 'Doblaje', sha256, size: 6, parts: [{ partNumber: 1, etag: e2 }] }), 422, 'damaged');
  assert.equal((await ana.call('GET', '/v1/mods')).value.mods.find((x) => x.id === 'doblaje').version, 1);
  const u3 = (await owner.call('POST', at, { version: 3, sha256 })).value.upload;
  assert.equal((await owner.call('DELETE', `${at}?u=${encodeURIComponent(u3)}&version=3&sha256=${sha256}`)).status, 200);
});

test('open to everybody, and by request again', async () => {
  const owner = new Phone('10.7.7.7'), waits = new Phone('10.7.7.8'), bad = new Phone('10.7.7.9'), anna = new Phone('10.7.7.10');
  await owner.ask('Owner');
  const db = await mf.getD1Database('DB');
  await db.prepare('DELETE FROM tries').run();
  await owner.call('POST', '/v1/owner', { key: OWNER_KEY });
  await waits.ask('Waits'); await bad.ask('Bad');
  await owner.call('PUT', `/v1/devices/${bad.id}`, { status: 'blocked' });
  assert.deepEqual((await anna.call('GET', '/v1/access')).value, { open: false });  // no phone of ours yet
  refused(await waits.call('PUT', '/v1/access', { open: true }), 403, 'pending');
  refused(await owner.call('PUT', '/v1/access', { open: 'yes' }), 400, 'bad-request');
  assert.deepEqual((await owner.call('PUT', '/v1/access', { open: true })).value, { open: true });
  assert.equal((await waits.call('GET', '/v1/mods')).status, 200);  // who waited is in
  refused(await waits.call('PUT', '/v1/access', { open: false }), 403, 'not-owner');
  refused(await bad.call('GET', '/v1/mods'), 403, 'blocked');
  assert.equal((await bad.ask('Bad')).value.status, 'blocked');
  assert.deepEqual((await anna.call('GET', '/v1/access')).value, { open: true });
  assert.deepEqual([(await anna.ask('Player', '')).value.status, (await anna.call('GET', '/v1/mods')).status], ['approved', 200]);
  const many = [];
  for (let i = 0; i < 12; i++) many.push((await new Phone('10.7.8.8').ask('Player', '')).value.status);
  assert.ok(many.every((x) => x === 'approved'));  // one address, many people
  await owner.call('PUT', '/v1/access', { open: false });
  assert.equal((await new Phone('10.7.7.11').ask('Late')).value.status, 'pending');
  assert.equal((await anna.call('GET', '/v1/mods')).status, 200);  // who is in stays
});

test('the app: ours for the owner, the public one for everybody else', async () => {
  const owner = new Phone('10.6.6.1'), anna = new Phone('10.6.6.2'), bad = new Phone('10.6.6.3');
  const db = await mf.getD1Database('DB'), bucket = await mf.getR2Bucket('MODS');
  await db.prepare('DELETE FROM tries').run();
  await owner.ask('Owner'); await owner.call('POST', '/v1/owner', { key: OWNER_KEY });
  await anna.ask('Anna'); await bad.ask('Bad'); await owner.call('PUT', `/v1/devices/${bad.id}`, { status: 'blocked' });
  assert.deepEqual((await owner.call('GET', '/v1/app')).value, { build: 0 });
  const apk = {};
  for (const [n, branch] of [[701, 'mods/free-movement'], [702, 'mods/publica'], [703, 'mods/free-movement'], [704, 'mods/publica']]) {
    apk[n] = Buffer.from(`APK ${n} `.repeat(3000));
    await bucket.put(`app-${n}.apk`, apk[n]);
    await db.prepare('INSERT INTO builds (build, branch, commit_id, version, size, sha256, object, notes, made) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)')
      .bind(n, branch, 'abc', '1.3.0', apk[n].length, sha(apk[n]), `app-${n}.apk`, `[es]\nN${n}`, 5).run();
  }
  assert.deepEqual((await anna.call('GET', '/v1/app')).value, { build: 0 });  // nothing given out yet (and she still waits)
  assert.equal((await owner.call('GET', '/v1/app')).value.build, 703);  // (704 is the other branch's)
  refused(await anna.call('GET', '/v1/app/file?build=703'), 404, 'not-found');
  refused(await anna.call('GET', '/v1/app/builds'), 403, 'not-owner');
  refused(await anna.call('PUT', '/v1/app/public', { build: 703 }), 403, 'not-owner');
  refused(await owner.call('PUT', '/v1/app/public', { build: 999 }), 404, 'not-found');
  assert.equal((await owner.call('PUT', '/v1/app/public', { build: 702 })).value.public, 702);
  const got = (await anna.call('GET', '/v1/app')).value;
  assert.deepEqual([got.build, got.size, got.sha256, 'branch' in got], [702, apk[702].length, sha(apk[702]), false]);
  assert.deepEqual((await anna.call('GET', '/v1/app/file?build=702')).raw, apk[702]);
  const rest = await anna.call('GET', '/v1/app/file?build=702', undefined, { headers: { range: 'bytes=100-' } });
  assert.equal(rest.status, 206); assert.deepEqual(rest.raw, apk[702].subarray(100));
  refused(await anna.call('GET', '/v1/app/file?build=703'), 404, 'not-found');  // ours stays ours
  refused(await bad.call('GET', '/v1/app'), 403, 'blocked');
  assert.deepEqual((await owner.call('GET', '/v1/app/file?build=701')).raw, apk[701]);
  const all = (await owner.call('GET', '/v1/app/builds')).value;
  assert.deepEqual([all.builds.map((b) => b.build), all.public], [[704, 703, 702, 701], 702]);
  await owner.call('PUT', '/v1/app/public', { build: 0 });
  assert.deepEqual((await anna.call('GET', '/v1/app')).value, { build: 0 });
});
