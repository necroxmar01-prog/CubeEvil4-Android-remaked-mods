#!/usr/bin/env bash
# Signs APKs with the mods' own key (APK_SIGN_KEY in the environment: a PKCS#12 file as base64, password "cubeevil4", the
# secret is the file itself) by key rotation from the public debug key (.github/ci/debug.keystore), so they install over
# the builds before. Usage: sign_apk.sh <apksigner> <apk>...
set -euo pipefail
tool=$1; shift
root=$(cd "$(dirname "$0")/../.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
chmod 700 "$work"
printf %s "$APK_SIGN_KEY" | tr -d ' \r\n\t' | base64 -d > "$work/own.p12"
old=(--ks "$root/.github/ci/debug.keystore" --ks-pass pass:android)
new=(--ks "$work/own.p12" --ks-pass pass:cubeevil4)
"$tool" rotate --out "$work/lineage" --old-signer "${old[@]}" --new-signer "${new[@]}"
# (tools that know Android 13's own block: the rotation counts from Android 9 on)
since=()
if "$tool" sign --help 2>&1 | grep -q -- --rotation-min-sdk-version; then since=(--rotation-min-sdk-version 28); fi
for apk in "$@"; do
  "$tool" sign "${since[@]}" ${SIGN_EXTRA:-} --lineage "$work/lineage" "${old[@]}" --next-signer "${new[@]}" "$apk"
  "$tool" verify --min-sdk-version 28 --print-certs "$apk" | grep -i 'SHA-256' | head -1
done
