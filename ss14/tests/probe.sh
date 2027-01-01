#!/bin/bash
# probe.sh <bridge> <opendream checkout> <work dir> <within_d>: a headless OpenDream client plays in world/abi.dmb
# through the bridge, on a within_d. <bridge> is the folder ../build.sh made, and the checkout the one it built, of
# which only the client is used. Needs .NET 10 for the client. With SHOW=<display>, the client also draws there and its
# window is captured to <work dir>.
[[ $# == 4 ]] || { echo "usage: probe.sh <bridge> <opendream checkout> <work dir> <within_d>" >&2; exit 2; }
bridge=$(realpath "$1"); od=$(realpath "$2"); mkdir -p "$3"; work=$(realpath "$3"); within=$(realpath "$4")
here=$(dirname "$(realpath "$0")"); byond=${WITHIN_BYOND:+$WITHIN_BYOND/bin}
unset LD_LIBRARY_PATH DISPLAY WAYLAND_DISPLAY DBUS_SESSION_BUS_ADDRESS
export HOME=$work/home; mkdir -p "$HOME"
until_log() {  # pattern, log, tenths of a second, the process writing it
    for _ in $(seq "$3"); do grep -q -- "$1" "$2" 2>/dev/null && return; kill -0 "$4" 2>/dev/null || return 1; sleep .1; done; return 1
}
play() {  # tag, port
    local tag=$1 port=$2 d=$work/$1 pids=()
    export XDG_DATA_HOME=$d/share XDG_RUNTIME_DIR=$d/rt; mkdir -p "$XDG_DATA_HOME" "$XDG_RUNTIME_DIR" "$d/world"
    chmod 700 "$XDG_RUNTIME_DIR"; cp "$here"/world/abi.{dmb,rsc} "$d/world/"; cd "$d/world" || return 1
    serve() {
        if [[ $tag == dd ]]; then
            LD_LIBRARY_PATH=$byond exec timeout -k 2 110 "$byond/DreamDaemon" abi.dmb $port -trusted -invisible
        else
            exec timeout -k 2 110 "$within" -dmb abi.dmb -listen 127.0.0.1:$port -trusted
        fi
    }
    serve >"$d/world.log" 2>&1 & pids+=($!)
    [[ -p $d/in ]] || mkfifo "$d/in"
    cd "$od/bin" || return 1
    DOTNET_ROOT=$bridge/dotnet timeout -k 2 110 "$bridge/bin/Bridge.Server/OpenDreamBridgeHost" --cvar net.port=$((port + 1)) --cvar net.bindto=127.0.0.1 \
        --cvar status.bind=127.0.0.1:$((port + 1)) --cvar log.level=1 --cvar bridge.port=$port \
        --cvar bridge.state_dir="$d/players" --data-dir "$d/srv" <>"$d/in" >"$d/bridge.log" 2>&1 & pids+=($!)
    until_log '-> Ready' "$d/bridge.log" 200 "${pids[-1]}"
    exec 8>"$work/starting"; flock 8 # two clients that start at once from one folder can fail over a file in it
    timeout -k 2 60 Content.Client/OpenDreamClient --headless --connect --connect-address 127.0.0.1:$((port + 1)) \
        --username probe --cvar discord.enabled=false --cvar audio.master_volume=0 >"$d/client.log" 2>&1 8>&- & pids+=($!)
    until_log 'probe is in game' "$d/bridge.log" 200 "${pids[-1]}"; exec 8>&-
    until_log 'probe: DONE' "$d/client.log" 250 "${pids[-1]}"
    if [[ $SHOW ]]; then
        DISPLAY=$SHOW LIBGL_ALWAYS_SOFTWARE=1 timeout -k 2 60 Content.Client/OpenDreamClient --connect --connect-address 127.0.0.1:$((port + 1)) \
            --username viewer --cvar discord.enabled=false --cvar audio.master_volume=0 >"$d/show.log" 2>&1 & pids+=($!)
        until_log 'viewer is in game' "$d/bridge.log" 300 "${pids[-1]}"; sleep 6; DISPLAY=$SHOW import -window root "$d/show.png"
    fi
    # The server stops and comes back, and later sends the player away
    : >"$d/again.log"; : >"$d/later.log"
    kill "${pids[0]}"; wait "${pids[0]}" 2>/dev/null
    if until_log 'the server is down' "$d/bridge.log" 80 "${pids[1]}"; then
        sleep 3; tail -n0 -F "$d/bridge.log" >"$d/again.log" 2>/dev/null & pids+=($!)
        tail -n0 -F "$d/client.log" >"$d/later.log" 2>/dev/null & pids+=($!); sleep 1.7
        (cd "$d/world" && serve) >"$d/world2.log" 2>&1 & pids+=($!)
        until_log 'chat: hello' "$d/again.log" 150 "${pids[1]}"; sleep 3
        echo 'bridge_send probe afresh' >"$d/in"
        until_log 'the world is rebooting' "$d/again.log" 50 "${pids[1]}"; sleep 5
        echo bridge_status >"$d/in"; sleep .5; echo 'bridge_send probe begone' >"$d/in"
        until_log 'Disconnected (' "$d/again.log" 60 "${pids[1]}"
    fi
    # The bridge is told to end while a player is in it
    timeout -k 2 40 Content.Client/OpenDreamClient --headless --connect --connect-address 127.0.0.1:$((port + 1)) \
        --username last --cvar discord.enabled=false --cvar audio.master_volume=0 >"$d/last.log" 2>&1 & pids+=($!)
    until_log 'last.* is in game' "$d/bridge.log" 200 "${pids[-1]}"; sleep 1
    local host told=no gone=no; host=$(pgrep -P "${pids[1]}"); : >"$d/term"
    kill -TERM "$host"
    for i in $(seq 50); do
        ((i <= 30)) && [[ $told == no ]] && grep -q 'Disconnected.*Server shutting down' "$d/last.log" && told=yes
        [[ -e /proc/$host ]] || gone=yes
        [[ $gone == yes && ($told == yes || $i -gt 30) ]] && break; sleep .1
    done
    wait "${pids[1]}"; echo "told $told, gone $gone, exit code $?" >"$d/term"
    kill "${pids[@]}" 2>/dev/null; wait "${pids[@]}" 2>/dev/null
}
port=$((43000 + $$ % 1000 * 4)); tags=(within); play within $((port + 2)) & plays=($!)
if [[ $byond ]]; then tags+=(dd); play dd $port & plays+=($!); fi
wait "${plays[@]}"
rc=0
want() { grep -qE -- "$2" "$1" && echo "ok   $3" || { echo "FAIL $3"; rc=1; }; }
for t in "${tags[@]}"; do
    d=$work/$t; echo "== $t"
    want "$d/client.log" 'probe: DONE' 'the script ran to its end'
    [[ $(grep -c 'Error occurred while rendering' "$d/client.log") == 0 ]] && echo 'ok   every frame was drawn' || { echo 'FAIL every frame was drawn'; rc=1; }
    want "$d/again.log" 'chat: hello <b>bridge</b>' 'a stopped server that comes back has its player again'
    seen=$(grep -oE 'LATER .*' "$d/later.log" | sed -E 's/LATER 0 .*/none/; s/LATER [0-9]+ tiles, a crate/world/' | uniq | paste -sd' ')
    [[ $seen =~ ^none\ world(\ none\ world)?(\ none)?$ ]] && echo "ok   whose client shows nothing, then the world again" || { echo "FAIL whose client shows nothing, then the world again: $seen"; rc=1; }
    [[ $(grep -c 'probe chat: hello <b>bridge' "$d/again.log") == 2 ]] && echo "ok   and after a reboot too" || { echo "FAIL and after a reboot too"; rc=1; }
    want "$d/again.log" 'in game, at 8,6' 'who is in the world'
    want "$d/again.log" 'Disconnected \("BYOND server' 'a player sent away is disconnected'
    [[ $(grep -c 'the server is down' "$d/bridge.log") == 1 ]] && echo "ok   and not waited for" || { echo "FAIL and not waited for"; rc=1; }
    want "$d/client.log" 'TILES floor' 'floor tiles'
    want "$d/client.log" 'TILES wall x1 first=\(?7, 7' 'wall at 7,7'
    want "$d/client.log" 'ATOM Guest-[0-9]+ dmi=True pos=<8, 6>' 'own mob at 8,6'
    want "$d/client.log" 'ATOM crate dmi=True pos=<10, 6> offset=\(?5, -3.* dir=East color=#FF8000.* overlays=1' 'crate: place, offset, dir, colour, overlay'
    want "$d/client.log" 'ATOM crate .* bare=0' 'an overlay made of a state has its holder'"'"'s icon'
    want "$d/client.log" 'ATOM hud .*screen=True' 'HUD object'
    want "$d/bridge.log" 'chat: hello <b>bridge</b>' 'chat'
    want "$d/bridge.log" 'chat: CLICK /obj/crate icon 10' 'click on an atom'
    want "$d/bridge.log" 'chat: TURF 6,6 shift 1' 'shift-click on a turf'
    seen=$(grep -oE 'chat: (DOWN|UP|DRAG|DROP) .*' "$d/bridge.log" | cut -d' ' -f2-)
    want - 'DRAG /obj/crate from 10,6 onto /turf/floor at 6,6' 'a drag onto a turf' <<<"$seen"
    want - 'DROP /obj/crate from 10,6 onto /turf/floor at 6,6 left' 'and its drop' <<<"$seen"
    want - 'DROP /obj/crate from 10,6 onto /obj/dancer at 9,8 left' 'a drop onto an atom' <<<"$seen"
    want - 'DROP /obj/crate from 10,6 onto nothing' 'a drop onto nothing' <<<"$seen"
    want "$d/bridge.log" 'chat: MOVE 8,4' 'held key walks more than one step'
    want "$d/client.log" 'WALKED <8, [1-4]' 'the client shows the walk'
    want "$d/bridge.log" 'chat: POKE /obj/crate' 'right-click verb on an atom'
    want "$d/bridge.log" 'chat: SHOUT héllo there' 'typed verb with text'
    want "$d/client.log" 'SOUNDS 20 50$' 'a looping sound turned down, one stopped, one with pitch and pan'
    want "$d/bridge.log" 'sound .* on 7: volume 50 pan -1 frequency 1[56][0-9]{3}' 'the place and pitch of a sound'
    want "$d/client.log" 'FLICKED floor' 'flick'
    want "$d/bridge.log" 'chat: POPUP MAIN end' 'an open browser window exists'
    want "$d/bridge.log" 'chat: CLOSED  end' 'a closed one does not'
    files() { sed '/probe: DONE/q' "$d/client.log" | grep -oE "PAGE FILE $1 .*" | cut -d' ' -f4 | paste -sd' '; }
    [[ $(files sign.txt) == 'one two' ]] && echo 'ok   a page gets the file it was sent after, not a later one of that name' ||
        { echo "FAIL a page gets the file it was sent after, not a later one of that name: $(files sign.txt)"; rc=1; }
    [[ $(files notice.txt) == 'one three' ]] && echo 'ok   and a second page the one sent before it' || { echo "FAIL and a second page the one sent before it: $(files notice.txt)"; rc=1; }
    seen=$(grep -oE 'MENU of the crate: .*' "$d/client.log")
    [[ $seen == *" poke"* && $seen != *" lick"* && $seen != *" choose"* ]] && echo 'ok   the right-click menu of an atom has no verb with a plain list or out of reach' ||
        { echo "FAIL the right-click menu of an atom has no verb with a plain list or out of reach: $seen"; rc=1; }
    [[ $seen == *" poke"*" label"* ]] && echo 'ok   a menu goes by category, then by name' || { echo "FAIL a menu goes by category, then by name: $seen"; rc=1; }
    if [[ -f $od/OpenDreamShared/Dream/FileUpload.cs ]]; then
        want "$d/client.log" 'TILES floor .*flags=1' 'the floor is lit'
        want "$d/bridge.log" 'event: Input .*"choose anything' 'a verb asks what to pick'
        want "$d/bridge.log" 'chat: ATTACH two notes.txt 15 1' 'a file for a verb'
        want "$d/bridge.log" 'chat: ATTACH big big.bin 1300000 0' 'a big one, and a number after it'
        [[ $(grep -c 'chat: ATTACH no' "$d/bridge.log") == 0 ]] && echo 'ok   a file the world refuses' || { echo 'FAIL a file the world refuses'; rc=1; }
    else  # vg's client knows what is in view only once it draws
        [[ $seen == *" kick"* ]] && echo 'ok   the menu has the verbs of the atom itself' || { echo "FAIL the menu has the verbs of the atom itself: $seen"; rc=1; }
        want "$d/bridge.log" 'chat: KICKED /obj/crate' 'and runs it'
        [[ $(sed '/WALKED/q' "$d/client.log" | grep -c 'ATOM lurker') == 0 ]] && echo 'ok   what stands in the dark is hidden' || { echo 'FAIL what stands in the dark is hidden'; rc=1; }
        want "$d/client.log" 'ATOM lurker dmi=True pos=<11, 3>' 'and shown when the light goes on'
        want "$d/bridge.log" 'chat: attach.icon.*: this OpenDream client cannot pick files' 'a verb that wants a file is explained'
    fi
    want "$d/bridge.log" 'chat: Which file.: this OpenDream client cannot pick files' 'a question for a file, without a file window'
    want "$d/bridge.log" 'chat: FILE  none' 'the world is told there is none'
    want "$d/client.log" 'DANCING in step' 'the client is part-way through an animation'
    want "$d/client.log" 'ATOM board .* holds note \(?4, 8\)? holds badge \(?7, 0' 'an image and vis_contents, at their holder'"'"'s offset'
    want "$d/client.log" 'ATOM badge .*offset=\(?7, 0.* holds button \(?7, 5' 'vis_contents of vis_contents'
    want "$d/client.log" 'TILES floor holds badge \(?3, 0\)? x1 first=\(?6, 9' 'vis_contents of a turf'
    want "$d/client.log" 'TILES floor holds mark \(?0, 0\)? x1 first=\(?6, 8' 'an image on a turf'
    want "$d/client.log" 'ATOM mask dmi=False .*overlays=1' 'an image that replaces its target'
    want "$d/client.log" 'ATOM button .*screen=True' 'vis_contents of a HUD object'
    want "$d/bridge.log" 'chat: PRESSED' 'click on those'
    want "$d/client.log" 'ATOM mask dmi=True .*overlays=0' 'the image is taken away again'
    want "$d/client.log" 'holds note \(?4, 1[0-9]' 'an animated image'
    [[ $(tac "$d/client.log" | sed '/TILES wall/q' | grep -cE 'TILES floor.* holds') == 0 ]] && echo 'ok   emptied vis_contents' || { echo 'FAIL emptied vis_contents'; rc=1; }
    [[ $(grep -c 'ATOM crate' "$d/client.log") == 1 ]] && echo 'ok   deleted crate disappears' || { echo 'FAIL deleted crate disappears'; rc=1; }
    want "$d/term" 'told yes, gone yes, exit code 0' "a bridge sent SIGTERM tells its player and ends: $(cat "$d/term")"
done
exit $rc
