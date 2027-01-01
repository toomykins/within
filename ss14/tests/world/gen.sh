#!/bin/sh
set -e
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
cp "$here"/*.dmm "$here"/*.dmi "$here"/*.wav "$tmp/"
cd "$tmp"
for source in "$here"/*.dm; do
  n=$(basename "$source" .dm)
  cp "$source" "$n.dme"
  HOME=$tmp LD_LIBRARY_PATH=$WITHIN_BYOND/bin "$WITHIN_BYOND/bin/DreamMaker" "$n.dme"
  cp "$n.dmb" "$here/"
  [ ! -e "$n.rsc" ] || cp "$n.rsc" "$here/"
done
rm -r -- "${tmp:?}"
