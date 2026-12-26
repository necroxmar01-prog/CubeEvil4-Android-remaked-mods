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
CREATE TABLE IF NOT EXISTS tries (what TEXT NOT NULL, who TEXT NOT NULL, at INTEGER NOT NULL);
CREATE INDEX IF NOT EXISTS tries_at ON tries (what, at);
