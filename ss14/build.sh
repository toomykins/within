#!/bin/bash
# build.sh <out folder> [upstream|vg] [opendream checkout]: builds the bridge that lets players of the SS14 launcher into a
# game on within, as one folder with its own .NET runtime. That folder can be moved, and needs nothing of this tree.
#
# OpenDream and RobustToolbox are fetched at the pinned commit to the checkout, <out folder>.src if none is named. One that
# exists has to be at that commit; it is built in place, and what this lays over it stays. Needs the .NET 10 SDK, cmake,
# ninja, a C++20 compiler, python3, and the headers of libpng and libjpeg. JOBS=<n> compilers run at once, 4 if not set.
set -eo pipefail
declare -A repos=([upstream]=https://github.com/OpenDreamProject/OpenDream [vg]=https://github.com/vgstation-coders/OpenDream)
declare -A pins=([upstream]=f960c4cc1f242fc2bb23a55eb524c1fcc327b475 [vg]=325d4cf35d5036521fa4339cac7c90e9e80ab22d)
fail() { echo "build.sh: $*" >&2; exit 1; }
kind=${2:-upstream}; pin=${pins[$kind]}; jobs=${JOBS:-4}
[[ $1 && $pin && $# -le 3 ]] || { echo "usage: build.sh <out folder> [upstream|vg] [opendream checkout]" >&2; exit 2; }
here=$(dirname "$(realpath "$0")"); mkdir -p "$1"; out=$(realpath "$1")
[[ -z $(ls -A "$out") ]] || fail "$out is not empty"
unset LD_LIBRARY_PATH # a library for another program must not reach dotnet
export DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1 DOTNET_GENERATE_ASPNET_CERTIFICATE=false
export NuGetAudit=false # the versions are pinned: today's list of advisories, and the network it comes from, decide nothing
for tool in git cmake ninja python3 dotnet; do command -v $tool >/dev/null || fail "$tool is not installed"; done

od=${3:-$out.src}
if [[ ! -e $od || -z $3 && ! -e $od/RobustToolbox/legal.md ]]; then
    git init -q "$od"
    git -C "$od" fetch -q --depth 1 "${repos[$kind]}" "$pin"
    git -C "$od" checkout -q FETCH_HEAD
    git -C "$od" submodule update -q --init --recursive --depth 1
fi
od=$(realpath "$od"); cd "$od"
[[ $(git rev-parse HEAD) == "$pin" ]] || fail "$od is not at $pin"
runtime=$(dotnet --list-runtimes | sed -n 's/^Microsoft.NETCore.App \(10\.[^ ]*\) \[\(.*\)\/shared\/.*/\2 \1/p' | sort -V | tail -1)
[[ $runtime ]] || fail "dotnet has no .NET 10 runtime"
net=${runtime% *}; version=${runtime##* }

cp -r "$here/overlay/." "$here/overlay-$kind/." .
git apply --reverse --check "$here/overlay-$kind.patch" 2>/dev/null || git apply "$here/overlay-$kind.patch" ||
    fail "$od has other changes in it, perhaps those of an earlier version of the bridge: delete it, or name another folder"
# The libraries must not say where they were built, or each folder would give others: hence also no .pdb files
for target in Restore Build; do
    dotnet msbuild Bridge.proj -t:$target "-m:$jobs" -v:q -clp:ErrorsOnly "-p:PathMap=$od=/opendream" -p:DebugType=none -p:DebugSymbols=false
done
native=$od/bin/bridge-native
cmake --fresh -S "$here/native" -B "$native" -G Ninja >/dev/null
ninja -C "$native" -j "$jobs" --quiet

# The places of bin/Bridge.Server, Resources and RobustToolbox/Resources to one another are the engine's rule
host=$out/bin/Bridge.Server; mkdir -p "$host/runtimes" "$out/RobustToolbox" "$out/dotnet/host/fxr" "$out/dotnet/shared/Microsoft.NETCore.App"
tar -C bin/Bridge.Server --exclude='*.pdb' --exclude=./runtimes --exclude=./logs --exclude=./run_server.bat --exclude=./Content.Client.zip \
    --exclude=./libfugue_bridge.so -cf - . | tar -C "$host" -xf -
cp -r bin/Bridge.Server/runtimes/linux-x64 "$host/runtimes/"
strip -R .note.gnu.build-id -o "$host/libfugue_bridge.so" "$native/libfugue_bridge.so"
cp -r Resources "$out/"
# Without what only a client uses: its pictures, fonts and instruments
tar -C RobustToolbox --exclude=Resources/Textures --exclude=Resources/EngineFonts --exclude=Resources/Midi -cf - Resources | tar -C "$out/RobustToolbox" -xf -
cp "$net/dotnet" "$out/dotnet/"; cp -r "$net/host/fxr/$version" "$out/dotnet/host/fxr/"
cp -r "$net/shared/Microsoft.NETCore.App/$version" "$out/dotnet/shared/Microsoft.NETCore.App/"
python3 - "$host/Content.Client.zip" <<'END' # What players download: as OpenDreamPackageTool/ClientPackaging.cs does it
import os, sys, zipfile
ignored = {".gitignore", ".directory", ".DS_Store", "Maps", "emotes.xml", "Groups", "engineCommandPerms.yml", "clientCommandPerms.yml"}
with zipfile.ZipFile(sys.argv[1], "w", zipfile.ZIP_DEFLATED) as z:
    def add(path, name):
        with open(path, "rb") as f:
            entry = zipfile.ZipInfo(name)
            entry.external_attr = 0o100644 << 16
            z.writestr(entry, f.read(), zipfile.ZIP_DEFLATED)
    for folder, folders, files in os.walk("Resources"):
        if folder == "Resources":
            folders[:] = set(folders) - ignored
            files = set(files) - ignored
        folders.sort()
        for f in sorted(files):
            add(os.path.join(folder, f), os.path.relpath(os.path.join(folder, f), "Resources"))
    for f in ("OpenDreamClient.dll", "OpenDreamShared.dll"):
        add("bin/Content.Client/" + f, "Assemblies/" + f)
END

mkdir -p "$out"/licences/{Within,OpenDream,RobustToolbox,Lidgren,dotnet}
cp "$here"/../{LICENSE,THIRD-PARTY-NOTICES.md} "$out/licences/Within/"
cp LICENSE Resources/Fonts/LICENSE.txt "$out/licences/OpenDream/"
cp RobustToolbox/{LICENSE-MIT.TXT,LICENSE-GPLv3.TXT,LICENSE-ASSETS.TXT,legal.md} "$out/licences/RobustToolbox/"
cp RobustToolbox/Lidgren.Network/Lidgren.Network/LICENSE "$out/licences/Lidgren/"
cp "$net/LICENSE.txt" "$net/ThirdPartyNotices.txt" "$out/licences/dotnet/"
python3 -I "$here/licences.py" "$host" "$od" "$out/licences"
cp "$here/../docs/SS14.md" "$out/README.md"
parts=("$here" "$here/../net")
ours=$(git -C "$here" rev-parse HEAD 2>/dev/null || echo unknown)
[[ $ours == unknown || -z $(git -C "$here" status --porcelain -- "${parts[@]}") ]] || ours+=", changed"
cat >"$out/VERSION" <<END
Within $ours, folder ss14 (https://github.com/toomykins/within)
OpenDream $pin ($kind, ${repos[$kind]})
RobustToolbox $(git -C RobustToolbox rev-parse HEAD) (https://github.com/space-wizards/RobustToolbox, $(sed -n 's/.*<Version>\(.*\)<\/Version>.*/\1/p' RobustToolbox/MSBuild/Robust.Engine.Version.props))
.NET $version
END
