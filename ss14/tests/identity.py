#!/usr/bin/env python3
"""identity.py <bridge> <opendream checkout> <work dir> <within_d>: who a player from the SS14 launcher is to the game behind the
bridge, and what the bridge tells the hub.

Stand-ins for the account service and the hub, a within_d with world/who.dm, the bridge, and OpenDream's client without a
window, started as the launcher starts it. All of it runs in a network of its own that leads nowhere, where each address
is another player's. <bridge> is the folder ../build.sh made, and the checkout the one it built, of which only the client
is used. Needs .NET 10 for the client, and unshare.
"""
import ctypes, fcntl, json, os, re, secrets, shutil, sys, threading, time, uuid
sys.dont_write_bytecode = True
import harness
from harness import Program, check, get, until

if len(sys.argv) != 5:
    sys.exit(__doc__)
ACCOUNTS, HUB = map(harness.stand_in, ("accounts", "hub"))
harness.own_network()
ours, od, work, within = map(os.path.realpath, sys.argv[1:])
GAME, BRIDGE, ACCOUNT_PORT, HUB_PORT = 46801, 46802, 46803, 46804
shutil.rmtree(work, ignore_errors=True) if os.path.exists(work + "/identity.py was here") else None
os.makedirs(work + "/world")
open(work + "/identity.py was here", "w").close()
harness.work = work

# The players' accounts, and the game

ids = {n: str(uuid.uuid4()) for n in ("first", "second", "third", "fourth", "fifth", "sixth", "seventh")}


def accounts(**names):
    with open(work + "/accounts.json", "w") as f:
        json.dump({name: ids[who] for name, who in names.items()}, f)


accounts(Bob="first", a_b="second", ab="third")
harness.world("who", work + "/world")
secret = os.open(work + "/secret", os.O_CREAT | os.O_WRONLY, 0o600)
os.write(secret, secrets.token_hex(32).encode())
os.close(secret)
count = 0


def start_game():
    global count, game
    count += 1
    game = Program(f"game{count}", [within, "-dmb", work + "/world/who.dmb", "-listen", f"127.0.0.1:{GAME}", "-trusted",
                                    "-no-export-net", "-bridge-secret", work + "/secret"], {"HOME": work})
    game.says("listening on")


def start_bridge(*more, linked=True, env={}):
    global count
    count += 1
    cvars = {"net.port": BRIDGE, "net.bindto": "0.0.0.0,::", "status.bind": f"*:{BRIDGE}", "log.level": 1,
             "bridge.port": GAME, "bridge.state_dir": work + "/players", "auth.server": f"http://127.0.0.1:{ACCOUNT_PORT}/",
             "auth.mode": 0, "auth.allowlocal": "false", "net.max_rapid_connections": 1000,
             "hub.hub_urls": f"http://127.0.0.1:{HUB_PORT}/", "hub.ipify_url": "http://127.0.0.1:1/"}
    if linked:
        cvars["bridge.secret_file"] = work + "/secret"
    args = [f"{ours}/bin/Bridge.Server/OpenDreamBridgeHost", "--data-dir", f"{work}/server"]
    for c in [f"{k}={v}" for k, v in cvars.items()] + list(more):
        args += ["--cvar", c]
    b = Program(f"bridge{count}", args, {"DOTNET_ROOT": ours + "/dotnet"} | env)
    b.says("-> Ready", 60)
    return b


def join(name, address="10.99.0.1", machine="one", signed_in=True):
    to = f"[{address}]:{BRIDGE}" if ":" in address else f"{address}:{BRIDGE}"
    account = (f"http://127.0.0.1:{ACCOUNT_PORT}/", f"http://127.0.0.1:{BRIDGE}/") if signed_in else None
    return harness.client(od, name, to, f"{work}/machine-{machine}", account,
                          {"ROBUST_AUTH_ALLOW_HWID": "0"} if machine == "secretive" else {})


def arrives(key, since=0):
    """What the game saw of the player with that key: address, computer id, mob and visit."""
    m = game.says(rf"IN ({key})\|([^|]*)\|([^|]*)\|([^|]*)\|seeker\|mob (\d+)\|visit (\d+)\.", 40, since)
    return m and dict(zip(("key", "ckey", "address", "id", "mob", "visit"), m.groups()))


def mark():
    return len(game.text())


def main():
    global game
    Program("accounts", [sys.executable, ACCOUNTS, str(ACCOUNT_PORT)], {"ACCOUNTS_FILE": work + "/accounts.json"})
    Program("hub", [sys.executable, HUB, str(HUB_PORT), "5"])
    status = lambda: get(f"http://127.0.0.1:{BRIDGE}/status")
    servers = lambda: get(f"http://127.0.0.1:{HUB_PORT}/api/servers")
    start_game()
    bridge = start_bridge()
    check(bridge.says("The game is told the players' names and addresses", 5), "the bridge says that it has the link")
    said = re.sub(r"Public key is \S+", "", bridge.text())  # which may have any letters in it
    check(not re.search("hub", said, re.I) and servers() == [], "nothing is announced unasked")
    check(status()["name"] == "Space Station 13" and status()["players"] == 0, f"before anyone came: {status()}")

    # Who they are
    bob = join("Bob", "10.99.0.2", "one")
    b = arrives("Bob@ss14")
    check(b and (b["ckey"], b["address"], b["visit"]) == ("bob@ss14", "10.99.0.2", "1") and b["id"].isdigit(), f"a signed-in player: {b}")
    check(game.says(rf"ASKED Bob@ss14\|10\.99\.0\.2\|{b['id']}\|seeker\.", 1), "world.IsBanned() was asked with the same")
    check(game.says(r"JOINED Bob@ss14 2024-01-01\.", 5), "a game that asks byond.com how old the account is hears it from the bridge")
    c = join("a_b", "fd00:99::1", "two")
    a = arrives("a_b@ss14")
    check(a and (a["ckey"], a["address"]) == ("ab@ss14", "fd00:99::1") and a["id"] not in ("", b["id"]), f"another, over IPv6: {a}")
    d = join("ab", "10.99.0.3", "one")
    e = arrives(r"ab_2@ss14")
    check(e and e["ckey"] == "ab2@ss14" and e["id"] == b["id"], f"a name ckey() makes the same, from the first one's machine: {e}")
    guest = join("Bob", "10.99.0.4", "three", signed_in=False)
    g = arrives(r"Guest-\d+")
    check(g and g["address"] == "10.99.0.4" and g["ckey"] == g["key"].lower().replace("-", ""), f"without an account, under the first one's name: {g}")

    with open(work + "/players/accounts.txt") as f:
        try:
            fcntl.flock(f, fcntl.LOCK_SH | fcntl.LOCK_NB)
            check(False, "the list of accounts is this bridge's alone")
        except BlockingIOError:
            check(True, "the list of accounts is this bridge's alone")

    # What the launcher is told
    direct = lib().fb_connect(b"127.0.0.1", GAME, (work + "/direct").encode(), (work + "/direct/rsc").encode(), None, err := ctypes.create_string_buffer(512), 512)
    check(direct and arrives(r"Guest-(?!%s\b)\d+" % g["key"][6:]), f"a player with a BYOND client: {err.value.decode()}")
    threading.Thread(target=lambda: [lib().fb_run(direct, 50) for _ in range(20)]).start()
    said = until(lambda: (s := status())["players"] == 5 and s, 8) or status()
    check(said["players"] == 5, f"the number of players is the game's own: {said}")
    check(said["name"] == "Who's Station" and said["map"] == "Small Place" and said["round_id"] == 42 and said["soft_max_players"] == 256, "name, map and round")
    check("SECRET" not in json.dumps([said, get(f"http://127.0.0.1:{BRIDGE}/info")]), "and nothing else of the game")
    time.sleep(1.5)
    lib().fb_close(direct)
    guest.stop()

    # The same account again
    since = mark()
    again = join("Bob", "10.99.0.5", "one")
    r = arrives("Bob@ss14", since)
    check(r and (r["mob"], r["id"], r["address"]) == (b["mob"], b["id"], "10.99.0.5"), f"a second time while the first is there: {r}")
    check(until(lambda: "Disconnected" in bob.text() or bob.p.poll() is not None, 10), "the first one is sent away")
    bob.stop()
    since = mark()
    again.p.kill()
    check(game.says(r"OUT Bob@ss14\.", 40, since), "a lost connection leaves the game")
    since = mark()
    bob = join("Bob", "10.99.0.2", "one")
    r = arrives("Bob@ss14", since)
    check(r and r["mob"] == b["mob"] and r["id"] == b["id"], f"and finds its mob on its return: {r}")
    since = len(bridge.text())
    until(lambda: bridge.type("bridge_status") or bridge.says(r"Bob as Bob@ss14: in game", 1, since), 10)
    since = mark()
    bridge.type("bridge_send Bob afresh")
    r = arrives("Bob@ss14", since)
    check(r and r["id"] == b["id"] and int(r["visit"]) == int(b["visit"]) + 3, f"after a reboot of the world, with its savefile: {r}")
    check(arrives("a_b@ss14", since), "as is the other")

    # The game is away
    game.stop()
    time.sleep(6)
    check(status()["players"] == 0 and status()["name"] == "Who's Station", f"without the game: {status()}")
    start_game()
    r = arrives("Bob@ss14")
    check(r and r["id"] == b["id"], f"after a restart of the game: {r}")
    for p in (bob, c, d):
        p.stop()

    # Renamed, and the name taken by another. A new start of the bridge, with the hub asked for
    bridge.stop()
    accounts(Robert="first", Bob="fourth", a_b="second", ab="third")
    announced = ["hub.advertise=true", f"hub.server_url=ss14://10.99.0.1:{BRIDGE}", "hub.advertise_interval=2", "hub.tags=lang:en,rp:med"]
    bridge = start_bridge("game.desc=Ours", *announced)
    since = mark()
    bob = join("Robert", "10.99.0.2", "one")
    r = arrives("Bob@ss14", since)
    check(r and r["id"] == b["id"] and int(r["visit"]) > 4, f"a renamed account keeps its key: {r}")
    d = join("Bob", "10.99.0.6", "four")
    r = arrives("Bob_2@ss14", since)
    check(r and (r["ckey"], r["visit"]) == ("bob2@ss14", "1") and r["id"] != b["id"], f"and who has its name now gets another: {r}")
    s = join("ab", "10.99.0.7", "secretive")
    r = arrives("ab_2@ss14", since)
    check(r and r["id"].isdigit() and r["id"] not in (b["id"], a["id"]), f"an id of the account's own for one who hides the machine's: {r}")
    bridge.type("bridge_status")
    check(bridge.says("Robert as Bob@ss14: ", 5), "bridge_status says which key an account has")
    s.stop()
    long = "x" * 30
    accounts(Robert="first", Bob="fourth", a_b="second", ab="third", **{long + "yz": "fifth", long + "zy": "sixth", "___": "seventh"})
    for name, key in ((long + "yz", "x" * 27 + "@ss14"), (long + "zy", "x" * 25 + "_2@ss14"), ("___", "player@ss14")):
        s = join(name, "10.99.0.7", "two")
        check(arrives(key, since), f"{name} is {key}")
        s.stop()

    # The hub
    said = until(lambda: (l := servers()) and l[0]["statusData"]["players"] == 2 and l, 45) or servers()
    check(len(said) == 1 and said[0]["address"] == f"ss14://10.99.0.1:{BRIDGE}", f"the hub lists the bridge: {said}")
    s = said[0]["statusData"] if said else {}
    check((s.get("name"), s.get("players"), s.get("tags"), s.get("round_id")) == ("Who's Station", 2, ["lang:en", "rp:med"], 42), "with name, players, tags and round")
    info = get(f"http://127.0.0.1:{HUB_PORT}/api/servers/info?url=ss14://10.99.0.1:{BRIDGE}")
    check(info["desc"] == "Ours" and info["auth"]["mode"] == "Optional", f"and its description and way to sign in: {info['desc']}, {info['auth']['mode']}")

    # Closed for a while, with players in it
    since = mark()
    bridge.type("cvar bridge.open false")
    check(bridge.says("nobody new is let in", 5) and until(lambda: servers() == [], 15), "a closed bridge leaves the hub's list")
    for signed_in in (True, False):
        s = join("a_b", "10.99.0.7", "two", signed_in=signed_in)
        check(until(lambda: "takes no players from Space Station 14" in s.text(), 40), f"nobody new comes in, {'with' if signed_in else 'without'} an account")
        s.stop()
    check(not re.search("IN |OUT ", game.text(since)), "and those who are in stay")
    bridge.type("cvar bridge.open true")
    check(until(servers, 15), "an open one is listed again")
    s = join("a_b", "10.99.0.7", "two")
    check(arrives("a_b@ss14", since), "and lets players in")
    s.stop()
    game.stop()
    check(until(lambda: servers() and servers()[0]["statusData"]["players"] == 0, 15), "nobody in it while the game is down")

    # Bans
    for who in ("bob@ss14", "10.99.0.8"):
        open(f"{work}/world/ban-{who}", "w").close()
    start_game()
    check(until(lambda: "Banned by host: stay away" in bob.text(), 40), "a banned key is told so")
    check(arrives("Bob_2@ss14"), "the other player is let in")
    since = mark()
    s = join("a_b", "10.99.0.8", "two")
    check(until(lambda: "Banned by host: stay away" in s.text(), 40), "a banned address is told so")
    check(not re.search(r"IN (Bob|a_b)@", game.text()), "neither was in the game")
    s.stop()
    s = join("a_b", "10.99.0.9", "two")
    check(arrives("a_b@ss14", since), "from another address the same player is let in")
    for p in (s, d, bob):
        p.stop()
    bridge.stop()
    check(until(lambda: servers() == [], 10), "a bridge that stopped is no longer listed")

    # No accounts asked for: guests only, with the link too
    bridge = start_bridge("auth.mode=2")
    since = mark()
    bob = join("Robert", "10.99.0.2", "one")
    r = arrives(r"Guest-\d+", since)
    check(r and r["address"] == "10.99.0.2", f"with accounts off everybody is a guest: {r}")
    bob.stop()
    bridge.stop()

    # Without the link, and with a wrong one
    bridge = start_bridge("game.hostname=By hand", linked=False)
    check(bridge.says("is a guest from this machine's own address", 5) and "LOCALHOST_AUTOADMIN" in bridge.text(), "without the link the bridge says what that means")
    since = mark()
    bob = join("Robert", "10.99.0.2", "one")
    r = arrives(r"Guest-\d+", since)
    check(r and r["address"] == "127.0.0.1", f"and the player is a guest from this machine: {r}")
    check(status()["name"] == "By hand", "the owner's own name for the server")
    bob.stop()
    bridge.stop()
    bridge = start_bridge(linked=False, env={"WITHIN_BRIDGE_SECRET": "another secret, as long as it has to be"})
    since = mark()
    bob = join("Robert", "10.99.0.2", "one")
    check(until(lambda: "does not accept logins from this bridge" in bob.text(), 40), "with another secret nobody comes in")
    check(game.says("refusing a login over the trusted link from 127.0.0.1:.*wrong proof", 5), "and the game's log says why")
    check("IN " not in game.text(since), "not even as a guest")
    bob.stop()
    bridge.stop()
    os.chmod(work + "/secret", 0o644)
    bridge = start_bridge()
    check(bridge.says("nobody can join: others can read", 5), "a secret others can read is not used")
    logs = "".join(open(f"{work}/{f}", errors="replace").read() for f in os.listdir(work) if f.endswith(".log"))
    check(open(work + "/secret").read() not in logs, "the secret is in no log")
    check(oct(os.stat(work + "/players/accounts.txt").st_mode & 0o777) == "0o600", "the list of accounts is for its owner")


def lib(loaded=[]):
    if not loaded:
        l = ctypes.CDLL(ours + "/bin/Bridge.Server/libfugue_bridge.so")
        l.fb_connect.restype = ctypes.c_void_p
        l.fb_connect.argtypes = [ctypes.c_char_p, ctypes.c_uint16, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
        l.fb_run.argtypes = [ctypes.c_void_p, ctypes.c_int]
        l.fb_close.argtypes = [ctypes.c_void_p]
        loaded.append(l)
    return loaded[0]


try:
    main()
finally:
    harness.stop_all()
harness.finish()
