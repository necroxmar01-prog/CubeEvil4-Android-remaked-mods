#!/usr/bin/env bash
# Puts the shop's doorkeeper (worker.js) into the owner's Cloudflare account: the private bucket, the database, the Worker
# and its secret. Safe to run again. Needs CLOUDFLARE_API_TOKEN (Workers Scripts, D1, Workers R2 Storage: Edit; Account
# Settings: Read) and SHOP_OWNER_KEY (16 letters at least) in the environment, and node.
#   deploy.sh          sets everything up
#   deploy.sh address  only prints the shop's address (the app's build, -Pre4.shop)
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
name=cubeevil4-shop
api() {  # method, path[, body]: the answer's JSON
  curl -sS --retry 3 -X "$1" "https://api.cloudflare.com/client/v4$2" -H "Authorization: Bearer $CLOUDFLARE_API_TOKEN" \
    -H 'Content-Type: application/json' ${3:+--data "$3"}
}
get() { python3 -I -c 'import json,sys
v=json.load(sys.stdin)
for k in sys.argv[1].split("."):
    v=(v or {}).get(k) if isinstance(v,dict) or v is None else (v[int(k)] if int(k)<len(v) else None)
print(v if v is not None else "")' "$1"; }
mask() { if [ -n "${GITHUB_ACTIONS:-}" ] && [ -n "$1" ]; then echo "::add-mask::$1" >&2; fi; }

account=$(api GET /accounts | get result.0.id)
if [ -z "$account" ]; then echo "the token opens no Cloudflare account (is it right, has it Account Settings: Read?)" >&2; exit 1; fi
mask "$account"
sub=$(api GET "/accounts/$account/workers/subdomain" | get result.subdomain)
if [ -z "$sub" ] && [ "${1:-}" != address ]; then
  sub="ce4-$(python3 -c 'import secrets; print(secrets.token_hex(5))')"
  api PUT "/accounts/$account/workers/subdomain" "{\"subdomain\":\"$sub\"}" > /dev/null
  sub=$(api GET "/accounts/$account/workers/subdomain" | get result.subdomain)
fi
if [ -z "$sub" ]; then echo "the account has no workers.dev address yet" >&2; exit 1; fi
mask "$sub"
address="https://$name.$sub.workers.dev"
if [ "${1:-}" = address ]; then echo "$address"; exit 0; fi

if [ "${#SHOP_OWNER_KEY}" -lt 16 ]; then echo "SHOP_OWNER_KEY is missing or shorter than 16 letters" >&2; exit 1; fi
export CLOUDFLARE_ACCOUNT_ID=$account WRANGLER_SEND_METRICS=false CI=1
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cp "$here/worker.js" "$here/schema.sql" "$work/"
cd "$work"
wrangler() { npx --yes wrangler@4 "$@"; }
db() { api GET "/accounts/$account/d1/database?name=$name" | get result.0.uuid; }
id=$(db)
if [ -z "$id" ]; then api POST "/accounts/$account/d1/database" "{\"name\":\"$name\"}" | get success; id=$(db); fi
if [ -z "$id" ]; then echo "no database (has the token D1: Edit?)" >&2; exit 1; fi
mask "$id"
if [ "$(api GET "/accounts/$account/r2/buckets/$name" | get success)" != True ]; then
  made=$(api POST "/accounts/$account/r2/buckets" "{\"name\":\"$name\"}")
  if [ "$(get success <<< "$made")" != True ]; then
    echo "no bucket: $(get errors.0.message <<< "$made") (is R2 switched on in the account, has the token Workers R2 Storage: Edit?)" >&2; exit 1
  fi
fi
cat > wrangler.json <<J
{"name": "$name", "main": "worker.js", "compatibility_date": "2026-01-01", "workers_dev": true, "preview_urls": false,
 "observability": {"enabled": true},
 "d1_databases": [{"binding": "DB", "database_name": "$name", "database_id": "$id"}],
 "r2_buckets": [{"binding": "MODS", "bucket_name": "$name"}]}
J
wrangler d1 execute "$name" --remote --yes --file schema.sql > /dev/null
wrangler deploy > deploy.log 2>&1 || { sed 's/^/  /' deploy.log >&2; exit 1; }
printf %s "$SHOP_OWNER_KEY" | wrangler secret put OWNER_KEY > /dev/null
# it answers, and lets nobody in unsigned
for _ in $(seq 1 24); do
  answer=$(curl -sS "$address/v1/mods" || true)
  if grep -q unknown-phone <<< "$answer"; then echo "the shop is open: a stranger gets \"unknown-phone\""; exit 0; fi
  sleep 5
done
echo "the shop does not answer yet: $answer" >&2; exit 1
