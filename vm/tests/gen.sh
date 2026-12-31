#!/bin/sh
set -e
here=$(cd "$(dirname "$0")" && pwd)
cd "$here/data"
# Short names remain valid when they identify a single world.
resolve() {
  case "$1" in
    */*) set -- "$1.dme" ;;
    *) set -- */"$1.dme" ;;
  esac
  [ "$#" -eq 1 ] && [ -f "$1" ] || return 1
  echo "${1%.dme}"
}

skip() {
  case "$1" in
    loginplace_*|reconnect|client_bounds|varsites_client|client_lists) echo "needs a connected client" ;;
    worldcfg) echo "reads variables that its test sets" ;;
    world_export_net) echo "needs the web servers that its test starts" ;;
    world_export|world_export_yield) echo "makes stock ask the BYOND hub" ;;
    callext) echo "needs the libraries that its test builds" ;;
    rx_budget) echo "has within's own output: stock cannot finish it" ;;
    savefile_hostile|pointer_to_itself) echo "has within's own output: stock crashes on it" ;;
    memcap_leak|noabort_guard) echo "has no expected file" ;;
  esac
}
generate() (
  cd "$here/data/${1%/*}"
  n=${1##*/}
  why=$(skip "$n")
  if [ -n "$why" ]; then echo "$n: skipped, it $why" >&2; exit 0; fi
  "$WITHIN_BYOND/bin/DreamMaker" "$n.dme" >/dev/null
  # `argument += x` becomes a push of the argument: ADDA (0x45) of a var-ref of kind 0xffd9 to PUSHVAR (0x33)
  [ "$n" = range_altered ] && python3 -c 'import sys
b = open(sys.argv[1], "rb").read()
open(sys.argv[1], "wb").write(b.replace(b"\x45\0\xd9\xff", b"\x33\0\xd9\xff"))' "$n.dmb"
  : > "$n.stock.log"
  case "$n" in
    icon_files|icon_export)  # these write files; the texts inside the .dmi files icon_export leaves are recorded too
      root=$(mktemp -d); mkdir "$root/out"; cp "$n.dmb" "$n.rsc" "$root/"
      (cd "$root" && : > log && timeout -k 25 30 "$WITHIN_BYOND/bin/DreamDaemon" "$n.dmb" 0 -trusted -close -log log >/dev/null 2>&1 || true)
      cp "$root/log" "$n.stock.log"
      [ "$n" = icon_files ] || python3 "$here/dmitext.py" "$root/out" > "$n.dmitext"
      rm -rf "${root:?}" ;;
    *) level=trusted; [ "$n" = icon_safety ] && level=safe
       secs=30; [ "$n" = rx_cons ] && secs=900  # its largest patterns take stock minutes
       timeout -k 25 $secs "$WITHIN_BYOND/bin/DreamDaemon" "$n.dmb" 0 -$level -close -log "$n.stock.log" >/dev/null 2>&1 || true ;;
  esac
  awk 'f{print} /^Welcome BYOND!/{f=1}' "$n.stock.log" | awk '/^\*\*\*\*\*/{exit} {print}' | sed -e :a -e '/^\n*$/{$d;N;ba' -e '}' > "$n.expected"
  echo "$n: $(wc -l < "$n.expected") lines"
)

sec_names=${SEC_WORLDS:-}
if [ "$#" -gt 0 ]; then
  for arg do
    world=$(resolve "$arg") || { echo "Unknown or ambiguous world '$arg'. Use subject/name." >&2; exit 1; }
    case "$world" in
      security/*) sec_names="$sec_names ${world##*/}" ;;
      *) generate "$world" ;;
    esac
  done
else
  if [ -z "$SEC_ONLY" ]; then
    for src in */*.dme; do
      case "$src" in security/*) continue ;; esac
      generate "${src%.dme}"
    done
  fi
  if [ -z "$sec_names" ]; then
    for src in security/*.dme; do
      name=${src##*/}
      sec_names="$sec_names ${name%.dme}"
    done
  fi
fi

# The security-level worlds run once per level, from a fixture directory, with the fixture's path folded to W:
#   <root>/ws is the working directory, <root>/wsx a sibling whose name starts with it, <root>/out what the symlinks
#   in ws lead to. within's test (vm_test.cpp, security_levels_match_stock) builds the same tree.
[ -n "$sec_names" ] || exit 0
cd "$here/data/security"
for n in $sec_names; do
  "$WITHIN_BYOND/bin/DreamMaker" "$n.dme" >/dev/null
  for lv in ultrasafe safe trusted; do
    root=$(mktemp -d)
    mkdir -p "$root/ws/sub" "$root/wsx" "$root/out"
    echo a > "$root/ws/rel.txt"; echo b > "$root/ws/sub/in.txt"; echo seed > "$root/ws/seed.txt"; echo d > "$root/ws/del.txt"
    echo e > "$root/wsx/e.txt"; echo o > "$root/outside.txt"; echo x > "$root/out/x.txt"
    cp a1.dmi "$root/ws/ic.dmi"
    ln -s "$root/out" "$root/ws/link"; ln -s "$root/out/x.txt" "$root/ws/fsym.txt"
    cp "$n.dmb" "$root/ws/$n.dmb"
    (cd "$root/ws" && : > "$n.stock.log" && timeout -k 25 30 "$WITHIN_BYOND/bin/DreamDaemon" "$n.dmb" 0 -$lv -invisible -once -log "$n.stock.log" >/dev/null 2>&1 || true)
    awk 'f{print} /^Welcome BYOND!/{f=1}' "$root/ws/$n.stock.log" | awk '/^\*\*\*\*\*/{exit} {print}' | sed -e :a -e '/^\n*$/{$d;N;ba' -e '}' |
      sed -e "s#$root/ws#W#g" -e "s#[^ ']*libbyond\.so#<install>/libbyond.so#" > "$n.$lv.expected"
    rm -rf "$root"
    echo "$n $lv: $(wc -l < "$n.$lv.expected") lines"
  done
done
