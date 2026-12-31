#!/usr/bin/env python3
"""Generates and boots a run of every mode and option the menus offer, with the PC build's own generator (`smz3 gen`).

For each game (SMZ3, A Link to the Past alone, Super Metroid alone, Map Rando) it makes the Cozy, Original and Custom runs,
the weekly's rules, the race presets, every value of every Custom option on its own and random mixes of them; each ROM must
generate, boot into play and keep running (tools/qa/qa_boot.c; an SMZ3 ROM also from A Link to the Past), and the presets
must give the same ROM twice for one seed. Needs ./build-pc.sh first and the two base ROMs.

Usage: tools/qa/all-modes.py [--quick] [--random N] [--seeds N] [--jobs N] [--games smz3,z3,sm,mr] [--keep] [--tour]
--tour then runs tools/qa/tour.py (pictures of fixed places checked against the original games, and the endings).
Writes build/qa/report.txt and build/qa/results.jsonl; exits 1 when a case failed."""
import argparse, concurrent.futures as cf, hashlib, json, os, random, re, shutil, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(ROOT, "build", "qa")
SMZ3 = os.path.join(ROOT, "build", "pc", "smz3")
CORE_INC = ["-Icore/ui", "-Icore/smgen", "-Icore/gen", "-Icore", "-Ifrontends/pc"]


def build_tools():
    objs = sorted(os.path.join("build/pc/o", f) for f in os.listdir(os.path.join(ROOT, "build/pc/o"))
                  if f.endswith(".o") and not re.match(r"(pc_|font_data|logo_data|map_data|music_data|padart_data)", f))
    for name, extra in (("qa_boot", ["build/pc/o/pc_emu.o"]), ("qa_opts", [])):
        cmd = ["g++", "-w", "-O1"] + CORE_INC + ["-x", "c", "tools/qa/%s.c" % name, "-x", "none"] + extra + objs + \
              ["build/pc/libsnes9x.a", "build/pc/libmbed.a", "-lm", "-lz", "-lpthread", "-o", os.path.join(OUT, name)]
        subprocess.check_call(cmd, cwd=ROOT)


def options(game):
    lines = subprocess.check_output([os.path.join(OUT, "qa_opts"), game], text=True).splitlines()
    opts, ladder = [], []
    for l in lines:
        f = l.split("\t")
        if f[0] == "@ladder": ladder.append((f[1], f[2]))
        else: opts.append((f[0], int(f[1]), int(f[2]), int(f[3]), int(f[4])))
    return opts, ladder


def ui_presets():
    """The weekly rules and SMZ3's built-in presets, as smz3_ui.c writes them."""
    src = open(os.path.join(ROOT, "core/ui/smz3_ui.c")).read()
    weekly = {g: re.search(r'static const UiPreset %s = \{"[^"]*", "[^"]*", "([^"]*)"\};' % n, src).group(1)
              for g, n in (("smz3", "WEEKLY"), ("sm", "SM_WEEKLY"), ("z3", "Z3_WEEKLY"))}
    block = re.search(r"static const UiPreset BUILTIN\[\] = \{(.*?)\n\};", src, re.S).group(1)
    builtin = re.findall(r'\{"([^"]*)", "[^"]*", "([^"]*)"\}', block)
    return weekly, builtin


def values(kind, lo, hi, de):
    if hi - lo <= 8: return list(range(lo, hi + 1))
    return sorted({lo, hi, de, (lo + hi) // 2})


def cases(args):
    weekly, builtin = ui_presets()
    rnd = random.Random(args.rng)
    out = []
    for game in args.games:
        gen_game = "sm" if game == "mr" else game
        opts, ladder = options(game)
        base = ["SmGenerator=1"] if game == "mr" else []
        seeds = [rnd.randint(1, 2**31 - 2) for _ in range(args.seeds)]
        def add(name, preset, sets, det=False, n_seeds=None):
            for s in seeds[:n_seeds or len(seeds)]:
                out.append({"game": game, "gen": gen_game, "name": name, "preset": preset, "set": base + sets, "seed": s, "det": det})
        if game != "mr":
            for p in ("cozy", "original", "custom"): add(p, p, [], det=True)
            add("weekly", "original", [x for x in weekly[game].split(",") if x])
        else:
            add("map rando", "custom", [], det=True)
        if game == "smz3":
            for name, spec in builtin: add("preset " + name, "custom", spec.split(","))
        for key, spec in ladder:
            if game == "mr" or not spec.startswith("SmGenerator"): add("ladder " + key, "original", spec.split(","))
        if not args.quick:
            for key, kind, lo, hi, de in opts:
                if key == "SmGenerator": continue
                for v in values(kind, lo, hi, de):
                    if v == de: continue
                    add("%s=%d" % (key, v), "custom", ["%s=%d" % (key, v)], n_seeds=1)
                    out[-1]["sweep"] = key
        sweep = [o for o in opts if o[0] != "SmGenerator"]
        for k in range(args.random if game != "mr" else max(1, args.random // 5)):
            pick = rnd.sample(sweep, min(len(sweep), rnd.randint(2, 8)))
            sets = ["%s=%d" % (key, rnd.choice(values(kind, lo, hi, de))) for key, kind, lo, hi, de in pick]
            out.append({"game": game, "gen": gen_game, "name": "random %d" % k, "preset": "custom", "set": base + sets,
                        "seed": rnd.randint(1, 2**31 - 2), "det": False})
    return out


def gen(c, path, env):
    cmd = [SMZ3, "gen", "--out", path, "--game", c["gen"], "--preset", c["preset"], "--seed", str(c["seed"])]
    for s in c["set"]: cmd += ["--set", s]
    t = time.time()
    try:
        r = subprocess.run(cmd, env=env, capture_output=True, text=True, timeout=900)
    except subprocess.TimeoutExpired:
        return "generation timed out", time.time() - t
    if r.returncode or not os.path.exists(path):
        return (r.stderr.strip() or r.stdout.strip() or "rc %d" % r.returncode).splitlines()[-1], time.time() - t
    return None, time.time() - t


# read by the hosts from the run's settings, not written into the ROM
HOST_SIDE = {"MapMode", "Rewind", "SaveStates", "ScreenFilter", "ScreenShape", "ShowFixedKeys", "ShowReachable", "HelpMode", "HelpCount"}
# only matter with another option on (the Tourian door is a Metroid keysanity door)
NEEDS_OTHER = {"TourianBossDoor"}


def changes(r, seed, env):
    """Whether the case's option gives another ROM than Custom alone for this seed."""
    a, b = os.path.join(OUT, "roms", "chk%d_a.sfc" % r["id"]), os.path.join(OUT, "roms", "chk%d_b.sfc" % r["id"])
    plain = dict(r, set=[x for x in r["set"] if x not in r["set"][-1:]], seed=seed)
    gen(plain, a, env)
    gen(dict(r, seed=seed), b, env)
    diff = not (os.path.exists(a) and os.path.exists(b)) or open(a, "rb").read() != open(b, "rb").read()
    for f in (a, b):
        if os.path.exists(f): os.remove(f)
    return diff


def run_case(i, c, env, keep):
    rom = os.path.join(OUT, "roms", "%05d.sfc" % i)
    res = dict(c, id=i, ok=False)
    err, secs = gen(c, rom, env)
    res["gen_s"] = round(secs, 1)
    if err:
        res["why"] = "gen: " + err
        return res
    boots = [[c["gen"]]] + ([["smz3", "z3start"]] if c["gen"] == "smz3" else [])
    for b in boots:
        r = subprocess.run([os.path.join(OUT, "qa_boot"), rom] + b, capture_output=True, text=True, timeout=300)
        line = (r.stdout.strip().splitlines() or ["no output"])[-1]
        if r.returncode:
            res["why"] = "boot %s: %s" % (" ".join(b), line)
            return res
    if c["det"]:
        again = rom + ".2"
        err, _ = gen(c, again, env)
        same = not err and open(rom, "rb").read() == open(again, "rb").read()
        os.remove(again) if os.path.exists(again) else None
        if not same:
            res["why"] = "not deterministic: " + (err or "the same seed gave another ROM")
            return res
    res["ok"] = True
    res["sha1"] = hashlib.sha1(open(rom, "rb").read()).hexdigest()
    if not keep: os.remove(rom)
    return res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--quick", action="store_true", help="presets only, no per-option sweep")
    ap.add_argument("--random", type=int, default=20, help="random option mixes per game")
    ap.add_argument("--seeds", type=int, default=2, help="seeds per preset")
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 1))
    ap.add_argument("--games", default="smz3,z3,sm,mr")
    ap.add_argument("--rng", type=int, default=1)
    ap.add_argument("--keep", action="store_true", help="keep the ROMs that passed too")
    ap.add_argument("--tour", action="store_true", help="then the graphics tour and endings (tools/qa/tour.py)")
    args = ap.parse_args()
    args.games = args.games.split(",")
    if not os.path.exists(SMZ3): sys.exit("build/pc/smz3 is missing: run ./build-pc.sh first")
    os.makedirs(os.path.join(OUT, "roms"), exist_ok=True)
    build_tools()
    # a data folder of its own, so the player's runs and settings are never touched
    env = dict(os.environ, XDG_DATA_HOME=os.path.join(OUT, "xdg"), SDL_AUDIODRIVER="dummy")
    base = os.environ.get("SMZ3_BASE", os.path.expanduser("~/.local/share/smz3/base"))
    subprocess.check_call([SMZ3, "config", "--sm", os.path.join(base, "supermetroid.sfc"), "--z3", os.path.join(base, "alttp.sfc")],
                          env=env, stdout=subprocess.DEVNULL)
    todo = cases(args)
    print("%d cases, %d jobs" % (len(todo), args.jobs), flush=True)
    results, t0 = [], time.time()
    with cf.ThreadPoolExecutor(args.jobs) as ex:
        futs = {ex.submit(run_case, i, c, env, args.keep): i for i, c in enumerate(todo)}
        for n, f in enumerate(cf.as_completed(futs), 1):
            r = f.result()
            results.append(r)
            if not r["ok"]: print("FAIL %-5s %-32s seed %-10d %s" % (r["game"], r["name"][:32], r["seed"], r["why"]), flush=True)
            if n % 50 == 0: print("  %d/%d done, %ds" % (n, len(todo), time.time() - t0), flush=True)
    results.sort(key=lambda r: r["id"])
    with open(os.path.join(OUT, "results.jsonl"), "w") as f:
        for r in results: f.write(json.dumps(r) + "\n")
    lines = ["%-5s %5d cases %5d failed" % (g, sum(r["game"] == g for r in results), sum(r["game"] == g and not r["ok"] for r in results))
             for g in args.games]
    fails = [r for r in results if not r["ok"]]
    # an option value that never changes the ROM over 15 seeds was dropped somewhere (as Quick morph's patch once was);
    # the options the host reads from the run's settings instead of the ROM are left out
    base = {(r["game"], r["seed"]): r.get("sha1") for r in results if r["name"] in ("custom", "map rando")}
    suspects = [r for r in results if r.get("sweep") and r["sweep"] not in HOST_SIDE | NEEDS_OTHER and r.get("sha1")
                and r["sha1"] == base.get((r["game"], r["seed"]))]
    never = []
    for r in suspects:
        if not any(changes(r, r["seed"] + k, env) for k in range(1, 15)): never.append("%s %s" % (r["game"], r["name"]))
    lines_same = ["NO EFFECT on the ROM over 15 seeds: " + ", ".join(never)] if never else []
    lines += [""] + lines_same + ["FAIL %s | %s | seed %d | --preset %s %s | %s" % (r["game"], r["name"], r["seed"], r["preset"],
                     " ".join("--set " + s for s in r["set"]), r["why"]) for r in fails]
    open(os.path.join(OUT, "report.txt"), "w").write("\n".join(lines) + "\n")
    print("\n".join(lines[:len(args.games)]))
    print("%d failed of %d in %ds; build/qa/report.txt" % (len(fails), len(results), time.time() - t0))
    tour = 0
    if args.tour:
        tour = subprocess.call([sys.executable, os.path.join(ROOT, "tools/qa/tour.py"), "--games", ",".join(args.games),
                                "--seeds", str(args.seeds), "--jobs", str(min(4, args.jobs))])
    sys.exit(1 if fails or tour else 0)


if __name__ == "__main__":
    main()
