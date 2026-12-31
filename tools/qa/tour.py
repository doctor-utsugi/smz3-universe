#!/usr/bin/env python3
"""Graphics tour and completion check of every game and preset, on the PC build's emulator (tools/qa/qa_tour.c).

For each ROM of the matrix (SMZ3, A Link to the Past alone, Super Metroid alone: Cozy, Original, Custom and Custom with
every Redux, Quick morph and Light/dark option on; Map Rando; the ALttP Custom ROM with the co-op hooks) it boots the
game, loads a fixed list of places by setting the game's own state (Super Metroid door transitions; ALttP entrances,
cave and dungeon exits, bombed entrances; SMZ3's portals both ways), saves a picture of each, and drives the endings
(Mother Brain's last phase, the escape and the ship; Ganon and the Triforce; in SMZ3 both orders, where the run must
end only after the second game).

Corruption check: each place is also drawn with background layer 1 alone and layer 2 alone (no sprites, so Samus,
Link, enemies and the seed's items do not count) and each layer is compared with the same place of the original game
(base ROMs; Map Rando, which redraws rooms on purpose, is only checked for reaching, blank and frozen screens). The
comparison is of shapes, not colours: the edge maps (where a pixel differs from its neighbour) so palette cycles do
not count, after moving the reference by the offset that matches best (the camera can stop some pixels apart after a
door, and the layers scroll apart). An 8x8 cell differs when a quarter of its edge pixels differ; a place is flagged
when more than FLAG_SHARE of its cells differ in either layer. Differences checked by eye and explained are listed in
EXPECTED and reported but not counted. A bombed entrance must hold the game's door tiles ($0DAE $0DAF) in the map16
tilemap whether or not it is on screen; the co-op hooks are run as built and as they were before 81096cd (issue #4),
which must be caught. Also flagged: a place not reached, a blank screen, a frame counter that stopped.

Usage: tools/qa/tour.py [--seeds N] [--jobs N<=4] [--games smz3,z3,sm,mr] [--no-endings] [--keep] [--compare-only]
Writes build/qa/tour/report.txt, results.json and per ROM build/qa/tour/<rom>/ (pictures, sheet.png); exits 1 on a
FAIL. Needs build/pc (./build-pc.sh) and the two base ROMs."""
import argparse, concurrent.futures as cf, json, os, random, re, shutil, subprocess, sys, time
import numpy as np
from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(ROOT, "build", "qa", "tour")
SMZ3 = os.path.join(ROOT, "build", "pc", "smz3")
TOOL = os.path.join(OUT, "qa_tour")
BASE = os.environ.get("SMZ3_BASE", os.path.expanduser("~/.local/share/smz3/base"))
CELL_DIFF = 0.25    # an 8x8 cell counts as changed when a quarter of its edge pixels differ
SHIFT = 48          # how far the camera may have stopped from the reference's, in pixels
FLAG_SHARE = 0.10   # share of changed cells that flags a place
MIN_FREE_GB = 12    # do not start another emulator below this much available memory

# Super Metroid rooms ($8F header addresses), every area, the bosses, Ceres
SM_PLACES = [
    ("sm_landing", "91F8"), ("sm_parlor", "92FD"), ("sm_moat", "95FF"), ("sm_bomb_torizo", "9804"),
    ("sm_green_shaft", "9AD9"), ("sm_big_pink", "9D19"), ("sm_spore_spawn", "9DC7"), ("sm_red_tower", "A253"),
    ("sm_kraid", "A59F"), ("sm_business_center", "A7DE"), ("sm_crocomire", "A98D"), ("sm_bubble_mountain", "ACB3"),
    ("sm_golden_torizo", "B283"), ("sm_ridley", "B32E"), ("sm_ws_shaft", "CAF6"), ("sm_phantoon", "CD13"),
    ("sm_main_street", "CFC9"), ("sm_aqueduct", "D5A7"), ("sm_botwoon", "D95E"), ("sm_draygon", "DA60"),
    ("sm_tourian", "DAAE"), ("sm_mother_brain", "DD58"), ("sm_ceres_elevator", "DF45"), ("sm_ceres_ridley", "E0B5"),
]
# ALttP: entrances (ze), exits to the overworld (zx: dungeon rooms; caves with a kept position c0 = Lake Hylia's
# fortune teller, c1 = the Misery Mire fairy); b = bombable entrances bombed, l = bombed while Link stands there
Z3_PLACES = [
    ("z3_sanctuary", "ze", "02"), ("z3_castle", "ze", "04"), ("z3_eastern", "ze", "08"), ("z3_desert", "ze", "09"),
    ("z3_hera", "ze", "33"), ("z3_aga_tower", "ze", "24"), ("z3_pod", "ze", "26"), ("z3_swamp", "ze", "25"),
    ("z3_skull", "ze", "28"), ("z3_thieves", "ze", "34"), ("z3_ice", "ze", "2D"), ("z3_mire", "ze", "27"),
    ("z3_turtle", "ze", "35"), ("z3_gt", "ze", "37"), ("z3_ganon", "ze", "7B"),
    ("z3_dark_oldman", "ze", "06"), ("z3_dark_oldman2", "ze", "07"), ("z3_dark_oldman_lamp", "ze", "06:L"),
    ("z3_mini_moldorm_cave", "ze", "6C"),
    ("ow_kakariko", "zx", "F2"), ("ow_kakariko_bombed", "zx", "F2:b"), ("ow_kakariko_bombed_live", "zx", "F2:l"),
    ("ow_lake_bombed", "zx", "123:c0b"), ("ow_lake_bombed_live", "zx", "123:c0l"), ("ow_castle", "zx", "61"),
    ("ow_eastern", "zx", "C9"), ("ow_death_mountain", "zx", "77"), ("ow_desert", "zx", "84"),
    ("dw_pod", "zx", "4A"), ("dw_mire", "zx", "98"), ("dw_skull_woods", "zx", "56"), ("dw_outcasts", "zx", "DB"),
    ("dw_ice", "zx", "0E"), ("dw_swamp", "zx", "28"), ("dw_mire_fairy", "zx", "123:c1"),
]
COOP_PLACES = [p for p in Z3_PLACES if p[0].startswith("ow_")]

# Differences from the original game that are not corruption, checked by eye on the pictures. Key: (ROM kind, place);
# kind "*" is any generated ROM, "FD" any ROM with Fast doors on, "LD" any ROM with Light/dark rooms on (Cozy and the options ROMs of SMZ3 and ALttP).
EXPECTED = {
    ("*", "sm_ceres_elevator"): "Ceres is skipped by the randomizers (the run starts on Zebes); a door into it from Zebes "
                                "shows another background, and no run can get there",
    ("*", "sm_ceres_ridley"): "as sm_ceres_elevator",
    ("*", "sm_ridley"): "Lower Norfair's heat palette cycle: the same tiles in another phase of the cycle",
    ("*", "sm_draygon"): "the seed's doors and items on the room's right wall",
    ("smz3", "sm_bubble_mountain"): "background layer 2 only: Norfair's palette cycle in another phase (the bubbles' inner "
                                    "colour); same tiles by eye",
    ("smz3", "sm_golden_torizo"): "background layer 2 only: the heat palette cycle; same tiles by eye",
    ("smz3", "sm_green_shaft"): "background layer 2 only: the parallax layer stops at another offset; same room by eye",
    ("FD", "sm_green_shaft"): "Fast doors on: as SMZ3's (which has fast doors), layer 2 stops at another offset",
    ("LD", "z3_dark_oldman"): "Light/dark rooms on: the dark room is drawn lit, as the option means",
    ("LD", "z3_dark_oldman2"): "Light/dark rooms on: the dark room is drawn lit",
    ("LD", "z3_dark_oldman_lamp"): "Light/dark rooms on: lit without the lamp's cone",
}
# Map Rando changes rooms, area palettes and doors on purpose, so its places are not compared with the original game:
# they must be reached, not blank, not frozen, and are left to the eye (sheet.png).
NO_BASE_COMPARE = {"mr"}


def steps(kind):
    sm = ["sm:%s:%s" % p for p in SM_PLACES]
    z3 = ["%s:%s:%s" % (k, n, a) for n, k, a in Z3_PLACES]
    if kind == "mr": return [x for x in sm if "ceres" not in x]   # Map Rando drops Ceres (its door from Zebes crashes)
    if kind in ("sm", "basesm"): return sm
    if kind in ("z3", "basez3"): return z3
    if kind.startswith("z3coop"): return ["%s:%s:%s" % (k, n, a) for n, k, a in COOP_PLACES]
    # SMZ3: Super Metroid first (the run starts there), through the portal, ALttP, back, and one room after
    return sm + ["tozelda:x_to_zelda"] + z3 + ["tometroid:x_to_metroid", "sm:sm_after_cross:A59F"]


def endings(kind):
    if kind in ("sm", "mr"): return [["endsm:end_sm"]]
    if kind == "z3": return [["endz3:end_z3"]]
    if kind == "smz3": return [["endsm:end1_sm", "tozelda:x_to_zelda", "endz3:end2_z3"],
                               ["tozelda:x_to_zelda", "endz3:end1_z3", "tometroid:x_to_metroid", "endsm:end2_sm"]]
    return []


def build_tool():
    objs = sorted(os.path.join("build/pc/o", f) for f in os.listdir(os.path.join(ROOT, "build/pc/o"))
                  if f.endswith(".o") and not re.match(r"(pc_|font_data|logo_data|map_data|music_data|padart_data)", f))
    cmd = ["g++", "-w", "-O1", "-Icore/ui", "-Icore/smgen", "-Icore/gen", "-Icore/z3gen", "-Icore", "-Ifrontends/pc",
           "-Ivendor/snes9x_libretro/libretro", "-x", "c", "tools/qa/qa_tour.c", "-x", "none"] + objs + \
          ["build/pc/libsnes9x.a", "build/pc/libmbed.a", "-lm", "-lz", "-lpthread", "-o", TOOL]
    subprocess.check_call(cmd, cwd=ROOT)


def free_gb():
    for l in open("/proc/meminfo"):
        if l.startswith("MemAvailable:"): return int(l.split()[1]) / 1048576
    return 99


def run(cmd, timeout):
    while free_gb() < MIN_FREE_GB: time.sleep(5)
    try:
        r = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
        return r.returncode, r.stdout + r.stderr
    except subprocess.TimeoutExpired:
        return -1, "timed out after %ds" % timeout


def matrix(args):
    rnd = random.Random(args.rng)
    roms = []
    opts = {"smz3": ["ScrewFrozen=1", "PbReveal=1", "RedDoors=1", "RefillStations=1", "FluteCancel=1", "MothulaSword=1", "QuickMorph=1", "LightDarkRooms=1"],
            "z3": ["FluteCancel=1", "MothulaSword=1", "LightDarkRooms=1"], "sm": ["QuickMorph=1", "ScrewFrozen=1", "PbReveal=1", "RedDoors=1", "RefillStations=1", "FastDoors=1"]}
    for game in args.games:
        for s in [rnd.randint(1, 2**31 - 2) for _ in range(args.seeds)]:
            if game == "mr":
                roms.append(dict(id="mr-custom-%d" % s, game="sm", kind="mr", preset="custom", set=["SmGenerator=1"], seed=s))
                continue
            for p in ("cozy", "original", "custom"):
                roms.append(dict(id="%s-%s-%d" % (game, p, s), game=game, kind=game, preset=p, set=[], seed=s))
            roms.append(dict(id="%s-options-%d" % (game, s), game=game, kind=game, preset="custom", set=opts[game], seed=s,
                             plain="%s-custom-%d" % (game, s)))
            if game in ("sm", "z3"):   # Custom's Original spots: each item where the original game has it
                roms.append(dict(id="%s-vanilla-%d" % (game, s), game=game, kind=game, preset="custom",
                                 set=["SmPlacement=2" if game == "sm" else "Z3Placement=2"], seed=s))
            if game == "z3":
                for k in ("z3coop", "z3coopold"):
                    roms.append(dict(id="%s-%d" % (k, s), game="z3", kind=k, preset="custom", set=[], seed=s, same="z3-custom-%d" % s))
    return roms


def gen(rom, env):
    path = os.path.join(OUT, "roms", rom["id"] + ".sfc")
    if rom.get("same"): return os.path.join(OUT, "roms", rom["same"] + ".sfc"), None
    cmd = [SMZ3, "gen", "--out", path, "--game", rom["game"], "--preset", rom["preset"], "--seed", str(rom["seed"])]
    for x in rom["set"]: cmd += ["--set", x]
    r = subprocess.run(cmd, env=env, capture_output=True, text=True, timeout=900)
    return path, None if not r.returncode and os.path.exists(path) else (r.stderr or r.stdout).strip()[-200:]


def tour(rom_path, kind, out, places, timeout=1800):
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out, exist_ok=True)
    t = time.time()
    rc, log = run([TOOL, rom_path, kind, out] + places, timeout)
    rows = []
    tsv = os.path.join(out, "tour.tsv")
    if os.path.exists(tsv):
        for l in open(tsv):
            f = l.rstrip("\n").split("\t")
            rows.append(dict(name=f[0], ok=f[1] == "ok", why=f[2], info=f[6] if len(f) > 6 else ""))
    return rows, rc, log, time.time() - t


def edges(a):
    """1 where a pixel differs from its right or lower neighbour: the drawing's shapes, whatever its colours"""
    e = np.zeros(a.shape, bool)
    e[:, :-1] |= a[:, :-1] != a[:, 1:]
    e[:-1, :] |= a[:-1, :] != a[1:, :]
    return e


def mismatch(ea, eb, dx, dy):
    h, w = ea.shape
    sa = ea[max(0, dy):h + min(0, dy), max(0, dx):w + min(0, dx)]
    sb = eb[max(0, -dy):h + min(0, -dy), max(0, -dx):w + min(0, -dx)]
    return np.count_nonzero(sa != sb) / sa.size if sa.size else 1.0


def diff_share(a_path, b_path, hud, diff_png=None):
    """Share of 8x8 cells whose shapes differ from the reference. The edge maps are compared, so palette cycles (lava,
    acid, Norfair's heat, which run with the frame counter) and other colour-only changes do not count, and the
    reference is first moved by the offset (up to SHIFT pixels) that matches best, since the camera may stop a few
    pixels apart after a door; wrong tiles or a wrong tilemap still differ."""
    ia, ib = Image.open(a_path).convert("RGB"), Image.open(b_path).convert("RGB")
    if ia.size != ib.size: return 1.0
    a = np.asarray(ia.convert("L"), np.int16)[hud:]
    b = np.asarray(ib.convert("L"), np.int16)[hud:]
    ea, eb = edges(a), edges(b)
    h, w = ea.shape
    best = (mismatch(ea, eb, 0, 0), 0, 0)
    # candidate offsets: the peaks of the edge maps' cross-correlation (FFT), each checked by its mismatch
    corr = np.real(np.fft.ifft2(np.fft.fft2(ea.astype(np.float32)) * np.conj(np.fft.fft2(eb.astype(np.float32)))))
    for idx in np.argsort(corr, axis=None)[::-1][:12]:
        dy, dx = np.unravel_index(idx, corr.shape)
        dy, dx = (dy - h if dy > h // 2 else dy), (dx - w if dx > w // 2 else dx)
        if abs(dx) <= SHIFT and abs(dy) <= SHIFT:
            m = mismatch(ea, eb, dx, dy)
            if m < best[0]: best = (m, dx, dy)
    _, dx, dy = best
    d = np.zeros((h, w), bool)   # the cells outside the overlap count as equal
    d[max(0, dy):h + min(0, dy), max(0, dx):w + min(0, dx)] = \
        ea[max(0, dy):h + min(0, dy), max(0, dx):w + min(0, dx)] != eb[max(0, -dy):h + min(0, -dy), max(0, -dx):w + min(0, -dx)]
    ch, cw = h // 8, w // 8
    cells = d[:ch * 8, :cw * 8].reshape(ch, 8, cw, 8).mean(axis=(1, 3))
    bad = cells > CELL_DIFF
    share = float(bad.mean())
    if diff_png and share > FLAG_SHARE:
        im = ia.copy()
        dr = ImageDraw.Draw(im)
        for y, x in zip(*np.nonzero(bad)):
            dr.rectangle([x * 8, hud + y * 8, x * 8 + 7, hud + y * 8 + 7], outline=(255, 0, 0))
        im.save(diff_png)
    return share


def sheet(out, rows, flagged, path):
    names = [r["name"] for r in rows if os.path.exists(os.path.join(out, r["name"] + ".png"))]
    if not names: return
    cols, tw, th = 8, 192, 168 + 14
    im = Image.new("RGB", (cols * tw, ((len(names) + cols - 1) // cols) * th), (24, 24, 24))
    dr = ImageDraw.Draw(im)
    for i, n in enumerate(names):
        x, y = (i % cols) * tw, (i // cols) * th
        im.paste(Image.open(os.path.join(out, n + ".png")).convert("RGB").resize((192, 168)), (x, y + 14))
        bad = n in flagged
        dr.text((x + 2, y + 1), n[:30], fill=(255, 80, 80) if bad else (220, 220, 220))
        if bad: dr.rectangle([x, y + 14, x + tw - 1, y + th - 1], outline=(255, 0, 0), width=3)
    im.save(path)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--seeds", type=int, default=2)
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--games", default="smz3,z3,sm,mr")
    ap.add_argument("--rng", type=int, default=1)
    ap.add_argument("--no-endings", action="store_true")
    ap.add_argument("--keep", action="store_true", help="keep the ROMs and every picture without sprites")
    ap.add_argument("--compare-only", action="store_true", help="judge the pictures of the last --keep run again")
    args = ap.parse_args()
    args.games = args.games.split(",")
    args.jobs = max(1, min(4, args.jobs))   # the emulators and their pictures are memory hungry: at most 4 at once
    if not os.path.exists(SMZ3): sys.exit("build/pc/smz3 is missing: run ./build-pc.sh first")
    os.makedirs(os.path.join(OUT, "roms"), exist_ok=True)
    build_tool()
    env = dict(os.environ, XDG_DATA_HOME=os.path.join(OUT, "xdg"), SDL_AUDIODRIVER="dummy")
    subprocess.check_call([SMZ3, "config", "--sm", os.path.join(BASE, "supermetroid.sfc"), "--z3", os.path.join(BASE, "alttp.sfc")],
                          env=env, stdout=subprocess.DEVNULL)
    t0 = time.time()
    roms = matrix(args)
    for r in roms:
        if args.compare_only: r["path"], r["gen_error"] = os.path.join(OUT, "roms", r["id"] + ".sfc"), None
        elif not r.get("same"): r["path"], r["gen_error"] = gen(r, env)
    for r in roms:
        if r.get("same"): r["path"], r["gen_error"] = os.path.join(OUT, "roms", r["same"] + ".sfc"), None
    jobs = [("base-sm", os.path.join(BASE, "supermetroid.sfc"), "basesm", steps("basesm")),
            ("base-z3", os.path.join(BASE, "alttp.sfc"), "basez3", steps("basez3"))]
    for r in roms:
        if r["gen_error"]: continue
        jobs.append((r["id"], r["path"], r["kind"], steps(r["kind"])))
        if not args.no_endings:
            for i, e in enumerate(endings(r["kind"])):
                jobs.append(("%s.end%d" % (r["id"], i + 1), r["path"], r["kind"], e))
    print("%d ROMs, %d emulator runs, %d at once" % (len(roms), len(jobs), args.jobs), flush=True)
    res = {}
    if args.compare_only:
        for jid, path, kind, st in jobs:
            rows = []
            tsv = os.path.join(OUT, jid, "tour.tsv")
            for l in open(tsv) if os.path.exists(tsv) else []:
                f = l.rstrip("\n").split("\t")
                rows.append(dict(name=f[0], ok=f[1] == "ok", why=f[2], info=f[6] if len(f) > 6 else ""))
            res[jid] = (rows, 0, "", 0)
        jobs = []
    with cf.ThreadPoolExecutor(args.jobs) as ex:
        futs = {ex.submit(tour, path, kind, os.path.join(OUT, jid), st): jid for jid, path, kind, st in jobs}
        for f in cf.as_completed(futs):
            res[futs[f]] = f.result()
            rows, rc, log, secs = res[futs[f]]
            print("  %-34s %3d places %5.0fs%s" % (futs[f], len(rows), secs, "" if rc == 0 else "  exit %d: %s" % (rc, log.strip()[-160:])), flush=True)

    report, fails, results = [], 0, []
    for r in [dict(id="base-sm", kind="basesm"), dict(id="base-z3", kind="basez3")] + roms:
        if r.get("gen_error"):
            report.append("FAIL %s: generation: %s" % (r["id"], r["gen_error"])); fails += 1
            continue
        rows, rc, log, secs = res[r["id"]]
        out = os.path.join(OUT, r["id"])
        flagged, lines = {}, []
        want = [s.split(":")[1] for s in steps(r["kind"])]
        got = {x["name"]: x for x in rows}
        for n in want:
            x = got.get(n)
            if not x: flagged[n] = "not reached (the run stopped: %s)" % log.strip()[-120:]; continue
            if not x["ok"]: flagged[n] = x["why"]; continue
            m = re.search(r"bomb door map16 (\w+) (\w+)", x["info"])
            live = n.endswith("_live")
            if m and "bombed" in n and (not live or r["kind"].startswith("z3coop")) and (m.group(1), m.group(2)) != ("0DAE", "0DAF"):
                flagged[n] = "bombed entrance drawn with map16 %s %s, the game's door is 0DAE 0DAF" % m.groups()
                continue
            if r["kind"].startswith("base") or r["kind"] in NO_BASE_COMPARE or n.startswith("x_"): continue
            refdir = os.path.join(OUT, "base-sm" if n.startswith("sm_") else "base-z3")
            if not os.path.exists(os.path.join(refdir, n + ".l1.png")): continue
            # each background layer on its own: they scroll apart (parallax), so one offset cannot match both
            share = max(diff_share(os.path.join(out, "%s.l%d.png" % (n, l)), os.path.join(refdir, "%s.l%d.png" % (n, l)),
                                   32 if n.startswith("sm_") else 40, os.path.join(out, "%s.l%d.diff.png" % (n, l)))
                        for l in (1, 2))
            x["share"] = round(share, 3)
            if share > FLAG_SHARE:
                why = "%.0f%% of the cells differ from the original game" % (share * 100)
                ld = "LightDarkRooms=1" in r.get("set", []) or (r.get("preset") == "cozy" and r["kind"] in ("smz3", "z3"))
                fd = "FastDoors=1" in r.get("set", [])
                exp = (EXPECTED.get((r["kind"], n)) or EXPECTED.get(("*", n)) or (ld and EXPECTED.get(("LD", n)))
                       or (fd and EXPECTED.get(("FD", n))))
                if exp: lines.append("  expected %s: %s (%s)" % (n, why, exp))
                else: flagged[n] = why
        for n, why in flagged.items():
            shots = [os.path.join(out, n + x) for x in (".png", ".l1.diff.png", ".l2.diff.png") if os.path.exists(os.path.join(out, n + x))]
            lines.append("  FLAG %s: %s  %s" % (n, why, " ".join(shots)))
        sheet(out, [got[n] for n in want if n in got], flagged, os.path.join(out, "sheet.png"))
        if not args.keep and not args.compare_only and not r["kind"].startswith("base"):
            for n in want:
                for x in (".l1.png", ".l2.png"):
                    if n not in flagged and os.path.exists(os.path.join(out, n + x)): os.remove(os.path.join(out, n + x))
        if r["kind"] == "z3coopold":
            # the control: the co-op code as it was before 81096cd must be caught at every bombed entrance
            want_bad = [n for n in want if "bombed" in n]
            caught = all("map16 0DB4 0DB5" in flagged.get(n, "") for n in want_bad)
            lines = ["  control (co-op code before 81096cd, issue #4): %s" % ("caught at " + ", ".join(want_bad) if caught else "NOT caught")]
            gfx = "PASS" if caught else "FAIL"
            fails += not caught
            flagged = {n: w for n, w in flagged.items() if n not in want_bad}
        if r["kind"] != "z3coopold" or flagged:
            gfx = "FAIL" if flagged else "PASS"
            fails += bool(flagged)
        end = []
        for i, e in enumerate(endings(r["kind"]) if not args.no_endings else []):
            erows, erc, elog, _ = res["%s.end%d" % (r["id"], i + 1)]
            eg = {x["name"]: x for x in erows}
            names = [s.split(":")[1] for s in e if s.startswith("end")]
            ok = all(n in eg and eg[n]["ok"] for n in names)
            if r["kind"] == "smz3":   # the first game's ending must not end the run, the second must
                first, second = eg.get(names[0]), eg.get(names[-1])
                ok = ok and first and "fin_end=0" in first["why"] and "credits=0" in first["why"] \
                    and second and "fin_end=1" in second["why"] and "credits=1" in second["why"]
            end.append(("PASS" if ok else "FAIL") + " " + " | ".join("%s: %s" % (n, eg[n]["why"] if n in eg else "not reached") for n in names))
            fails += not ok
        report.append("%s %s graphics %s (%d places, %d flagged)%s" % (r["id"], "", gfx, len(rows), len(flagged),
                      "".join("\n  ending %s" % x for x in end)))
        report += lines
        results.append(dict(id=r["id"], kind=r["kind"], graphics=gfx, flagged=flagged, endings=end, sheet=os.path.join(out, "sheet.png"),
                            places={x["name"]: dict(ok=x["ok"], why=x["why"], info=x["info"], share=x.get("share")) for x in rows}))
    if not args.keep and not args.compare_only:
        for r in roms:
            if r.get("path") and os.path.exists(r["path"]) and not r.get("same"): os.remove(r["path"])
    head = "%d ROMs, %d failed checks, %ds; sheets: build/qa/tour/<rom>/sheet.png" % (len(roms), fails, time.time() - t0)
    open(os.path.join(OUT, "report.txt"), "w").write(head + "\n" + "\n".join(report) + "\n")
    json.dump(results, open(os.path.join(OUT, "results.json"), "w"), indent=1)
    print("\n".join(report))
    print(head)
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
