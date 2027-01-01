#!/usr/bin/env python3
"""embedded.py <bridge> <opendream checkout> <work dir> <within_d> [<part> ...]: `within_d -ss14`, which starts the bridge itself and
looks after it. The parts are join, secret, ends, crash, reboot, slow, folder, again and stay; all of them when none is named.

A within_d with world/kept.dm in a network of its own that leads nowhere, a stand-in for the account service, and OpenDream's
client without a window. <bridge> is the folder ../build.sh made, and the checkout the one it built, of which only the client
is used. Needs .NET 10 for the client, and unshare.
"""
import ctypes, json, os, re, shutil, signal, socket, struct, subprocess, sys, threading, time, urllib.parse, uuid
sys.dont_write_bytecode = True
import harness
from harness import Program, check, get, until

if len(sys.argv) < 5:
    sys.exit(__doc__)
harness.own_network()
ours, od, work, within = map(os.path.realpath, sys.argv[1:5])
PORT, ACCOUNT_PORT = 46811, 46813
if os.path.exists(work + "/embedded.py was here"):
    shutil.rmtree(work)
for folder in ("/world", "/data"):
    os.makedirs(work + folder)
os.chmod(work + "/data", 0o700)
open(work + "/embedded.py was here", "w").close()
harness.work = work
world = harness.world("kept", work + "/world")
with open(work + "/accounts.json", "w") as f:
    json.dump({name: str(uuid.uuid4()) for name in ("Bob", "B-ob", "Eve")}, f)
# The owner's settings
with open(work + "/data/server_config.toml", "w") as f:
    f.write(f'[auth]\nserver = "http://127.0.0.1:{ACCOUNT_PORT}/"\nmode = 0\nallowlocal = false\n[net]\nmax_rapid_connections = 1000\n')
# The world and its programs are to be what they are elsewhere: an ordinary user, not the root of this network
PLAIN = ["unshare", "-U", "--map-user=1000", "--map-group=1000"]


class Game(Program):
    count = 0

    def __init__(self, *more, bridge=ours, data=work + "/data", port=PORT, at=0):
        Game.count += 1
        args = [within, world, str(at), "-trusted", "-no-export-net", "-ss14", str(port), "-ss14-bridge", bridge, *(["-ss14-data", data] if data else []), *more]
        super().__init__(f"game{Game.count}", PLAIN + args, {"HOME": work}, work)

    def ready(self, since=0):
        return self.says(r"-> Ready", 30, since)

    def host(self):
        """The process of the bridge, or None."""
        found = re.findall(r"(?:started|kept) the bridge.*, process (\d+)", self.text())
        return int(found[-1]) if found and alive(int(found[-1])) else None

    def keeper(self):
        for p in children(self.p.pid):
            if name_of(p) == "within-ss14":
                return p

    def do(self, what, text=""):
        """A command for the world, over world.Topic()."""
        query = "?" + urllib.parse.urlencode({"do": what, "what": text})
        port = int(self.says(r"listening on [\d.]+:(\d+)")[1])
        body = b"\0" * 5 + query.encode() + b"\0"
        with socket.create_connection(("127.0.0.1", port), 30) as s:
            s.sendall(b"\0\x83" + struct.pack(">H", len(body)) + body)
            got = b""
            while len(got) < 4 or len(got) < 4 + struct.unpack(">H", got[2:4])[0]:
                if not (more := s.recv(65536)):
                    break
                got += more
        return got[5:-1].decode(errors="replace")

    def arrives(self, key, seconds=40, since=0):
        return self.says(rf"IN {key}\|([\d.]+)\|seeker\.", seconds, since)

    def leaves(self, pattern):
        """What the keeper writes once the server is gone comes a moment after its end."""
        return until(lambda: re.search(pattern, self.text()), 5)

    def plays(self):
        """Waits until Bob is not only in the world but shown it. One who is still on the way in is told less when the server ends."""
        return self.arrives("Bob@ss14") and self.says("Bob is in game")


def alive(pid):
    try:
        with open(f"/proc/{pid}/stat") as f:
            return f.read().rsplit(")", 1)[1].split()[0] != "Z"
    except OSError:
        return False


def name_of(pid):
    try:
        with open(f"/proc/{pid}/comm") as f:
            return f.read().strip()
    except OSError:
        return ""


def children(pid):
    try:
        with open(f"/proc/{pid}/task/{pid}/children") as f:
            return [int(p) for p in f.read().split()]
    except OSError:
        return []


def join(name="Bob", address="10.99.0.2", port=PORT):
    service = (f"http://127.0.0.1:{ACCOUNT_PORT}/", f"http://127.0.0.1:{port}/")
    return harness.client(od, name, f"{address}:{port}", f"{work}/machine-{name}", service)


def say(text):
    """Types it for Bob, whose verbs come a moment after they are in game."""
    time.sleep(1)
    with open(work + "/data/console", "w") as console:
        console.write(f'bridge_send Bob say "{text}"\n')


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def status():
    return get(f"http://127.0.0.1:{PORT}/status")


def test_join():
    game = Game()
    check(game.ready(), "the bridge starts with the game")
    first = until(lambda: (s := status())["name"] == "Kept Station" and s, 5) or status()
    check((first["name"], first["players"]) == ("Kept Station", 0), f"the world's name before anyone came: {first}")
    began = first.get("round_start_time", "")
    check((first.get("map"), first.get("run_level")) == ("Small Place", 1) and began[:2] == "20", "map, state and start of the round")
    bob = join()
    here_from = game.arrives("Bob@ss14")
    check(here_from and here_from[1] == "10.99.0.2", f"a player is who they are, from their own address: {here_from and here_from[0]}")
    check(until(lambda: status()["players"] == 1, 8), "and is counted")
    check(game.says("Bob is in game"), "is shown the game")
    say("hello")
    check(game.says("SAID Bob@ss14: hello", 5), "and plays")
    with open(work + "/data/console", "w") as console:
        console.write("bridge_status\n")
    check(game.says(r"ss14: .*Bob as Bob@ss14: in game", 5), "commands for the bridge go through a pipe, and its answers into the log")
    with open(work + "/data/console", "w") as console:
        for y in range(-4, 5):
            for x in range(-4, 5):
                console.write(f"bridge_screen Bob {x} {y}\n")
    signs = lambda: re.findall(r'obj \d+ dir (\d) pixel (\S+) \S+ "sign" icon \w+ "(\w+)"', game.text())
    until(lambda: len(signs()) >= 3, 5)
    check(sorted(signs()) == [("2", "0,0", "blank")] * 2 + [("4", "7,-5", "written")], f"what the map holds looks as it has become: {signs()}")
    busy = threading.Thread(target=game.do, args=("shell", "sleep 9"))
    busy.start()
    time.sleep(5.5)  # the last answer is taken for that long
    said = status()
    check(busy.is_alive() and (said["players"], said.get("map")) == (1, "Small Place"), f"while the world is too busy to answer, what it said last: {said}")
    busy.join()
    game.do("rename", "Another\nplace")
    check(until(lambda: status()["name"] == "Another place", 5), f"a new name of the world: {status()['name']}")
    game.p.send_signal(signal.SIGTERM)
    check(until(lambda: "Server shutting down" in bob.text(), 5), "the player is told of the end")
    game.stop()
    check(game.p.returncode == 0, "and the server ends in order")
    check(status_gone(), "with nothing left at the port")
    bob.stop()

    game = Game("-log", "kept.log", "-quiet", "-ip", "::")
    log = lambda: read(work + "/world/kept.log")
    check(until(lambda: "-> Ready" in log(), 20), "-log gets the bridge's lines too")
    check("ss14" not in game.text(), "and the terminal does not")
    bob = join()
    check(until(lambda: "IN Bob@ss14|10.99.0.2|" in log(), 20) and status()["map"] == "Small Place", "a game on every address, IPv6 too, is found")
    bob.stop()
    game.stop()


def read(path):
    try:
        with open(path, errors="replace") as f:
            return f.read()
    except OSError:
        return ""


def status_gone():
    try:
        socket.create_connection(("127.0.0.1", PORT), 1).close()
        return False
    except OSError:
        return True


def memory(pid, start, end):
    """Part of the memory of another process. The root of this network may look."""
    got = ctypes.create_string_buffer(end - start)
    to, of = ((ctypes.c_size_t * 2)(at, end - start) for at in (ctypes.addressof(got), start))
    n = ctypes.CDLL(None).process_vm_readv(pid, to, 1, of, 1, 0)
    return got.raw[:max(n, 0)]


def hex_words(pid):
    """What looks like a secret in the memory of a process."""
    found = set()
    with open(f"/proc/{pid}/maps") as maps:
        for line in maps:
            at, mode = line.split()[:2]
            if mode[:2] == "rw":
                found |= set(re.findall(rb"(?<![0-9a-f])[0-9a-f]{64}(?![0-9a-f])", memory(pid, *(int(x, 16) for x in at.split("-")))))
    return found


def environment(pid):
    """What /proc/<pid>/environ shows to those who may read it."""
    with open(f"/proc/{pid}/stat") as f:
        return memory(pid, *map(int, f.read().rsplit(")", 1)[1].split()[47:49]))


SNOOP = r"""
import os, sys
for pid in sys.argv[1:]:
    for what in ("mem", "environ", "maps", "fd"):
        try:
            if what == "fd":
                os.listdir(f"/proc/{pid}/fd")
            else:
                with open(f"/proc/{pid}/{what}", "rb") as f:
                    what == "mem" or f.read(1)
            print(what, "open")
        except OSError:
            print(what, "closed")
"""


def test_secret():
    game = Game("-ss14-wait", "1m")
    game.ready()
    bob = join()
    game.plays()
    keeper = game.keeper()
    secret = look_for_secret(game, keeper, bob)
    game.p.kill()
    game.p.wait()
    game = Game("-ss14-wait", "1m")
    print("     after another server has taken the bridge over")
    check(secret != look_for_secret(game, keeper, bob), "which has a secret of its own")
    game.stop()
    bob.stop()

    # The variable, for a bridge the owner starts
    known = "a secret of the owner's own, as long as needed"
    alone = Program("alone", [f"{ours}/bin/Bridge.Server/OpenDreamBridgeHost", "--data-dir", work + "/alone", "--cvar", f"net.port={PORT}", "--cvar",
                              "bridge.port=1", "--cvar", f"bridge.state_dir={work}/alone-players"], {"DOTNET_ROOT": ours + "/dotnet", "WITHIN_BRIDGE_SECRET": known})
    check(alone.says("The game is told the players' names", 20), "a bridge started by hand takes the secret from the variable")
    text = environment(alone.p.pid)
    check(b"WITHIN_BRIDGE_SECRET=" in text and known.encode() not in text, "and wipes it")
    alone.stop()


def look_for_secret(game, keeper, bob):
    check(game.arrives("Bob@ss14"), "a player is in")
    server, host = game.p.pid, game.host()
    secrets = hex_words(server) & hex_words(keeper)
    check(len(secrets) == 1, f"the secret is in the memory of the server and its keeper: {len(secrets)} found")
    if len(secrets) != 1:
        return
    secret = secrets.pop()
    # What a program of the same user sees, started by the world here, first of one that hides nothing
    game.do("shell", f"sleep 60 >/dev/null 2>&1 & echo $! > {work}/sleeper")
    sleeper = int(read(work + "/sleeper"))
    # Whether another's memory may be read at all is up to the system (kernel.yama.ptrace_scope)
    check(snoop(game, sleeper)[1:] == ["environ open", "maps open", "fd open"], f"a program can look into another of the same user: {snoop(game, sleeper)}")
    os.kill(sleeper, signal.SIGKILL)
    for name, pid in (("server", server), ("keeper", keeper), ("bridge", host)):
        check((seen := snoop(game, pid)) == ["mem closed", "environ closed", "maps closed", "fd closed"], f"but not into the {name}: {seen}")
    game.do("shell", f"cat /proc/[0-9]*/cmdline /proc/[0-9]*/environ > {work}/seen 2>/dev/null; ps axeww > {work}/seen2 2>/dev/null")
    seen = b"".join(open(work + f, "rb").read() for f in ("/seen", "/seen2"))
    check(b"OpenDreamBridgeHost" in seen and secret not in seen, "the secret is in no command line and no environment")
    for what in ("cmdline", "environ"):
        for pid in (server, keeper, host):
            check(secret.decode() not in game.do("read", f"/proc/{pid}/{what}"), f"nor does file2text() find it in {what} of {name_of(pid)}")
    files = 0
    for top, _, names in os.walk(work):
        for f in names:
            if os.path.isfile(f"{top}/{f}"):
                files += 1
                if secret in open(f"{top}/{f}", "rb").read():
                    check(False, f"the secret is in {top}/{f}")
    check(files > 10, f"and in no file, the logs included: {files} looked at")
    check(not [f for f in os.listdir("/tmp") if f.startswith((f"dotnet-diagnostic-{host}-", f"clr-debug-pipe-{host}-"))], "no debugger can ask the bridge for its memory")
    names = {x.split(b"=")[0].decode() for x in environment(host).split(b"\0") if x}
    check(not names & {"LD_LIBRARY_PATH", "WITHIN_BYOND", "WITHIN_BRIDGE_SECRET", "OWN_NETWORK"} and "DOTNET_ROOT" in names, "the bridge gets a clean environment")
    check(all(os.stat(work + "/data/" + f).st_mode & 0o77 == 0 for f in ("", "players", "server", "console")), "others cannot read what it keeps")
    return secret


def snoop(game, pid):
    script = work + "/snoop.py"
    with open(script, "w") as f:
        f.write(SNOOP)
    game.do("shell", f"{sys.executable} {script} {pid} > {work}/snooped")
    return read(work + "/snooped").split("\n")[:-1]


def test_ends():
    def kill(sig):
        return lambda game: game.p.send_signal(sig)

    def with_child(game):
        game.do("shell", "sleep 60 >/dev/null 2>&1 & echo $! > " + work + "/sleeper")
        game.p.kill()

    ways = {"SIGTERM": kill(signal.SIGTERM), "SIGINT": kill(signal.SIGINT), "SIGKILL": kill(signal.SIGKILL), "SIGSEGV": kill(signal.SIGSEGV),
            "SIGKILL with a program of the world still running": with_child, "shutdown()": lambda game: game.do("shutdown"),
            "the limit on memory": lambda game: game.do("grow")}
    for name, way in ways.items():
        game = Game(*(["-memlimit", "400MiB"] if "memory" in name else []))
        game.ready()
        bob = join()
        arrived = game.plays()
        keeper, host = game.keeper(), game.host()
        way(game)
        until(lambda: game.p.poll() is not None, 40)
        began = time.monotonic()
        until(lambda: not alive(keeper) and not alive(host), 8)
        took = time.monotonic() - began
        check(arrived and keeper and host and not alive(keeper) and not alive(host) and took < 6, f"{name} (exit status {game.p.returncode}): keeper and bridge are gone after {took:.1f} s")
        check(until(lambda: re.search("Disconnected.*Server shutting down", bob.text()), 3), "and the player was told")
        if "still running" in name:
            sleeper = int(read(work + "/sleeper"))
            check(alive(sleeper), "while that program runs on")
            os.kill(sleeper, signal.SIGKILL)
        for p in (bob, game):
            p.stop()

    # A bridge that hangs, and one that hears of the end twice, as from systemd
    game = Game()
    game.ready()
    keeper, host = game.keeper(), game.host()
    os.kill(host, signal.SIGSTOP)
    began = time.monotonic()
    game.stop()
    check(not alive(host) and not alive(keeper) and time.monotonic() - began < 6.5, f"a bridge that hangs is killed: {time.monotonic() - began:.1f} s")
    check("killing it" in game.text(), "and the log says so")
    game = Game()
    game.ready()
    bob = join()
    game.plays()
    pids = [game.p.pid, game.keeper(), game.host()]
    for pid in pids:
        os.kill(pid, signal.SIGTERM)
    check(until(lambda: re.search("Disconnected.*Server shutting down", bob.text()), 5), "SIGTERM to all three at once: the player is told")
    check(until(lambda: not any(map(alive, pids[1:])), 6), "and all are gone")
    for p in (bob, game):
        p.stop()


def test_crash():
    game = Game()
    game.ready()
    bob = join()
    game.plays()
    keeper, host = game.keeper(), game.host()
    since = len(game.text())
    began = time.monotonic()
    os.kill(host, signal.SIGKILL)
    check(game.says(r"the bridge ended by signal 9 \(Killed\)\. Starting it again in 1 s", 3, since), "a bridge that is killed: the log says of what it died")
    check(game.says(r"started the bridge", 5, since) and time.monotonic() - began < 2, f"another is started after {time.monotonic() - began:.1f} s")
    game.ready(since)
    bob.stop()
    since = len(game.text())
    bob = join()
    check(game.arrives("Bob@ss14", since=since), "and the player joins again under the same key")
    for pause in (2, 4, 8, 16):
        since = len(game.text())
        os.kill(game.host(), signal.SIGKILL)
        check(game.says(rf"ended by signal 9 .* again in {pause} s", 3, since), f"killed again: a pause of {pause} s")
        if pause < 16:
            game.says("started the bridge", pause + 3, since)
    print("     " + "\n     ".join(re.findall(r".*(?:the bridge ended|started the bridge).*", game.text())))
    check(game.do("rename", "Still here") == "done", "the game goes on all the while")
    bob.stop()
    game.stop()

    # The keeper
    game = Game()
    game.ready()
    bob = join()
    game.plays()
    keeper, host = game.keeper(), game.host()
    os.kill(keeper, signal.SIGKILL)
    check(until(lambda: not alive(host), 6), "without its keeper the bridge ends")
    check(until(lambda: "Server shutting down" in bob.text(), 3), "and its player is told")
    check(game.says("the keeper of the bridge has ended", 5) and game.do("rename", "Alone") == "done", "the game goes on and says so")
    bob.stop()
    game.stop()
    check(game.p.returncode == 0, "to its end")

    # The port, and the settings
    for kind, what in ((socket.SOCK_DGRAM, "UDP"), (socket.SOCK_STREAM, "TCP")):
        with socket.socket(socket.AF_INET, kind) as taken:
            taken.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            taken.bind(("0.0.0.0", PORT))
            if what == "TCP":
                taken.listen()
            game = Game()
            m = game.says(r"the bridge ended .*again in 2 s", 15)
            check(m and re.search("in use", m[0]), f"its {what} port is taken: {m and m[0]}")
            check(len(re.findall("started the bridge", game.text())) == 2, "it is not tried without a pause")
        check(game.ready(), "and comes up once the port is free")
        game.stop()


def test_reboot():
    game = Game()
    game.ready()
    bob = join()
    game.arrives("Bob@ss14")
    since = len(game.text())
    game.do("reboot")
    check(game.arrives("Bob@ss14", since=since) and game.says("Bob is in game") and "Disconnected" not in bob.text(), "a reboot while the player logs in: they are in the new world")
    host, connections = game.host(), len(re.findall(r"net: .*: Connected", game.text()))
    for name, way in (("world.Reboot()", lambda: game.do("reboot")), ("SIGUSR1", lambda: game.p.send_signal(signal.SIGUSR1))):
        since, heard = len(game.text()), len(bob.text())
        way()
        check(game.says("world rebooted", 10, since) and game.arrives("Bob@ss14", since=since), f"{name}: the player is in the new world")
        check(game.host() == host and len(re.findall(r"net: .*: Connected", game.text())) == connections and "Disconnected" not in bob.text(heard),
              "through the same bridge and on the same connection")
        check(until(lambda: status()["players"] == 1, 8), "and is counted there")
    bob.stop()
    game.stop()


def test_slow():
    began = time.monotonic()
    game = Game("-params", "slow=40")
    game.ready()
    bob = join()
    check(time.monotonic() - began < 15 and "UP" not in game.text() and status()["name"] == "Kept Station", "a world that takes long to start has its page")
    check(game.arrives("Bob@ss14", 60) and "Disconnected" not in bob.text(), f"and who comes too early waits: in after {time.monotonic() - began:.0f} s")
    # The interface is sent then, once, so it has to be the game's
    check(game.says("Bob is in game") and game.text().index("UP 40") < game.text().index("Bob is in game"), "but is shown nothing before the game has said what")
    say("at last")
    check(game.says("SAID Bob@ss14: at last", 8), "and plays")
    bob.stop()
    game.stop()


def test_folder():
    """One bridge for each data folder, for two would give one key to two accounts."""
    first = Game(data=None)
    first.ready()
    folder = first.says(r"their accounts are in (\S+)")[1]
    first.stop()
    shutil.copy(work + "/data/server_config.toml", folder)
    first = Game(data=None)
    first.ready()
    bob = join()
    first.plays()
    began = time.monotonic()
    second = Game(data=None, port=PORT + 10)
    until(lambda: second.p.poll() is not None, 15)
    took, said = time.monotonic() - began, second.text()
    check(second.p.returncode == 1 and took < 10 and folder in said and "-ss14-data" in said and f"process {first.p.pid}" in said, f"a second server of the same world ends after {took:.1f} s: {said}")
    check("UP" not in said and "memlimit" not in said, "before it loads the world")
    with open(folder + "/console", "w") as console:
        console.write('bridge_send Bob say "still here"\n')
    check(first.says("SAID Bob@ss14: still here", 5) and "Disconnected" not in bob.text(), "and the first one goes on")
    second.stop()
    os.makedirs(work + "/data2", exist_ok=True)
    os.chmod(work + "/data2", 0o700)
    shutil.copy(work + "/data/server_config.toml", work + "/data2")
    second = Game(data=work + "/data2", port=PORT + 10)
    other = second.ready() and join("Eve", "10.99.0.3", PORT + 10)
    check(other and second.arrives("Eve@ss14"), "with a folder of its own it runs beside the first")
    b_ob = join("B-ob", "10.99.0.4")
    check(first.arrives("Bob_2@ss14"), "two accounts whose names are the same to ckey() have two keys")
    inode = os.stat(folder + "/players/accounts.txt").st_ino
    locks = [l.split()[1:4] for l in open("/proc/locks") if f":{inode} " in l]
    check(locks == [["FLOCK", "ADVISORY", "WRITE"]], f"the list of accounts is locked for one: {locks}")
    for p in (bob, b_ob, other, first, second):
        p.stop()

    def by_hand(name, port):
        b = Program(name, [f"{ours}/bin/Bridge.Server/OpenDreamBridgeHost", "--config-file", work + "/data/server_config.toml", "--data-dir", f"{work}/{name}", "--cvar",
                           f"net.port={port}", "--cvar", "bridge.port=1", "--cvar", f"bridge.state_dir={work}/shared"],
                    {"DOTNET_ROOT": ours + "/dotnet", "WITHIN_BRIDGE_SECRET": "s" * 40})
        b.says("-> Ready", 20)
        return b

    one, two = by_hand("hand1", PORT), by_hand("hand2", PORT + 10)
    check("ERRO" not in one.text() and re.search(f"nobody can join: another bridge is using {work}/shared", two.text()), "two bridges started by hand on one folder: the second says so")
    eve = join("Eve", "10.99.0.3", PORT + 10)
    check(until(lambda: "This bridge is not set up" in eve.text(), 20), "and lets nobody in")
    for p in (eve, one, two):
        p.stop()

    # A list that two bridges have written
    listed = work + "/data2/players/accounts.txt"
    with open(listed, "a") as f:
        f.write(f"{uuid.uuid4()} e_ve@ss14\n")
    game = Game(data=work + "/data2")
    m = game.says(r"the bridge ended with exit code 1: .*again in 1 s", 15)
    check(m and f"{listed}, line 2: line 1 gives another account the same key" in m[0] and "Delete the line" in m[0], f"a list with one key twice: {m and m[0]}")
    game.says("again in 4 s", 20)
    pauses = re.findall(r"again in (\d+) s", game.text())
    check(pauses == ["1", "2", "4"] and len(re.findall("started the bridge", game.text())) == 3, f"it is tried again after longer and longer pauses: {pauses}")
    with open(listed) as f:
        first_line = f.readline()
    with open(listed, "w") as f:
        f.write(first_line)
    check(game.ready() and (eve := join("Eve", "10.99.0.3")) and game.arrives("Eve@ss14"), "and works as soon as the line is gone")
    eve.stop()
    game.stop()


def test_again():
    """A server that dies and is started again at once, as by a watchdog."""
    signal.signal(signal.SIGHUP, signal.SIG_DFL)  # else the servers ignore it too under nohup
    for sig in (signal.SIGKILL, signal.SIGHUP, signal.SIGABRT):
        for hangs in (False, False, True):
            at = free_port()
            old = Game(at=at)
            old.ready()
            bob = join()
            arrived = old.plays()
            keeper, host = old.keeper(), old.host()
            if hangs:
                os.kill(host, signal.SIGSTOP)
            old.p.send_signal(sig)
            old.p.wait(30)
            began = time.monotonic()
            new = Game(at=at)
            up, took = new.ready(), time.monotonic() - began
            check(arrived and up and not alive(keeper) and not alive(host) and "ERRO" not in new.text() and len(re.findall("started the bridge", new.text())) == 1,
                  f"{sig.name}{' and a bridge that hangs' if hangs else ''}, and a new server at once: its bridge is there after {took:.1f} s")
            bob.stop()
            bob = join()
            check(new.arrives("Bob@ss14"), "and a player joins it")
            for p in (bob, old, new):
                p.stop()


def test_stay():
    """-ss14-wait: the players of a server that dies are in the next one."""
    wait = ("-ss14-wait", "1m")
    at = free_port()
    game = Game(*wait, at=at)
    game.ready()
    players = [join(), join("Eve", "10.99.0.3")]
    check(game.plays() and game.arrives("Eve@ss14") and game.says("Eve is in game"), "two players are in")
    keeper, host = game.keeper(), game.host()
    for name, way, pause, port in (("SIGKILL", lambda: game.p.kill(), 3, at), ("SIGKILL", lambda: game.p.kill(), 30, at), ("SIGSEGV", lambda: game.p.send_signal(signal.SIGSEGV), 0, at),
                                   ("shutdown()", lambda: game.do("shutdown"), 1, 0)):
        time.sleep(1)
        way()
        game.p.wait(20)
        check(game.leaves("the bridge and its players wait 60 s"), f"{name}: the bridge waits")
        time.sleep(pause)
        if pause == 30:
            check((s := status())["players"] == 0 and s["name"] == "Kept Station", f"with its page: {s}")
        if pause == 3:
            with socket.create_server(("0.0.0.0", at)):
                game = Game(*wait, at=at)
                game.p.wait(20)
                check(game.p.returncode == 1 and game.leaves("wait 60 s"), "a server that ends before it listens: it waits on")
        began = time.monotonic()
        game = Game(*wait, at=port)
        both = game.arrives("Bob@ss14") and game.arrives("Eve@ss14")
        check(both and not any("Disconnected" in p.text() for p in players), f"after {pause} s another server, on {port or "any port"}: both are in it {time.monotonic() - began:.1f} s later, and never lost the bridge")
        check(alive(keeper) and game.host() == host and "started the bridge" not in game.text() and "ERRO" not in game.text(), "it is the same one, and nothing went wrong")
        check(until(lambda: (s := status())["players"] == 2 and s["map"] == "Small Place" and s["name"] == "Kept Station", 8), f"its page is right: {status()}")
        since = len(game.text())
        say("in the next")
        check(game.says("SAID Bob@ss14: in the next", 5, since), "and they play")
        with open(work + "/data/console", "w") as console:
            console.write("bridge_status\n")
        check(game.says(r"ss14: .*Bob as Bob@ss14: in game", 5, since), "the bridge's lines are in the log of this server")
    began = time.monotonic()
    second = Game(*wait)
    until(lambda: second.p.poll() is not None, 15)
    check(second.p.returncode == 1 and "-ss14-data" in second.text() and game.host() == host, f"while the server lives no other takes it over: {second.text()}")
    second.stop()
    game.p.send_signal(signal.SIGTERM)
    check(until(lambda: not alive(keeper) and not alive(host), 6) and all(until(lambda: "Server shutting down" in p.text(), 3) for p in players), "after SIGTERM bridge and keeper are gone, and the players are told")
    for p in (*players, game):
        p.stop()

    for name, more, way, least, most in (("SIGINT", wait, lambda: game.p.send_signal(signal.SIGINT), 0, 6), ("no other server in 5 s", ("-ss14-wait", "5s"), lambda: game.p.kill(), 4.5, 11)):
        game = Game(*more)
        game.ready()
        bob = join()
        arrived = game.plays()
        keeper, host = game.keeper(), game.host()
        way()
        began = time.monotonic()
        until(lambda: not alive(keeper) and not alive(host), 15)
        took = time.monotonic() - began
        check(arrived and least < took < most and until(lambda: "Server shutting down" in bob.text(), 3), f"{name}: gone after {took:.1f} s, and the player is told")
        bob.stop()
        game.stop()

    game = Game(*wait)
    game.ready()
    host = game.host()
    game.p.kill()
    game.p.wait()
    os.utime(work + "/data/server_config.toml")
    game = Game(*wait)
    check(game.ready() and not alive(host) and "another server is there, with other settings" in game.text(), "the owner has changed the settings: another bridge, which has them")
    keeper, host = game.keeper(), game.host()
    game.p.kill()
    game.leaves("wait 60 s")
    os.kill(host, signal.SIGKILL)
    check(until(lambda: not alive(keeper), 3), "a bridge that dies while it waits is not started again")
    game.stop()


parts = {name[5:]: f for name, f in list(globals().items()) if name.startswith("test_")}
try:
    Program("accounts", [sys.executable, harness.stand_in("accounts"), str(ACCOUNT_PORT)], {"ACCOUNTS_FILE": work + "/accounts.json"})
    for part in sys.argv[5:] or parts:
        print("== " + part, flush=True)
        parts[part]()
finally:
    harness.stop_all()
harness.finish()
