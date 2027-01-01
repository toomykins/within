#!/usr/bin/env python3
"""package.py <archive of ../package.sh> <opendream checkout> <work dir> <within_d>: the bridge as it is downloaded.

Unpacks the archive beside a copy of within_d, starts that as a user with an empty home would, on a machine without .NET,
and joins with OpenDream's client. <opendream checkout> is the one the archive was built in, of which only the client is
used; it runs on the .NET of the archive. What the launcher would download is fetched as the launcher does it. Needs unshare; everything is in a network of its own.
"""
import ctypes, hashlib, json, os, shutil, struct, subprocess, sys, urllib.request, zipfile
sys.dont_write_bytecode = True
import harness
from harness import Program, check, get

if len(sys.argv) != 5:
    sys.exit(__doc__)
if "OWN_NETWORK" not in os.environ:  # as harness.own_network() does it, and with mounts of its own
    os.environ["OWN_NETWORK"] = "1"
    os.execvp("unshare", ["unshare", "-rnm", sys.executable, *sys.argv])
archive, od, work, within = map(os.path.realpath, sys.argv[1:])
harness.own_network()
harness.work = work
if os.path.exists(work + "/package.py was here"):
    shutil.rmtree(work)
os.makedirs(work + "/server/example")
os.makedirs(work + "/home")
os.makedirs(work + "/empty")
open(work + "/package.py was here", "w").close()
# .NET of the system, if there is any, is out of sight
for place in ("/usr/lib/dotnet", "/usr/share/dotnet", "/etc/dotnet", "/usr/lib64/dotnet"):
    if os.path.exists(place):
        subprocess.run(["mount", "--bind", work + "/empty", place], check=True)
clean = {"HOME": work + "/home", "PATH": "/usr/bin:/bin"}


def download(address, build):
    """The manifest, which names every file with its hash, and then the files by their numbers in it."""
    digest = lambda data: hashlib.blake2b(data, digest_size=32).hexdigest().upper()
    with urllib.request.urlopen(address + "/manifest.txt", timeout=30) as r:
        manifest = r.read()
    check(digest(manifest) == build["manifest_hash"].upper(), "the manifest has the hash that /info names")
    wanted = [line.split(" ", 1) for line in manifest.decode().splitlines()[1:]]
    request = urllib.request.Request(address + "/download", struct.pack(f"<{len(wanted)}i", *range(len(wanted))),
                                     {"X-Robust-Download-Protocol": "1", "Content-Type": "application/octet-stream"})
    with urllib.request.urlopen(request, timeout=60) as r:
        data = r.read()
    host = work + "/server/ss14/bin/Bridge.Server"
    zstd = ctypes.CDLL(host + "/runtimes/linux-x64/native/libzstd.so.1")
    zstd.ZSTD_decompress.restype = ctypes.c_size_t
    zstd.ZSTD_decompress.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_char_p, ctypes.c_size_t]
    flags, at, good = struct.unpack_from("<i", data)[0], 4, 0
    with zipfile.ZipFile(host + "/Content.Client.zip") as client:
        for hash_, name in wanted:
            size, packed = *struct.unpack_from("<i", data, at), 0
            at += 4
            if flags & 1:  # each file may be compressed; 0 says that it is not
                packed, = struct.unpack_from("<i", data, at)
                at += 4
            file = data[at:at + (packed or size)]
            at += len(file)
            if packed:
                plain = ctypes.create_string_buffer(size)
                file = plain.raw if zstd.ZSTD_decompress(plain, size, file, packed) == size else b""
            good += digest(file) == hash_.upper() and client.read(name) == file
        missing = len(set(client.namelist()) - {name for _, name in wanted})
    check(good == len(wanted) > 0 and at == len(data), f"{good} of {len(wanted)} files come as the archive has them, in {len(data)} bytes")
    check(not missing, f"and the manifest leaves out none: {missing}")


def main():
    found = subprocess.run(["sh", "-c", "dotnet --list-runtimes || find /usr /opt -name libhostfxr.so 2>/dev/null"],
                           env=clean, capture_output=True, text=True).stdout
    check(not found, f"no .NET is on this machine: {found or 'none'}")
    subprocess.run(["tar", "-C", work + "/server", "-xf", archive], check=True)
    check(os.listdir(work + "/server/ss14") and sorted(os.listdir(work + "/server")) == ["example", "ss14"], "the archive holds the folder ss14 alone")
    shutil.copy(within, work + "/server/within_d")
    shutil.copy(f"{harness.here}/../../game/tests/data/hello.dmb", world := work + "/server/example/hello.dmb")
    for name in list(os.environ):
        del os.environ[name]
    os.environ.update(clean)
    game = Program("server", ["unshare", "-U", "--map-user=1000", "--map-group=1000", "./within_d", "example/hello.dmb", "5100", "-invisible", "-ss14"],
                   cwd=work + "/server")
    check(game.says("-> Ready", 60), "the bridge starts")
    info = get("http://127.0.0.1:1212/info")
    check(info["build"]["acz"] and info["build"]["engine_version"], f"it offers the launcher its client: {json.dumps(info['build'])[:200]}")
    download("http://127.0.0.1:1212", info["build"])
    player = harness.client(od, "Bob", "127.0.0.1:1212", work + "/player", more={"DOTNET_ROOT": work + "/server/ss14/dotnet"})
    check(game.says("ss14: .*Bob is in game", 60), "a player joins")
    check(game.says(r"(?m)^login$", 5), "and is in the world")
    kept = os.listdir(work + "/home/.local/state/within/ss14")
    check(len(kept) == 1 and os.listdir(work + "/home") == [".local"], f"what the bridge keeps is in one folder of the home: {kept}")
    # What was unpacked has the archive's date
    new = subprocess.run(["find", work + "/server/ss14", "-type", "f", "-newer", world], capture_output=True, text=True).stdout
    check(not new, f"and nothing in the bridge's own folder: {new or 'none'}")
    game.stop()
    check(game.p.returncode == 0, f"the server ends when told to: {game.p.returncode}")
    player.stop()


try:
    main()
finally:
    harness.stop_all()
harness.finish()
