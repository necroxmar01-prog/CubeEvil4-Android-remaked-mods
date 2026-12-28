#!/usr/bin/env bash
# Puts a built, signed APK into the shop's private bucket, so that the app can update itself (worker.js /v1/app). The owner's
# phones get the newest of mods/free-movement by themselves; everybody else what the owner gives out in the app.
#   app_build.sh <apk> <build number> <branch> <commit> <notes file>
# Needs CLOUDFLARE_API_TOKEN. Keeps the newest five of a branch and the public one.
set -euo pipefail
apk=$1 build=$2 branch=$3 commit=$4 notes=$5 name=cubeevil4-shop keep=5
[[ $build =~ ^[0-9]+$ ]]
api=https://api.cloudflare.com/client/v4
auth=(-H "Authorization: Bearer $CLOUDFLARE_API_TOKEN")
field() { python3 -I -c 'import json,sys
v=json.load(sys.stdin)
for k in sys.argv[1].split("."):
    v=v[int(k)] if isinstance(v,list) and int(k)<len(v) else v.get(k) if isinstance(v,dict) else None
print("" if v is None else v)' "$1"; }
mask() { if [ -n "${GITHUB_ACTIONS:-}" ] && [ -n "$1" ]; then echo "::add-mask::$1" >&2; fi; }
account=$(curl -sS --retry 3 "${auth[@]}" "$api/accounts" | field result.0.id); mask "$account"
db=$(curl -sS --retry 3 "${auth[@]}" "$api/accounts/$account/d1/database?name=$name" | field result.0.uuid); mask "$db"
[ -n "$account" ] && [ -n "$db" ] || { echo "no shop in the account" >&2; exit 1; }
query() {  # the SQL, then its values: the answer's JSON
  python3 -I -c 'import json,sys; print(json.dumps({"sql": sys.argv[1], "params": sys.argv[2:]}))' "$@" |
    curl -sS --retry 3 "${auth[@]}" -H 'Content-Type: application/json' --data-binary @- "$api/accounts/$account/d1/database/$db/query"
}
objects=$api/accounts/$account/r2/buckets/$name/objects
sum=$(sha256sum "$apk" | cut -d' ' -f1) size=$(stat -c %s "$apk")
version=$(sed -n "s/^ *versionName '\\([0-9.]*\\)'.*/\\1/p" "$(dirname "$0")/../android-decomp/app/build.gradle" | head -1)
[ -n "$version" ]
object=app-$build-${sum:0:16}.apk
up=$(curl -sS --retry 3 -X PUT "${auth[@]}" -H 'Content-Type: application/vnd.android.package-archive' -T "$apk" "$objects/$object" | field success)
[ "$up" = True ] || { echo "the APK did not go up" >&2; exit 1; }
put=$(query "INSERT INTO builds (build, branch, commit_id, version, size, sha256, object, notes, made)
  VALUES (CAST(? AS INTEGER), ?, ?, ?, CAST(? AS INTEGER), ?, ?, ?, unixepoch())
  ON CONFLICT (build) DO UPDATE SET size = excluded.size, sha256 = excluded.sha256, object = excluded.object, notes = excluded.notes, made = excluded.made" \
  "$build" "$branch" "$commit" "$version" "$size" "$sum" "$object" "$(head -c 3000 "$notes")" | field success)
[ "$put" = True ] || { echo "the build is not in the list (is the shop's database up to date?)" >&2; exit 1; }
query "SELECT build, object FROM builds WHERE branch = ? AND CAST(build AS TEXT) NOT IN (SELECT value FROM settings WHERE name = 'public')
  ORDER BY build DESC LIMIT 100 OFFSET $keep" "$branch" |
  python3 -I -c 'import json,sys
for r in json.load(sys.stdin)["result"][0]["results"]: print(r["build"], r["object"])' | while read -r old file; do
    curl -sS -X DELETE "${auth[@]}" "$objects/$file" > /dev/null && query "DELETE FROM builds WHERE build = CAST(? AS INTEGER)" "$old" > /dev/null </dev/null
    echo "build $old went"
  done
echo "build $build of $branch ($size bytes) is in the shop"
