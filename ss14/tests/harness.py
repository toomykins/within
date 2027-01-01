"""What identity.py and embedded.py share: programs with their logs, and checks that are printed."""
import json, os, re, shutil, signal, subprocess, sys, time, urllib.request

failed = 0
running = []
here = os.path.dirname(os.path.realpath(__file__))
work = ""  # the folder of the logs


def own_network():
    """Starts the script again in a network of its own that leads nowhere, where each address is another player's."""
    if "OWN_NETWORK" not in os.environ:
        os.environ["OWN_NETWORK"] = "1"
        os.execvp("unshare", ["unshare", "-rn", sys.executable, *sys.argv])
    subprocess.run("ip link set lo up; for i in 1 2 3 4 5 6 7 8 9; do ip addr add 10.99.0.$i/32 dev lo; done;"
                   "ip -6 addr add fd00:99::1/128 dev lo nodad", shell=True, check=True)
    for name in ("DISPLAY", "WAYLAND_DISPLAY", "DBUS_SESSION_BUS_ADDRESS"):
        os.environ.pop(name, None)


def check(ok, what):
    global failed
    failed += not ok
    print("ok  " if ok else "FAIL", what, flush=True)


class Program:
    def __init__(self, name, args, env={}, cwd=None):
        self.log = f"{work}/{name}.log"
        self.out = open(self.log, "ab")
        self.p = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=self.out, stderr=self.out, cwd=cwd,
                                  env={k: v for k, v in {**os.environ, **env}.items() if v is not None})
        running.append(self)

    def text(self, since=0):
        with open(self.log, encoding="utf-8", errors="replace") as f:
            return f.read()[since:]

    def says(self, pattern, seconds=30, since=0):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            if m := re.search(pattern, self.text(since)):
                return m
            if self.p.poll() is not None:
                break
            time.sleep(0.05)
        return re.search(pattern, self.text(since))

    def type(self, line):
        self.p.stdin.write(line.encode() + b"\n")
        self.p.stdin.flush()

    def stop(self):
        if self.p.poll() is None:
            self.p.send_signal(signal.SIGTERM)
            try:
                self.p.wait(10)
            except subprocess.TimeoutExpired:
                self.p.kill()
                self.p.wait()
        if self in running:
            running.remove(self)


def get(url, body=None):
    request = urllib.request.Request(url, body and json.dumps(body).encode(), {"Content-Type": "application/json"})
    with urllib.request.urlopen(request, timeout=10) as r:
        return json.load(r)


def until(f, seconds):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if v := f():
            return v
        time.sleep(0.2)
    return f()


def world(name, folder):
    """Copies a compiled world of world/ to <folder>, and gives its .dmb there."""
    for end in (".dmb", ".rsc"):
        if os.path.exists(f"{here}/world/{name}{end}"):
            shutil.copy(f"{here}/world/{name}{end}", folder)
    return f"{folder}/{name}.dmb"


def stand_in(name):
    """The program that stands in for a service of SS14's, shared with the tests of Fugue's way into OpenDream servers."""
    folder = here + "/../fugue"
    return os.path.realpath(f"{folder}/opendream/tests/{name}.py")


def client(checkout, name, to, home, account=None, more={}):
    """Starts OpenDream's client without a window, as the launcher does. `account` is the service that signs the player in, and the
    status address of the server."""
    os.makedirs(home, exist_ok=True)
    env = {"HOME": home, "XDG_DATA_HOME": home} | more
    if account:
        service, server = account
        login = get(service + "api/auth/authenticate", {"username": name, "password": "not a real one"})
        env |= {"ROBUST_AUTH_SERVER": service, "ROBUST_AUTH_TOKEN": login["token"], "ROBUST_AUTH_USERID": login["userId"],
                "ROBUST_AUTH_PUBKEY": get(server + "info")["auth"]["public_key"], "ROBUST_AUTH_ALLOW_HWID": "1"} | more
    count = sum(1 for f in os.listdir(work) if f.startswith("client"))
    return Program(f"client{count + 1}-{name}", [f"{checkout}/bin/Content.Client/OpenDreamClient", "--headless", "--connect",
                                                 "--connect-address", to, "--username", name, "--cvar", "discord.enabled=false",
                                                 "--cvar", "audio.master_volume=0"], env, checkout + "/bin")


def stop_all():
    for p in list(running):
        p.stop()


def finish():
    print("PASS" if not failed else f"{failed} FAILED")
    sys.exit(failed != 0)
