#!/bin/sh
set -e
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
[ $# -gt 0 ] || set -- database_probe database_reader database_release database_close database_reuse database_blob
for n in "$@"; do
  dir="$work/$n"
  [ "$n" = database_reader ] && dir="$work/database_probe"
  mkdir -p "$dir"
  cp "$here/data/$n.dme" "$dir/$n.dme"
  (cd "$dir" && "$WITHIN_BYOND/bin/DreamMaker" "$n.dme" >/dev/null)
  cp "$dir/$n.dmb" "$here/data/$n.dmb"
  (cd "$dir" && : > "$n.stock.log" && timeout 60 "$WITHIN_BYOND/bin/DreamDaemon" "$n.dmb" 0 -trusted -close -log "$n.stock.log" >/dev/null 2>&1 || true)
  grep -E '^(R:|\[Migrations\])' "$dir/$n.stock.log" > "$here/data/$n.expected"
  echo "$n: $(wc -l < "$here/data/$n.expected") lines"
done
echo "stock database files left in $work"
