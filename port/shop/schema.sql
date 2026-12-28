CREATE TABLE IF NOT EXISTS devices (
  id TEXT PRIMARY KEY,            -- SHA-256 of the public key, hex
  key TEXT NOT NULL,              -- the public key (SubjectPublicKeyInfo, hex)
  name TEXT NOT NULL,
  model TEXT NOT NULL,
  role TEXT NOT NULL DEFAULT 'player',      -- player | owner
  status TEXT NOT NULL DEFAULT 'pending',   -- pending | approved | blocked
  asked INTEGER NOT NULL,
  seen INTEGER NOT NULL
);
CREATE TABLE IF NOT EXISTS mods (
  id TEXT PRIMARY KEY,
  name TEXT NOT NULL,
  version INTEGER NOT NULL,
  size INTEGER NOT NULL,
  sha256 TEXT NOT NULL,
  object TEXT NOT NULL,           -- its file's name in the bucket
  updated INTEGER NOT NULL
);
-- what a card of the list shows; a table of its own, so a shop from before needs no change
CREATE TABLE IF NOT EXISTS cards (
  id TEXT PRIMARY KEY,            -- the mod's
  author TEXT NOT NULL DEFAULT '',
  about TEXT NOT NULL DEFAULT '',
  kind TEXT NOT NULL DEFAULT '',            -- character | weapon | play | sound
  picture TEXT NOT NULL DEFAULT ''          -- its picture's name in the bucket
);
-- a mod's page: the long text, and up to four pictures (the card's square one is cards.picture)
CREATE TABLE IF NOT EXISTS pages (id TEXT PRIMARY KEY, details TEXT NOT NULL DEFAULT '');
CREATE TABLE IF NOT EXISTS shots (mod TEXT NOT NULL, place INTEGER NOT NULL, picture TEXT NOT NULL, PRIMARY KEY (mod, place)) WITHOUT ROWID;
-- which phone took which mod: downloads count people, not taps
CREATE TABLE IF NOT EXISTS taken (mod TEXT NOT NULL, device TEXT NOT NULL, PRIMARY KEY (mod, device)) WITHOUT ROWID;
-- two players meet by a short code: each one's link (its network address, runtime/net_link.cpp) for the other, for minutes
CREATE TABLE IF NOT EXISTS rooms (
  code TEXT PRIMARY KEY,
  host TEXT NOT NULL, host_key TEXT NOT NULL, host_link TEXT NOT NULL, host_seen INTEGER NOT NULL,
  guest TEXT NOT NULL DEFAULT '', guest_key TEXT NOT NULL DEFAULT '', guest_link TEXT NOT NULL DEFAULT '', guest_seen INTEGER NOT NULL DEFAULT 0
);
CREATE INDEX IF NOT EXISTS rooms_host ON rooms (host);
CREATE TABLE IF NOT EXISTS tries (what TEXT NOT NULL, who TEXT NOT NULL, at INTEGER NOT NULL);
CREATE INDEX IF NOT EXISTS tries_at ON tries (what, at);
-- 'open' = '1': whoever asks for access is in at once
CREATE TABLE IF NOT EXISTS settings (name TEXT PRIMARY KEY, value TEXT NOT NULL) WITHOUT ROWID;
-- the app's own builds (app_build.sh, from GitHub Actions); settings 'public': the build everybody gets
CREATE TABLE IF NOT EXISTS builds (
  build INTEGER PRIMARY KEY,      -- the run's number, in the APK as re4.build
  branch TEXT NOT NULL, commit_id TEXT NOT NULL, version TEXT NOT NULL,
  size INTEGER NOT NULL, sha256 TEXT NOT NULL, object TEXT NOT NULL, notes TEXT NOT NULL DEFAULT '', made INTEGER NOT NULL
);
