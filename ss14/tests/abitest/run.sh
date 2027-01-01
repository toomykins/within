#!/bin/bash
# run.sh <work dir> <within_d>: builds libfugue_bridge and abitest, and plays ../world/abi.dmb with them on a within_d,
# whose trusted link is tested too. Needs a .NET 10 `dotnet` on PATH. Exit code 0 = passed on every server.
set -e
[[ $# == 2 ]] || { echo "usage: run.sh <work dir> <within_d>" >&2; exit 2; }
here=$(dirname "$(realpath "$0")"); mkdir -p "$1"; work=$(realpath "$1"); within=$(realpath "$2")
byondlib=${WITHIN_BYOND:+$WITHIN_BYOND/bin}
unset LD_LIBRARY_PATH  # a library for another program must not reach dotnet
cmake -S "$here/../../native" -B "$work/native" -G Ninja >"$work/build.log"
ninja -C "$work/native" -j "${JOBS:-4}" >>"$work/build.log" || { tail -20 "$work/build.log"; exit 1; }
dotnet build "$here" -c Release -v q -nologo -o "$work/bin" --artifacts-path "$work/obj" >>"$work/build.log" ||
    { grep error "$work/build.log" | sort -u; exit 1; }
cp "$work/native/libfugue_bridge.so" "$work/bin/"
run=$(mktemp -d "$work/run.XXXXXX"); mkdir "$run/home" "$run/dd" "$run/within"
for d in dd within; do cp "$here"/../world/abi.{dmb,rsc} "$run/$d/"; done
pids=(); trap 'kill "${pids[@]}" 2>/dev/null; wait "${pids[@]}" 2>/dev/null || true' EXIT
port=$((41000 + $$ % 2000 * 2))
listening() { for _ in $(seq 80); do ss -ltnH "sport = :$1" | grep -q . && return; sleep .1; done; echo "nothing listens on $1"; return 1; }
if [[ $byondlib ]]; then
    cd "$run/dd"; HOME=$run/home LD_LIBRARY_PATH=$byondlib timeout -k 2 60 "$byondlib/DreamDaemon" abi.dmb $port -trusted -invisible >out.txt 2>&1 & pids+=($!)
fi
(umask 077; head -c 32 /dev/urandom | base64 >"$run/secret")
cd "$run/within"; HOME=$run/home timeout -k 2 60 "$within" -bridge-secret "$run/secret" -dmb abi.dmb -listen 127.0.0.1:$((port + 1)) -trusted >out.txt 2>&1 & pids+=($!)
cd "$run"; tests=()
one() { listening "$2" && timeout 50 "$work/bin/abitest" 127.0.0.1 "$2" "$run/state-$1" $3 >"$run/$1.result" 2>&1; }
if [[ $byondlib ]]; then one dd $port & tests+=($!); fi
one within $((port + 1)) "$run/secret" & tests+=($!)
rc=0; for t in "${tests[@]}"; do wait "$t" || rc=1; done
for r in *.result; do echo "== ${r%.result}"; cat "$r"; done
exit $rc
