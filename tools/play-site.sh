#!/bin/sh
# The GitHub Pages site: web/index.html, EmulatorJS with only the mGBA core
# (from npm, pinned), and the ROM from the newest release, checked against
# its SHA256SUMS. Needs npm and gh (GitHub Actions has both).
#   tools/play-site.sh <out dir>      (the out dir must not exist yet)
set -eu
EJS=4.2.3
CORE=mgba
ROM=RollingRob.gba
OUT=${1:-site}
[ ! -e "$OUT" ] || { echo "$OUT already exists"; exit 1; }
TMP=$(mktemp -d)
mkdir -p "$OUT/data/cores/reports" "$TMP/ejs" "$TMP/core" "$TMP/rom"
(cd "$TMP" && npm pack --silent "@emulatorjs/emulatorjs@$EJS" "@emulatorjs/core-$CORE@$EJS" >/dev/null)
tar -xzf "$TMP/emulatorjs-emulatorjs-$EJS.tgz" -C "$TMP/ejs"
tar -xzf "$TMP/emulatorjs-core-$CORE-$EJS.tgz" -C "$TMP/core"
cp -R "$TMP/ejs/package/data/." "$OUT/data/"
cp "$TMP/ejs/package/LICENSE" "$OUT/data/LICENSE-EmulatorJS.txt"
cp "$TMP/core/package/"*.data "$OUT/data/cores/"
cp "$TMP/core/package/reports/"*.json "$OUT/data/cores/reports/"
gh release download --pattern "$ROM" --pattern SHA256SUMS --dir "$TMP/rom"
(cd "$TMP/rom" && sha256sum -c SHA256SUMS)
cp "$TMP/rom/$ROM" "$OUT/"
cp web/index.html "$OUT/"
touch "$OUT/.nojekyll"
du -sh "$OUT"
