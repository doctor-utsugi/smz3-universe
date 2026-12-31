#!/usr/bin/env python3
"""Plays the online modes end to end against the STAGING server with the real PC build (build/pc/smz3), headless.

Each client runs on an Xvfb of its own with its own data folder (build/qa/online/<name>/xdg), an LD_PRELOAD (qa_online_shim.c)
that reads and writes the emulator's memory and dumps the menu's texts on the main thread, and a curl on its PATH (qa_curl.py)
that logs every request the client makes and its answer. Keys go in with xdotool.

The staging server is named in build/qa/online-staging.conf (kept out of the repo) or the environment:
  url=http://<staging host>:<port>     (QA_STAGING_URL)   the address the clients use
  ssh=<ssh arguments to its machine>   (QA_STAGING_SSH)   for the cleanup: its data folder, its user unit and Redis
  dir=~/smz3-staging   unit=smz3-staging   redis_db=9
An address of the production server is refused.

Checks (--only, comma separated; all but the slow ones by default):
  daily     the day's daily of each game in --daily-games: Start, a few checks of the challenge's route and its goal written
            into memory once the server's 5 minutes are past; the server's answer must be what daily.js gives for that time and
            proof (held under a quarter of the estimate, accepted otherwise), then the end card and the window's table
  refused   an Original ladder run finished at once: /api/finish refuses it (invalid time), the client puts the run on
            runs/refused.txt and its world goals report goes without "runs"
  race      two clients, a Championship Full room: create, join, close, ready, start, a chat line, a pause asked and voted,
            both back in, a finish the server refuses (under 20 minutes), the other leaves, both end cards
  coop      two clients in one ALttP co-op room: chest flags set on one reach the other (the room's events)
  draft     two clients, an Online draft room: create, join, close (race.js hands out a Draft made by smz3draft), ready,
            start; seed, goal, spot and start items from the server, the same on both; a finish past race.js's minimum
            (60 s or a fifth of the estimate) is accepted and ends the 1 vs 1; both end cards
  weekly, monthly  (--slow; run side by side, 30 and 60 minutes): a ranked run with checks in logic, finished past the server's
            minimum; accepted and on its ladder
Everything the checks leave on staging (rooms in Redis, ladder, daily, goals, races and stats entries of the test installs) is
removed at the end, after a backup of the data folder (staging_cleanup).

Usage: tools/qa/online-modes.py [--only daily,refused,race,coop,draft] [--slow] [--daily-games smz3,z3,sm] [--keep]
Writes build/qa/online-report.txt, screenshots and logs under build/qa/online/; exits 1 when a check failed."""
import argparse, json, os, re, shlex, shutil, subprocess, sys, threading, time, traceback, uuid

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(ROOT, "build", "qa", "online")
REPORT = os.path.join(ROOT, "build", "qa", "online-report.txt")
CONF = os.path.join(ROOT, "build", "qa", "online-staging.conf")
SMZ3 = os.path.join(ROOT, "build", "pc", "smz3")
PRODUCTION = re.compile(r"smz3\.com|duckdns|oracle", re.I)
CORE_INC = ["-Icore/ui", "-Icore/smgen", "-Icore/gen", "-Icore", "-Ifrontends/pc"]
SRAM_GAME = 0x33FE
CFG = {}


def log(*a):
    print(time.strftime("%H:%M:%S"), *a, flush=True)


def load_config():
    if os.path.exists(CONF):
        for l in open(CONF):
            l = l.strip()
            if l and not l.startswith("#") and "=" in l:
                k, v = l.split("=", 1)
                CFG[k.strip()] = v.strip()
    for k in ("url", "ssh", "dir", "unit", "redis_db"):
        if os.environ.get("QA_STAGING_" + k.upper()): CFG[k] = os.environ["QA_STAGING_" + k.upper()]
    CFG.setdefault("dir", "~/smz3-staging")
    CFG.setdefault("unit", "smz3-staging")
    CFG.setdefault("redis_db", "9")
    if not CFG.get("url") or not CFG.get("ssh"):
        sys.exit("name the staging server in %s (url=, ssh=) or QA_STAGING_URL / QA_STAGING_SSH" % CONF)
    if PRODUCTION.search(CFG["url"]) or PRODUCTION.search(CFG["ssh"]):
        sys.exit("refused: %s looks like production; these checks only run against staging" % CFG["url"])
    CFG["url"] = CFG["url"].rstrip("/")


# ---------------------------------------------------------------- tools

def build_tools():
    objs = sorted(os.path.join("build/pc/o", f) for f in os.listdir(os.path.join(ROOT, "build/pc/o"))
                  if f.endswith(".o") and not re.match(r"(pc_|font_data|logo_data|map_data|music_data|padart_data)", f))
    so = os.path.join(OUT, "qa_online_shim.so")
    subprocess.check_call(["gcc", "-shared", "-fPIC", "-O1", "-Icore/ui", "-Icore", "-o", so + ".new", "tools/qa/qa_online_shim.c", "-ldl"], cwd=ROOT)
    os.replace(so + ".new", so)   # a client still running keeps the old one
    for name, src in (("qa_locs", "tools/qa/qa_locs.c"), ("qa_check", "server/ladder/smz3check.c")):
        subprocess.check_call(["g++", "-w", "-O1"] + CORE_INC + ["-x", "c", src, "-x", "none"] + objs +
                              ["build/pc/libsnes9x.a", "build/pc/libmbed.a", "-lm", "-lz", "-lpthread", "-o", os.path.join(OUT, name)], cwd=ROOT)
    bin_dir = os.path.join(OUT, "bin")
    os.makedirs(bin_dir, exist_ok=True)
    link = os.path.join(bin_dir, "curl")
    if os.path.lexists(link): os.remove(link)
    os.symlink(os.path.join(ROOT, "tools", "qa", "qa_curl.py"), link)


SHIM_SYMS = ("emu_wram", "emu_sram", "ui", "settings_active", "welcome_active", "padwiz_active", "g_quit_ask", "g_err_box")


def symbol_offsets():
    """$QA_SYMS for the shim: where its symbols are in this build (nm)."""
    syms = {}
    for line in subprocess.check_output(["nm", SMZ3], text=True).splitlines():
        f = line.split()
        if len(f) == 3 and f[2] in SHIM_SYMS: syms[f[2]] = f[0]
    missing = [s for s in SHIM_SYMS if s not in syms]
    if missing: sys.exit("build/pc/smz3 lacks %s (stripped?)" % ", ".join(missing))
    return ",".join("%s=%s" % kv for kv in syms.items())


LOCS = {}


def locations():
    """smz3_locations: idx -> (id, game 1 Zelda 2 Metroid, misc, addr, flag)."""
    if not LOCS:
        for l in subprocess.check_output([os.path.join(OUT, "qa_locs"), "locs"], text=True).splitlines():
            i, lid, g, m, a, fl = l.split()
            LOCS[int(i)] = (lid, int(g), int(m), int(a, 16), int(fl, 16))
    return LOCS


def logic_order(settings):
    """SMZ3 runs: the checks in logic from the start, round by round, as (round, idx)."""
    path = os.path.join(OUT, "order_settings.json")
    open(path, "w").write(settings)
    out = []
    for l in subprocess.check_output([os.path.join(OUT, "qa_locs"), "order", path], text=True).splitlines():
        f = l.split()
        if len(f) == 8: out.append((int(f[0]), int(f[1])))
    return out


def local_verdict(settings, proof, time_ms):
    """What smz3check built from this tree says of a proof [(idx, ms)]: the server runs the same check."""
    text = settings + "\n" + "".join("%d %d\n" % (l, ms) for l, ms in proof)
    r = subprocess.run([os.path.join(OUT, "qa_check"), str(int(time_ms))], input=text, capture_output=True, text=True, timeout=120)
    return json.loads(r.stdout)


def norm(s):
    return re.sub(r"[^a-z0-9]", "", s.lower())


# ---------------------------------------------------------------- staging

def ssh(cmd, check=True, input=None, timeout=120):
    r = subprocess.run(["ssh", "-o", "BatchMode=yes"] + shlex.split(CFG["ssh"]) + [cmd], capture_output=True, text=True,
                       input=input, timeout=timeout)
    if check and r.returncode: raise RuntimeError("ssh %s: %s" % (cmd[:80], r.stderr.strip()))
    return r.stdout


def api(path, body=None):
    cmd = ["curl", "-s", "-m", "10"]
    if body is not None: cmd += ["-X", "POST", "-H", "Content-Type: application/json", "--data-binary", json.dumps(body)]
    r = subprocess.run(cmd + [CFG["url"] + path], capture_output=True, text=True)
    try: return json.loads(r.stdout)
    except ValueError: return {"raw": r.stdout}


def redis(args, check=True):
    return ssh("redis-cli -n %s %s" % (CFG["redis_db"], args), check=check)


def server_log(since):
    """The staging service's log lines since a time.time()."""
    return ssh("journalctl --user -u %s --since @%d --no-pager -o cat" % (CFG["unit"], int(since)), check=False)


CLEANUP_PY = r'''
import json, os, sys
D = os.path.expanduser(sys.argv[1]) + "/data/"
spec = json.loads(sys.argv[2])
ids, races = set(spec["installs"]), set(spec["races"])
def rw(name, fn):
    p = D + name
    try: d = json.load(open(p))
    except Exception: return
    n = fn(d)
    json.dump(d, open(p + ".tmp", "w"), separators=(",", ":")); os.replace(p + ".tmp", p)
    print(name, n)
def ladder(d):
    b = len(d.get("runs", [])); d["runs"] = [r for r in d.get("runs", []) if r.get("install") not in ids]; return b - len(d["runs"])
def daily(d):
    n = 0
    for w in list(d.get("starts", {})):
        for i in ids:
            if d["starts"][w].pop(i, None) is not None: n += 1
        if not d["starts"][w]: del d["starts"][w]
    for w in list(d.get("results", {})):
        b = len(d["results"][w]); d["results"][w] = [r for r in d["results"][w] if r.get("install") not in ids]; n += b - len(d["results"][w])
        if not d["results"][w]: del d["results"][w]; d.get("settled", {}).pop(w, None)
    for i in ids:
        if d.get("tokens", {}).pop(i, None) is not None: n += 1
    return n
def goals(d):
    n = 0
    for by in d.get("runs", {}).values():
        for i in ids:
            if by.pop(i, None) is not None: n += 1
    for i in ids:
        if d.get("players", {}).pop(i, None) is not None: n += 1
    for m in d.get("months", {}).values():
        for i in ids: m.get("paid", {}).pop(i, None)
    return n
def seen(d):
    return sum(1 for i in ids if d.pop(i, None) is not None)
def players(d):
    n = 0
    for v in d.values():
        if isinstance(v, dict):
            for i in ids:
                if v.pop(i, None) is not None: n += 1
    return n
def racesf(d):
    b = len(d.get("results", [])); d["results"] = [r for r in d.get("results", []) if r.get("id") not in races]; n = b - len(d["results"])
    for t in d.get("ladder", {}).values():
        k = len(t); t[:] = [e for e in t if e.get("install") not in ids]; n += k - len(t)
    return n
for name, fn in (("ladder.json", ladder), ("daily.json", daily), ("goals.json", goals), ("seen.json", seen), ("players.json", players), ("races.json", racesf)):
    rw(name, fn)
'''


def staging_cleanup(installs, rooms, tag):
    """Removes what the test installs left on staging. Backs the data folder up first, stops the service (it writes its files
    on the way out), takes the installs out of its JSON files, starts it again; then deletes the Redis keys of the rooms
    (rooms: (kind, id, code) with kind race or coop) and takes them out of the room lists. Returns report lines."""
    installs = sorted(set(installs))
    rooms = sorted(set(rooms))
    races = [i for k, i, c in rooms if k == "race"]
    out = ["installs %s" % (" ".join(installs) or "-"), "rooms %s" % (" ".join("%s:%s" % (k, c) for k, i, c in rooms) or "-")]
    backup = "%s/data-backup-qa-online-%s.tgz" % (CFG["dir"], tag)
    ssh("cd %s && tar czf %s data" % (CFG["dir"], backup))
    out.append("backup " + backup)
    ssh("systemctl --user stop " + CFG["unit"])
    try:
        r = ssh("python3 -c %s %s %s" % (shlex.quote(CLEANUP_PY), shlex.quote(CFG["dir"]),
                                        shlex.quote(json.dumps({"installs": installs, "races": races}))), check=False)
        out.append("removed from data: " + r.strip().replace("\n", ", "))
    finally:
        ssh("systemctl --user start " + CFG["unit"])
    keys = []
    for kind, rid, code in rooms:
        pre = "smz3:" if kind == "race" else "smz3:coop:"
        keys += [pre + ("race:" if kind == "race" else "room:") + rid, pre + "code:" + code]
        keys += redis("--scan --pattern %s" % shlex.quote("%ssprite:%s:*" % (pre, rid)), check=False).split()
    gone = int((redis("DEL " + " ".join(shlex.quote(k) for k in keys), check=False).strip() or "0")) if keys else 0
    ids = [i for k, i, c in rooms]
    if ids:
        for z in ("smz3:open", "smz3:coop:rooms", "smz3:coop:open"): redis("ZREM %s %s" % (z, " ".join(ids)), check=False)
        redis("SREM smz3:active %s" % " ".join(races), check=False) if races else None
        for k in redis("--scan --pattern 'smz3:by:*'", check=False).split(): redis("SREM %s %s" % (k, " ".join(ids)), check=False)
    out.append("redis keys deleted: %d of %d" % (gone, len(keys)))
    for _ in range(40):
        if "games" in api("/api/games"): break
        time.sleep(1)
    else:
        out.append("WARNING: the staging service did not answer after the restart")
    return out


# ---------------------------------------------------------------- one client

def in_play(w):
    if len(w) < 0x1000: return False
    return w[0x10] in (0x07, 0x09) or (w[0x998] | w[0x999] << 8) == 8


def current_game(s, mode):
    """1 ALttP, 2 Super Metroid, 3 credits, 0 none (smz3_state.c); a single game is always its own."""
    if mode == "z3": return 1
    if mode == "sm": return 2
    return {0x00: 1, 0xFF: 2, 0x11: 3}.get(s[SRAM_GAME] if len(s) > SRAM_GAME else -1, 0)


class Client:
    GAMES = {"smz3": 0, "z3": 1, "sm": 2}

    def __init__(self, name, display, offsets, game="smz3"):
        self.name, self.display, self.offsets, self.game = name, display, offsets, game
        self.dir = os.path.join(OUT, name)
        self.xdg = os.path.join(self.dir, "xdg")
        self.net = os.path.join(self.dir, "net.jsonl")
        self.install = "0a0a%04x-%s" % (display, str(uuid.uuid4())[9:])
        self.xvfb = self.proc = None
        shutil.rmtree(self.dir, ignore_errors=True)
        os.makedirs(os.path.join(self.xdg, "smz3", "runs"), exist_ok=True)
        base = os.environ.get("SMZ3_BASE", os.path.expanduser("~/.local/share/smz3/base"))
        subprocess.check_call([SMZ3, "config", "--sm", os.path.join(base, "supermetroid.sfc"), "--z3", os.path.join(base, "alttp.sfc")],
                              env=dict(os.environ, XDG_DATA_HOME=self.xdg), stdout=subprocess.DEVNULL)
        runs = os.path.join(self.xdg, "smz3", "runs")
        open(os.path.join(runs, "install_id"), "w").write(self.install)
        open(os.path.join(runs, "player.txt"), "w").write("QA %s\t\t1\n" % name[:12])   # online runs upload without asking
        open(os.path.join(self.xdg, "smz3", "menu.txt"), "w").write("%d 0 0 0" % self.GAMES[game])

    def start(self, extra=None):
        if not os.path.exists("/tmp/.X11-unix/X%d" % self.display):
            self.xvfb = subprocess.Popen(["Xvfb", ":%d" % self.display, "-screen", "0", "1280x800x24", "-nolisten", "tcp"],
                                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            for _ in range(50):
                if os.path.exists("/tmp/.X11-unix/X%d" % self.display): break
                time.sleep(0.1)
        env = dict(os.environ, DISPLAY=":%d" % self.display, SDL_AUDIODRIVER="dummy", XDG_DATA_HOME=self.xdg, SMZ3_SERVER=CFG["url"],
                   QA_DIR=self.dir, QA_SYMS=self.offsets, QA_NETLOG=self.net, PATH=os.path.join(OUT, "bin") + ":" + os.environ["PATH"],
                   LD_PRELOAD=os.path.join(OUT, "qa_online_shim.so"))
        env.update(extra or {})
        self.proc = subprocess.Popen([SMZ3], cwd=self.dir, env=env, stdout=open(os.path.join(self.dir, "client.log"), "a"),
                                     stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, start_new_session=True)
        self.wait_ui(lambda u: True, 30, "first frame")

    def stop(self):
        for p in (self.proc, self.xvfb):
            if p and p.poll() is None:
                p.terminate()
                try: p.wait(5)
                except subprocess.TimeoutExpired: p.kill()
        self.proc = self.xvfb = None

    def alive(self):
        return self.proc is not None and self.proc.poll() is None

    # memory and menu, through the shim
    def cmd(self, text, timeout=10):
        out = os.path.join(self.dir, "out")
        if os.path.exists(out): os.remove(out)
        tmp = os.path.join(self.dir, "cmd.tmp")
        open(tmp, "w").write(text.rstrip("\n") + "\n")
        os.rename(tmp, os.path.join(self.dir, "cmd"))
        end = time.time() + timeout
        while time.time() < end:
            if os.path.exists(out): return open(out).read()
            if not self.alive(): raise RuntimeError("%s: the client is gone (see %s/client.log)" % (self.name, self.dir))
            time.sleep(0.05)
        raise RuntimeError("%s: the shim did not answer (%s)" % (self.name, text.split()[0]))

    def mem(self):
        p = os.path.join(self.dir, "mem")
        self.cmd("dump " + p)
        return bytearray(open(p + ".wram", "rb").read()), bytearray(open(p + ".sram", "rb").read())

    def ui(self):
        p = os.path.join(self.dir, "ui.txt")
        self.cmd("ui " + p)
        d = {"texts": [], "lines": [], "players": []}
        for l in open(p, errors="replace").read().splitlines():
            if l.startswith("T "):
                f = l.split(" ", 3)
                d["texts"].append(f[3] if len(f) > 3 else "")
            elif l.startswith("race_line="): d["lines"].append(l[10:])
            elif re.match(r"race_p\d+=", l): d["players"].append(l.split("=", 1)[1])
            elif "=" in l:
                k, v = l.split("=", 1)
                d[k] = int(v) if re.fullmatch(r"-?\d+", v) else v
        return d

    def wait_ui(self, pred, timeout=30, what="menu state"):
        end, last = time.time() + timeout, None
        while time.time() < end:
            try:
                last = self.ui()
                if pred(last): return last
            except RuntimeError:
                if not self.alive(): raise
            time.sleep(0.3)
        raise RuntimeError("%s: no %s in %ds (screen %s: %s)" % (self.name, what, timeout, last and last.get("screen"),
                                                                 last and " | ".join(last["texts"][:16])))

    @staticmethod
    def text(pat):
        return lambda u: any(re.search(pat, t, re.I) for t in u["texts"])

    def key(self, *keys, hold=0.12, gap=0.3):
        env = dict(os.environ, DISPLAY=":%d" % self.display)
        for k in keys:
            subprocess.run(["xdotool", "keydown", k], env=env)
            time.sleep(hold)
            subprocess.run(["xdotool", "keyup", k], env=env)
            time.sleep(gap)

    def type(self, text):
        subprocess.run(["xdotool", "type", "--delay", "80", text], env=dict(os.environ, DISPLAY=":%d" % self.display))

    def shot(self, label):
        path = os.path.join(OUT, "%s_%s.png" % (self.name, label))
        subprocess.run(["import", "-window", "root", path], env=dict(os.environ, DISPLAY=":%d" % self.display),
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        return path

    def ocr(self, path):
        try: return subprocess.run(["tesseract", path, "-", "--psm", "11"], capture_output=True, text=True, timeout=60).stdout
        except (OSError, subprocess.TimeoutExpired): return ""

    # what the client sent and heard (qa_curl.py)
    def requests(self, path_re, method=None, after=0):
        out = []
        if os.path.exists(self.net):
            for l in open(self.net):
                try: e = json.loads(l)
                except ValueError: continue
                if e["t"] >= after and re.search(path_re, e["url"]) and (not method or e["method"] == method): out.append(e)
        return out

    def wait_request(self, path_re, method=None, timeout=60, after=0, pred=None):
        end = time.time() + timeout
        while time.time() < end:
            hit = [e for e in self.requests(path_re, method, after) if not pred or pred(e)]
            if hit: return hit[0]
            if not self.alive(): break
            time.sleep(0.5)
        raise RuntimeError("%s: no %s %s in %ds" % (self.name, method or "", path_re, timeout))

    def into_play(self, timeout=300, press=True):
        """Start and A by turns through the title, file select and name until the game runs (press: False only waits)."""
        end, k = time.time() + timeout, 0
        while time.time() < end:
            w, s = self.mem()
            if in_play(w): return w, s
            if press: self.key(["Return", "x", "x", "x"][k % 4], hold=0.1, gap=0.35)
            else: time.sleep(0.5)
            k += 1
        raise RuntimeError("%s: never in play" % self.name)

    def write_flag(self, idx, w, s):
        """Marks location idx of smz3_locations cleared where the client reads it (smz3_location_cleared)."""
        lid, g, misc, addr, flag = locations()[idx]
        cur = current_game(s, self.game)
        if g == 1:
            off = 0x280 + addr if misc else addr * 2 + (flag >> 3)
            mask = flag if misc else 1 << (flag & 7)
            op, at = ("wo", 0xF000 + off) if cur == 1 else ("so", off)
            self.cmd("%s %x %x" % (op, at, mask))
        else:
            if cur == 2: self.cmd("wo %x %x" % (0xD870 + addr, flag))
            elif self.game == "sm": raise RuntimeError("Super Metroid alone runs in Metroid")
            else: self.cmd("so %x %x" % (0x20C0 + addr, flag))

    # the menus, by their cursors (the host's own boxes, Options and Quit, are never left open)
    def settle(self):
        for _ in range(6):
            u = self.ui()
            if u["settings_active"] or u["quit_ask"] or u["err_box"]: self.key("Escape", gap=0.8)
            else: return u
        raise RuntimeError("%s: a box of the host stays open" % self.name)

    def cursor(self, field, target, up="Up", down="Down", limit=14):
        for _ in range(limit):
            u = self.settle()
            if u[field] == target: return u
            self.key(down if u[field] < target else up, gap=0.3)
        raise RuntimeError("%s: %s never reached %s" % (self.name, field, target))

    def press_a(self, screen_before):
        """A (X), checked to have left the screen it was pressed on."""
        for k in range(4):   # a press can be lost while the screen still eases in, or the machine is busy
            self.key("x", gap=0.6)
            try: return self.wait_ui(lambda u: u["screen"] != screen_before, 4 + 2 * k, "next screen")
            except RuntimeError:
                if k == 3: raise

    def press(self, key, pred, what, tries=4):
        """key, again while pred does not hold (a press is lost while a screen eases in or the machine is busy)."""
        for k in range(tries):
            self.key(key, gap=0.6)
            try: return self.wait_ui(pred, 4 + 3 * k, what)
            except RuntimeError:
                if k == tries - 1: raise

    def enter_game(self):
        """From anywhere in the menus to the start menu of this client's game."""
        mode = self.GAMES[self.game]
        for _ in range(24):
            u = self.settle()
            if u["screen"] == 17 and u["game_mode"] == mode: return u
            if u["screen"] == 27:
                self.key("Right" if u["game_cursor"] != mode else "x", gap=1.6)   # the carousel turns for a while
            else:
                self.key("Escape", gap=1.2)
        raise RuntimeError("%s: never in the start menu of %s" % (self.name, self.game))

    HOME = {"start": 0, "draft": 1, "championship": 2, "coop": 3, "ap": 4}

    def home(self, row):
        self.enter_game()
        self.cursor("home_cursor", self.HOME[row])
        return self.press_a(17)

    def type_code(self, code):
        self.wait_ui(lambda u: u["screen"] == 8, 10, "code screen")
        for _ in range(12):
            if not self.ui()["name"]: break
            self.key("BackSpace", gap=0.15)
        self.type(code)
        self.wait_ui(lambda u: u["name"] == code, 10, "code typed")
        self.key("Return", gap=1)


def free_display(start=[85], lock=threading.Lock()):
    with lock:
        n = start[0]
        while os.path.exists("/tmp/.X11-unix/X%d" % n) or os.path.exists("/tmp/.X%d-lock" % n): n += 1
        start[0] = n + 1
        return n


CLIENTS = []


def new_client(name, game, offsets):
    c = Client(name, free_display(), offsets, game)
    CLIENTS.append(c)
    return c


RESULTS = []


def result(check, ok, evidence, shots=()):
    ok = None if ok is None else bool(ok)
    RESULTS.append({"check": check, "ok": ok, "evidence": evidence, "shots": [s for s in shots if s]})
    log("%s %s: %s" % ({True: "PASS", False: "FAIL", None: "SKIP"}[ok], check, evidence))


def reply_json(e):
    try: return json.loads(e["reply"])
    except (ValueError, TypeError): return {}


def proof_of(body):
    """[(idx, ms)] of a finish body's proof, and whether it held only digits, spaces and line ends."""
    text = body.get("proof", "")
    clean = re.fullmatch(r"[0-9 \n]*", text) is not None
    out = []
    for l in text.splitlines():
        f = l.split()
        if len(f) == 2 and f[0].isdigit() and f[1].isdigit(): out.append((int(f[0]), int(f[1])))
    return out, clean


def speed_hold(times, t):
    """server.js speedHold: under half the median of a table of 5 or more."""
    if len(times) < 5: return None
    m = sorted(times)[len(times) >> 1]
    return "under half the median" if t * 2 < m else None


# ---------------------------------------------------------------- daily

DAILY_MIN_MS = 5 * 60 * 1000   # daily.js MIN_MS
FAST_SHARE = 0.25


def zelda_block(c, s):
    """Where the ALttP save block is live: work RAM at $7EF000 while ALttP runs, the start of the save RAM otherwise."""
    return ("w", 0xF000) if current_game(s, c.game) == 1 else ("s", 0)


def goal_pokes(c, check, w, s):
    """Shim commands that make a daily goal (smz3_goal.h) read as met; None when it needs Link or Samus somewhere else."""
    kind, _, val = check.partition(":")
    sm_live = current_game(s, c.game) == 2
    mem, at = zelda_block(c, s)
    if kind == "loc":
        return [("flag", int(val))]
    if kind == "zboss":
        return ["%so %x 8" % (mem, at + int(val, 16) * 2 + 1)]
    if kind == "aga":
        return ["%s %x 3" % (mem, at + 0x3C5)]
    if kind in ("smboss", "smbosses"):
        areas = [[1, 3, 4, 2][int(val)]] if kind == "smboss" else [1, 3, 4, 2][:int(val)]
        return ["%s %x 1" % ("wo", 0xD828 + a) if sm_live or c.game == "sm" else "so %x 1" % (0x2078 + a) for a in areas]
    if kind == "crystals":
        return ["%so %x %x" % (mem, at + 0x37A, (1 << int(val)) - 1)]
    if kind == "zdungeon" and current_game(s, c.game) == 1 and w[0x10] == 7 and w[0x1B]:
        return ["w 40c %x" % int(val, 16)]
    if kind == "smarea" and sm_live:
        return ["w 79f %x" % int(val)]
    return None


def daily_route(c, challenge, goal_loc):
    """Up to three checks of the challenge's route (steps, in order) that smz3_locations names, then for SMZ3 the checks in
    logic from the start; never the goal's own location."""
    locs = locations()
    by_name = {norm(v[0]): i for i, v in locs.items()}
    want_game = {"z3": 1, "sm": 2}.get(c.game)
    out = []
    for st in challenge.get("steps", []):
        i = by_name.get(norm(st.get("location", "")))
        if i is not None and i != goal_loc and (not want_game or locs[i][1] == want_game) and i not in out: out.append(i)
    if c.game == "smz3" and len(out) < 3:
        out += [i for r, i in logic_order(challenge["settings"]) if r == 0 and i != goal_loc and i not in out]
    return out[:3]


def check_daily(game, offsets):
    name = "daily-" + game
    c = new_client(name, game, offsets)
    shots = []
    try:
        c.start()
        c.home("start")
        c.wait_ui(lambda u: u["screen"] == 0 and u["daily_loaded"] == 1, 30, "run list with the daily")
        for _ in range(4):
            if c.ui()["daily_sel"] == 1: break
            c.key("Up", gap=0.4)
        u = c.press_a(0)
        u = c.wait_ui(lambda u: u["screen"] == 15, 10, "Daily screen")
        window = u["daily_window"]
        if not window or u["daily_state"] != 1:
            return result(name, None, "no open window to start (window %r, state %s)" % (window, u["daily_state"]))
        table_before = api("/api/daily/table?window=%s&game=%s" % (window, game))
        c.cursor("daily_cursor", 0)
        t0 = time.time()
        c.press("x", lambda u: u["screen"] != 15 or u["status"], "the daily starting")
        st = c.wait_request(r"/api/daily/start", "POST", 60, t0)
        start = reply_json(st)
        if st["status"] != 200: return result(name, False, "daily/start answered %s %s" % (st["status"], st["reply"][:120]))
        challenge = json.loads(ssh("cat %s/data/daily/%s.json" % (CFG["dir"], window)))
        check = challenge["goal"]["check"]
        est_min = challenge.get("estimate", {}).get("searchMin")
        goal_loc = int(check[4:]) if check.startswith("loc:") else -1
        w, s = c.into_play()
        t_play = time.time()
        route = daily_route(c, challenge, goal_loc)
        for k, idx in enumerate(route):   # a check every 30 s from 20 s into play (smz3check: first after 15 s, 6 s per check)
            while time.time() < t_play + 20 + 30 * k: time.sleep(1)
            w, s = c.mem()
            c.write_flag(idx, w, s)
        while time.time() < max(t_play, t0) + DAILY_MIN_MS / 1000 + 15: time.sleep(2)
        w, s = c.mem()
        pokes = goal_pokes(c, check, w, s)
        if pokes is None:
            shots.append(c.shot("daily_goal"))
            return result(name, None, "goal %s (%s) needs the player in a place; not written" % (check, challenge["goal"]["text"]), shots)
        t1 = time.time()
        for p in pokes:
            if isinstance(p, tuple): c.write_flag(p[1], w, s)
            else: c.cmd(p)
        fin = c.wait_request(r"/api/daily/finish", "POST", 120, t1)
        body = json.loads(fin["body"])
        got = reply_json(fin)
        proof, _ = proof_of(body)
        # what daily.js does with this finish
        verdict = local_verdict(challenge["settings"], proof, body["timeMs"])
        elapsed = fin["t"] * 1000 - start["startedAt"]
        if body["timeMs"] < DAILY_MIN_MS or body["timeMs"] > elapsed + 5000: want = (400, "invalid time")
        elif not verdict["ok"]: want = (400, "not accepted")
        else:
            late = start["startedAt"] + body["timeMs"] > start["closesAt"]
            fast = est_min is not None and body["timeMs"] < est_min * 60000 * FAST_SHARE
            hold = verdict["reason"] if verdict["suspect"] else None if late else "under a quarter of the estimate" if fast \
                else speed_hold([r["timeMs"] for r in table_before.get("runs", [])], body["timeMs"])
            want = (200, "held" if hold else "late" if late else "ranked", hold)
        is_ = (fin["status"], "held" if got.get("held") else "late" if got.get("late") else "ranked") if fin["status"] == 200 \
            else (fin["status"], got.get("error"))
        time.sleep(8)
        card = c.shot("daily_card")
        shots.append(card)
        text = c.ocr(card)
        sub = "" if game == "smz3" else game   # each game keeps its own runs (pc_store.c)
        result_file = os.path.join(c.xdg, "smz3", "runs", sub, "daily.result")
        line = open(result_file).read() if os.path.exists(result_file) else ""
        table = api("/api/daily/table?window=%s&game=%s" % (window, game))
        listed = any(r.get("player") == "QA " + name[:12] for r in table.get("runs", []))
        want_listed = want[0] == 200 and want[1] == "ranked"
        ok = is_ == want[:2] and "COMPLETE" in text.upper() and listed == want_listed and bool(line)
        result(name, ok, "window %s goal %s (%s), estimate %s min; time %.1f s, proof %d checks (%s); smz3check %s; "
               "server %s %s, rules say %s%s; card '%s', result line '%s'; on the table: %s (should be %s)" % (
                   window, check, challenge["goal"]["text"], est_min, body["timeMs"] / 1000, len(proof),
                   " ".join(locations()[i][0] for i, _ in proof), json.dumps(verdict), fin["status"], fin["reply"][:120],
                   "/".join(str(x) for x in want[:2]), " (%s)" % want[2] if len(want) > 2 and want[2] else "",
                   "COMPLETE" if "COMPLETE" in text.upper() else "not read", line, listed, want_listed), shots)
    except Exception as e:
        shots.append(c.shot("daily_error"))
        result(name, False, "%s: %s" % (type(e).__name__, e), shots)
        traceback.print_exc()
    finally:
        c.stop()


# ---------------------------------------------------------------- a ladder run refused

def start_run(c, mode_row):
    """Start / Load game, the first slot's New run, the mode row (1 Original, 4 Monthly, 5 Weekly), Start: into the game."""
    c.home("start")
    c.wait_ui(lambda u: u["screen"] == 0, 20, "run list")
    for _ in range(4):
        if c.ui()["daily_sel"] == 0: break
        c.key("Down", gap=0.4)
    c.cursor("slot_cursor", 0)
    c.press_a(0)
    c.wait_ui(lambda u: u["screen"] == 6, 10, "run modes")
    c.cursor("mode_cursor", mode_row)
    c.press_a(6)
    u = c.wait_ui(lambda u: u["screen"] == 9, 10, "sprites and Start")
    c.cursor("start_cursor", 3)
    t = time.time()
    c.press("x", lambda u: u["screen"] != 9 or u["status"], "the run starting")
    return t


def check_refused(offsets):
    name = "refused"
    c = new_client(name, "smz3", offsets)
    shots = []
    try:
        c.start()
        t = start_run(c, 1)
        c.into_play()   # the client asks for the run's token once the game plays
        st = c.wait_request(r"/api/start$", "POST", 120, t)
        time.sleep(20)
        t1 = time.time()
        c.cmd("s %x 11" % SRAM_GAME)   # the credits: a finished run
        fin = c.wait_request(r"/api/finish$", "POST", 120, t1)
        time.sleep(6)
        shots.append(c.shot("refused_card"))
        runs = os.path.join(c.xdg, "smz3", "runs")
        refused = open(os.path.join(runs, "refused.txt")).read().split() if os.path.exists(os.path.join(runs, "refused.txt")) else []
        rep = None
        end = time.time() + 90
        while time.time() < end and not rep:
            reps = [e for e in c.requests(r"/api/goals/report", "POST", fin["t"]) if refused and json.loads(e["body"]).get("run") in refused]
            rep = reps[-1] if reps else None
            if not rep: time.sleep(2)
        counts = json.loads(rep["body"]).get("counts", {}) if rep else None
        before = [json.loads(e["body"]).get("counts", {}) for e in c.requests(r"/api/goals/report", "POST", t) if e["t"] < fin["t"]]
        ladder = api("/api/ladder?kind=original")
        listed = any(r.get("player") == "QA refused" for r in ladder.get("runs", []))
        ok = st["status"] == 200 and fin["status"] == 400 and "invalid time" in fin["reply"] and refused and counts is not None \
            and "runs" not in counts and not listed
        result(name, ok, "/api/start %s; finish timeMs %s -> %s %s; runs/refused.txt %s; goals report after it %s "
               "(reports before: %s); on the Original ladder: %s" % (
                   st["status"], json.loads(fin["body"]).get("timeMs"), fin["status"], fin["reply"][:60], refused or "missing",
                   json.dumps(counts) if counts is not None else "none in 90 s", json.dumps(before[-2:]) if before else "none", listed), shots)
    except Exception as e:
        shots.append(c.shot("refused_error"))
        result(name, False, "%s: %s" % (type(e).__name__, e), shots)
        traceback.print_exc()
    finally:
        c.stop()


# ---------------------------------------------------------------- race

def both(fn, *clients):
    errs = []
    def run(c):
        try: fn(c)
        except Exception as e: errs.append("%s: %s" % (c.name, e))
    ts = [threading.Thread(target=run, args=(c,)) for c in clients]
    for t in ts: t.start()
    for t in ts: t.join()
    if errs: raise RuntimeError("; ".join(errs))


def make_room(a, b, row):
    """a creates a private room from Championship or Co-op, b joins with its code; returns the code."""
    a.home(row)
    a.wait_ui(lambda u: u["screen"] == 20, 10, "Create / Join")
    a.cursor("race_cursor", 0)
    a.press_a(20)
    if row == "championship":   # Online draft and Co-op have no format to pick
        a.wait_ui(lambda u: u["screen"] == 21, 10, "Full / Partial")
        a.cursor("race_cursor", 0)
        a.press_a(21)
    a.wait_ui(lambda u: u["screen"] == 23, 10, "Private / Public")
    a.cursor("race_cursor", 0)
    a.press("x", lambda u: u["screen"] != 23, "room made")
    code = a.wait_ui(lambda u: u["screen"] == 25 and u["race_code"], 30, "room code")["race_code"]
    b.home(row)
    b.wait_ui(lambda u: u["screen"] == 20, 10, "Create / Join")
    b.cursor("race_cursor", 1)
    b.press_a(20)
    b.type_code(code)
    b.wait_ui(lambda u: u["screen"] == 25 and u["race_n"] == 2, 30, "in the room")
    a.wait_ui(lambda u: u["race_n"] == 2, 30, "second player")
    return code


def check_race(offsets):
    name = "race"
    a, b = new_client("race-a", "smz3", offsets), new_client("race-b", "smz3", offsets)
    shots, notes = [], []
    try:
        both(lambda c: c.start(), a, b)
        code = make_room(a, b, "championship")
        notes.append("room %s" % code)
        a.cursor("race_cursor", a.ui()["race_n"])   # Start race, under the players (A on another player removes them)
        a.press("x", lambda u: u["screen"] == 26, "ready room")
        both(lambda c: c.wait_ui(lambda u: u["screen"] == 26, 20, "ready room"), a, b)
        def ready(c):
            c.cursor("race_cursor", 2)
            c.press("x", lambda u: u["race_state"] == 3 or any("|QA %s|ready=1" % c.name in p for p in u["players"]), "ready")
        both(ready, a, b)
        both(lambda c: c.wait_ui(lambda u: u["race_state"] == 3, 30, "race running"), a, b)
        notes.append("both ready, running")
        both(lambda c: c.into_play(), a, b)
        # chat: the tracker's CHAT tab is the last one, one step left of RUN
        line = "qa chat %d" % (time.time() % 10000)
        t = time.time()
        a.key("Tab", "q")
        a.type(line)
        a.key("Return")
        a.wait_request(r"/api/race/poll", "POST", 20, t, pred=lambda e: line in e["body"])
        b.wait_ui(lambda u: any(line in l for l in u["lines"]), 20, "chat line on the other")
        notes.append("chat '%s' reached b" % line)
        shots.append(a.shot("race_chat"))
        # pause: F4 on the CHAT tab opens the picker, Enter asks; the other answers Enter (yes)
        t = time.time()
        a.key("F4", gap=0.6)
        a.key("Return")
        pa = a.wait_request(r"/api/race/pause", "POST", 20, t)
        b.wait_ui(lambda u: any("asks to pause" in l for l in u["lines"]), 20, "pause asked")
        time.sleep(1.5)
        shots.append(b.shot("race_vote"))
        b.key("Return")
        vo = b.wait_request(r"/api/race/vote", "POST", 20, t)
        both(lambda c: c.wait_ui(lambda u: u["race_state"] == 6, 20, "race paused"), a, b)
        notes.append("pause %s, vote %s, paused" % (pa["status"], vo["status"]))
        time.sleep(2)
        shots += [a.shot("race_paused"), b.shot("race_paused")]
        both(lambda c: c.key("Return"), a, b)   # Back to menu
        def back(c):
            c.wait_ui(lambda u: u["screen"] == 17, 30, "start menu")
            c.home("championship")
            c.wait_ui(lambda u: u["screen"] == 19 and u["race_paused"] == code, 15, "the paused race row")
            c.cursor("race_cursor", 0)
            c.press("x", lambda u: any("%s is back" % ("QA " + c.name) in l for l in u["lines"]), "back in the race")
        t = time.time()
        both(back, a, b)
        both(lambda c: c.wait_request(r"/api/race/back", "POST", 30, t), a, b)
        both(lambda c: c.wait_ui(lambda u: u["race_state"] == 3 and any("goes on" in l for l in u["lines"]), 40, "race going on"), a, b)
        time.sleep(25)   # the games load the race's state and hold until goAt, 20 s after the last one is back
        playing = []
        for c in (a, b):
            w, _ = c.mem()
            playing.append("%s %s" % (c.name, "in play" if in_play(w) else "not in play"))
        notes.append("both back, the race goes on (%s)" % ", ".join(playing))
        t = time.time()
        a.cmd("s %x 11" % SRAM_GAME)   # a's game reads as finished: far under the 20 minutes race.js takes
        fin = a.wait_request(r"/api/race/finish", "POST", 30, t)
        fbody = json.loads(fin["body"])
        _, clean = proof_of(fbody)
        notes.append("finish -> %s %s" % (fin["status"], fin["reply"][:40]))
        time.sleep(2)
        shots.append(a.shot("race_finish_refused"))
        t = time.time()
        b.key("Escape", gap=1)
        shots.append(b.shot("race_leave_box"))
        b.key("Return")
        lv = b.wait_request(r"/api/race/leave", "POST", 20, t)
        room = reply_json(lv).get("room", {})
        time.sleep(5)
        card_a, card_b = a.shot("race_end"), b.shot("race_end")
        shots += [card_a, card_b]
        ta = a.ocr(card_a)
        win = [p for p in room.get("players", []) if p.get("place") == 1]
        ok = fin["status"] == 400 and "invalid time" in fin["reply"] and lv["status"] == 200 and room.get("state") == "finished" \
            and room.get("endWhy") == "last one left" and win and win[0]["name"] == "QA race-a" and "VICTORY" in ta.upper()
        notes.append("b left: room %s (%s), winner %s; a's card %s" % (room.get("state"), room.get("endWhy"),
                                                                       win[0]["name"] if win else "-", "VICTORY" if "VICTORY" in ta.upper() else "not read"))
        result(name, ok, "; ".join(notes), shots)
        result("race-proof", clean, "the race finish's proof field: %r (%d bytes) for a run with no check" % (fbody.get("proof", "")[:40], len(fbody.get("proof", ""))))
    except Exception as e:
        shots += [a.shot("race_error"), b.shot("race_error")]
        result(name, False, "; ".join(notes + ["%s: %s" % (type(e).__name__, e)]), shots)
        traceback.print_exc()
    finally:
        a.stop(); b.stop()


# ---------------------------------------------------------------- draft

DRAFT_MIN_MS = 60 * 1000   # race.js: a Draft finish needs max(DRAFT_MIN_MS, estimate * DRAFT_SHARE)
DRAFT_SHARE = 0.2


def last_room(c, after=0):
    """The room of the client's newest race answer that carries one."""
    for e in reversed(c.requests(r"/api/race/", "POST", after)):
        r = reply_json(e).get("room")
        if r: return r
    return {}


def check_draft(offsets):
    """Online draft, two clients: the room's goal, start and seed come from the server (race.js takes a Draft made by
    smz3draft) and are the same on both; a finish past race.js's minimum is accepted and ends the 1 vs 1; both end cards."""
    name = "draft"
    a, b = new_client("draft-a", "smz3", offsets), new_client("draft-b", "smz3", offsets)
    shots, notes = [], []
    try:
        both(lambda c: c.start(), a, b)
        code = make_room(a, b, "draft")
        notes.append("room %s" % code)
        t = time.time()
        a.cursor("race_cursor", a.ui()["race_n"])   # Start race, under the players
        a.press("x", lambda u: u["screen"] == 26, "ready room")
        cl = a.wait_request(r"/api/race/close", "POST", 60, t)
        both(lambda c: c.wait_ui(lambda u: u["screen"] == 26, 30, "ready room"), a, b)
        def ready(c):
            c.cursor("race_cursor", 2)
            c.press("x", lambda u: u["race_state"] == 3 or any("|QA %s|ready=1" % c.name in p for p in u["players"]), "ready")
        both(ready, a, b)
        both(lambda c: c.wait_ui(lambda u: u["race_state"] == 3, 30, "race running"), a, b)
        time.sleep(3)
        ra, rb = last_room(a), last_room(b)
        def facts(r):
            st = json.loads(r.get("settings") or "{}")
            d = r.get("draft") or {}
            return {"seed": r.get("seed"), "goal": st.get("goal"), "goal_text": d.get("goal"), "spot": d.get("spot"),
                    "start": d.get("start"), "estimateMin": d.get("estimateMin"), "format": r.get("format")}
        fa, fb = facts(ra), facts(rb)
        same = fa == fb and fa["format"] == "draft" and fa["seed"] and fa["goal"] and fa["goal_text"]
        notes.append("close %s; a and b see %s: seed %s, goal %s (%s), spot %s, start %s, estimate %s min" % (
            cl["status"], "the same" if fa == fb else "DIFFERENT (b: %s)" % json.dumps(fb), fa["seed"], fa["goal"], fa["goal_text"],
            fa["spot"], json.dumps(fa["start"]), fa["estimateMin"]))
        both(lambda c: c.into_play(), a, b)
        shots += [a.shot("draft_play"), b.shot("draft_play")]
        # the goal the game reads: the ROM each client made is from the room's settings, so its goal shows on the tracker
        min_ms = max(DRAFT_MIN_MS, (fa["estimateMin"] or 0) * 60000 * DRAFT_SHARE)
        go = ra.get("goAt") or ra.get("startAt")
        offset = reply_json(a.requests(r"/api/race/poll", "POST")[-1]).get("now", 0) - a.requests(r"/api/race/poll", "POST")[-1]["t"] * 1000
        while (time.time() * 1000 + offset) - go < min_ms + 15000: time.sleep(2)
        t = time.time()
        a.cmd("s %x 11" % SRAM_GAME)   # a's game reads as finished (the credits): race.js trusts a Draft's finish, only its time counts
        fin = a.wait_request(r"/api/race/finish", "POST", 30, t)
        got = reply_json(fin)
        room = got.get("room", {})
        want = (200, "finished", "finish")
        is_ = (fin["status"], room.get("state"), room.get("endWhy"))
        notes.append("finish %.0f s after the go (race.js minimum %.0f s) -> %s %s, time %s ms; should be 200, room finished (finish)" % (
            (fin["t"] * 1000 + offset - go) / 1000, min_ms / 1000, fin["status"], room.get("state"), got.get("timeMs")))
        time.sleep(6)
        ca, cb = a.shot("draft_end"), b.shot("draft_end")
        shots += [ca, cb]
        ta, tb = a.ocr(ca).upper(), b.ocr(cb).upper()
        rb2 = last_room(b, t)
        winner = [p["name"] for p in rb2.get("players", []) if p.get("place") == 1]
        notes.append("b's room %s, winner %s; a's card %s; b's card %s" % (rb2.get("state"), winner,
                     "VICTORY" if "VICTORY" in ta else "not read", re.sub(r"\s+", " ", tb)[:80]))
        ok = same and is_ == want and "VICTORY" in ta and winner == ["QA draft-a"] and rb2.get("state") == "finished"
        result(name, ok, "; ".join(notes), shots)
    except Exception as e:
        shots += [a.shot("draft_error"), b.shot("draft_error")]
        result(name, False, "; ".join(notes + ["%s: %s" % (type(e).__name__, e)]), shots)
        traceback.print_exc()
    finally:
        a.stop(); b.stop()


# ---------------------------------------------------------------- co-op

def coop_flag_reaches(src, dst, loc_name):
    locs = locations()
    idx = [i for i, v in locs.items() if v[0] == loc_name][0]
    lid, g, misc, addr, flag = locs[idx]
    off, mask = 0xF000 + addr * 2 + (flag >> 3), 1 << (flag & 7)
    w0, _ = dst.mem()
    ws, ss = src.mem()
    t = time.time()
    src.write_flag(idx, ws, ss)
    got = None
    while time.time() < t + 30:
        w, _ = dst.mem()
        if w[off] & mask:
            got = time.time() - t
            break
        time.sleep(0.5)
    time.sleep(4)   # the item comes at the ROM's next safe moment
    w, _ = dst.mem()
    items = [hex(0xF000 + k) for k in range(0x340, 0x480) if w0[0xF000 + k] != w[0xF000 + k]]
    sent = [e for e in src.requests(r"/api/coop/poll", "POST", t) if '"t":"loc","l":%d' % idx in e["body"]]
    return got, items, bool(sent)


def check_coop(offsets):
    name = "coop"
    a, b = new_client("coop-a", "z3", offsets), new_client("coop-b", "z3", offsets)
    shots, notes = [], []
    try:
        both(lambda c: c.start(), a, b)
        code = make_room(a, b, "coop")
        notes.append("room %s" % code)
        b.cursor("race_cursor", 2)   # Ready
        b.press("x", lambda u: any("|QA coop-b|ready=1" in p for p in u["players"]), "ready")
        a.wait_ui(lambda u: any("|QA coop-b|ready=1" in p for p in u["players"]), 20, "b ready")
        t = time.time()
        a.cursor("race_cursor", 2)   # Start co-op
        a.press("x", lambda u: u["race_state"] == 3, "co-op started")
        st = a.wait_request(r"/api/coop/start", "POST", 30, t)
        both(lambda c: c.into_play(), a, b)
        time.sleep(3)
        shots += [a.shot("coop_play"), b.shot("coop_play")]
        ok = st["status"] == 200
        for src, dst, loc in ((a, b, "KakarikoTavern"), (b, a, "ChickenHouse")):
            got, items, sent = coop_flag_reaches(src, dst, loc)
            notes.append("%s opens %s: sent as a check %s, on %s after %s, its save block changed at %s" % (
                src.name, loc, sent, dst.name, "%.1f s" % got if got is not None else "never (30 s)", " ".join(items) or "nothing"))
            ok = bool(ok and got is not None and sent and items)
        shots += [a.shot("coop_after"), b.shot("coop_after")]
        result(name, ok, "start %s; " % st["status"] + "; ".join(notes), shots)
    except Exception as e:
        shots += [a.shot("coop_error"), b.shot("coop_error")]
        result(name, False, "; ".join(notes + ["%s: %s" % (type(e).__name__, e)]), shots)
        traceback.print_exc()
    finally:
        a.stop(); b.stop()


# ---------------------------------------------------------------- weekly and monthly (slow)

SLOW = {"weekly": (5, 30, {"ganonCrystals": 2, "ganonsTowerCrystals": 2, "tourianBosses": 1}), "monthly": (4, 60, {})}


def check_slow(kind, offsets):
    row, minutes, rules = SLOW[kind]
    name = kind
    c = new_client(kind, "smz3", offsets)
    shots = []
    try:
        c.start()
        t = start_run(c, row)
        c.into_play()
        t_play = time.time()
        st = c.wait_request(r"/api/start$", "POST", 120, t)
        seed = reply_json(st).get("seed")
        settings = json.dumps(dict({"seed": str(seed)}, **rules), separators=(",", ":"))
        order = [i for r, i in logic_order(settings)][:15]
        last_at = minutes * 60 - 180
        step = (last_at - 60) / max(1, len(order) - 1)
        for k, idx in enumerate(order):
            while time.time() < t_play + 60 + k * step: time.sleep(2)
            w, s = c.mem()
            c.write_flag(idx, w, s)
            c.mem()
        while time.time() < t_play + minutes * 60 + 90: time.sleep(5)
        t1 = time.time()
        c.cmd("s %x 11" % SRAM_GAME)
        fin = c.wait_request(r"/api/finish$", "POST", 180, t1)
        body = json.loads(fin["body"])
        proof, _ = proof_of(body)
        verdict = local_verdict(settings, proof, body["timeMs"])
        time.sleep(8)
        shots.append(c.shot("%s_card" % kind))
        q = "/api/ladder?kind=%s" % kind
        board = api(q)
        listed = [r for r in board.get("runs", []) if r.get("player") == "QA " + kind]
        got = reply_json(fin)
        ok = fin["status"] == 200 and got.get("ok") and not got.get("held") and got.get("rank", 0) >= 1 and listed and not verdict["suspect"]
        result(name, ok, "seed %s, %d checks in logic, time %.0f s; smz3check %s; server %s %s; on %s: %s" % (
            seed, len(proof), body["timeMs"] / 1000, json.dumps(verdict), fin["status"], fin["reply"][:80], q,
            json.dumps(listed[0]) if listed else "missing"), shots)
    except Exception as e:
        shots.append(c.shot("%s_error" % kind))
        result(name, False, "%s: %s" % (type(e).__name__, e), shots)
        traceback.print_exc()
    finally:
        c.stop()


# ---------------------------------------------------------------- main

def rooms_made():
    """(kind, id, code) of every race and co-op room the clients made or joined (their logged answers)."""
    out = set()
    for c in CLIENTS:
        for e in c.requests(r"/api/(race|coop)/(create|join)$", "POST"):
            r = reply_json(e)
            if e["status"] == 200 and r.get("id"): out.add(("coop" if "/coop/" in e["url"] else "race", r["id"], r["code"]))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--only", default="daily,refused,race,coop,draft", help="checks to run, comma separated")
    ap.add_argument("--slow", action="store_true", help="also the weekly and monthly runs (30 and 60 minutes, side by side)")
    ap.add_argument("--daily-games", default="smz3,z3,sm")
    ap.add_argument("--keep", action="store_true", help="leave what the checks made on staging (no cleanup)")
    ap.add_argument("--cleanup-only", metavar="INSTALLS", help="only remove these installs (comma separated) and --rooms from staging")
    ap.add_argument("--rooms", default="", help="with --cleanup-only: kind:id:code,... (kind race or coop)")
    args = ap.parse_args()
    load_config()
    os.makedirs(OUT, exist_ok=True)
    tag = time.strftime("%Y%m%d-%H%M%S")
    if args.cleanup_only is not None:
        rooms = [tuple(r.split(":")) for r in args.rooms.split(",") if r]
        for l in staging_cleanup([i for i in args.cleanup_only.split(",") if i], rooms, tag): log(l)
        return
    if not os.path.exists(SMZ3): sys.exit("build/pc/smz3 is missing: run ./build-pc.sh first")
    if "games" not in api("/api/games"): sys.exit("the staging server at %s does not answer" % CFG["url"])
    build_tools()
    offsets = symbol_offsets()
    only = set(args.only.split(",")) | ({"weekly", "monthly"} if args.slow else set())
    jobs = []
    for g in args.daily_games.split(","):
        if "daily" in only: jobs.append(threading.Thread(target=check_daily, args=(g, offsets)))
    for k, fn in (("refused", check_refused), ("race", check_race), ("coop", check_coop), ("draft", check_draft)):
        if k in only: jobs.append(threading.Thread(target=fn, args=(offsets,)))
    for k in ("weekly", "monthly"):
        if k in only: jobs.append(threading.Thread(target=check_slow, args=(k, offsets)))
    t0 = time.time()
    try:
        for j in jobs:
            j.start()
            time.sleep(4)   # the clients' first frames one after another
        for j in jobs: j.join()
    finally:
        for c in CLIENTS: c.stop()
        cleanup = []
        if CLIENTS and not args.keep:
            try: cleanup = staging_cleanup([c.install for c in CLIENTS], rooms_made(), tag)
            except Exception as e: cleanup = ["CLEANUP FAILED: %s" % e]
        elif args.keep:
            cleanup = ["--keep: left on staging: installs %s, rooms %s" % (" ".join(c.install for c in CLIENTS), sorted(rooms_made()))]
        for l in cleanup: log("cleanup:", l)
    lines = ["online modes against %s, %s, %d s" % (CFG["url"], time.strftime("%Y-%m-%d %H:%M"), time.time() - t0), ""]
    for r in RESULTS:
        lines.append("%s %s: %s" % ({True: "PASS", False: "FAIL", None: "SKIP"}[r["ok"]], r["check"], r["evidence"]))
        for s in r["shots"]: lines.append("    " + s)
    lines += ["", "staging cleanup:"] + ["    " + l for l in cleanup]
    open(REPORT, "w").write("\n".join(lines) + "\n")
    fails = [r for r in RESULTS if r["ok"] is False]
    print("%d passed, %d failed, %d skipped; %s" % (sum(r["ok"] is True for r in RESULTS), len(fails), sum(r["ok"] is None for r in RESULTS), REPORT))
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
