#!/usr/bin/env python3
"""Stands in for curl on the PATH of a client run by tools/qa/online-modes.py: runs the real curl and appends the request
and its answer to $QA_NETLOG as one JSON line {t, method, url, body, status, reply}."""
import fcntl, json, os, subprocess, sys, time

args = sys.argv[1:]
body = sys.stdin.buffer.read() if "--data-binary" in args else b""
r = subprocess.run([os.environ.get("QA_REAL_CURL", "/usr/bin/curl")] + args, input=body, capture_output=True)
out = r.stdout
sys.stdout.buffer.write(out)
sys.stdout.flush()
log = os.environ.get("QA_NETLOG")
if log:
    text = out.decode("utf-8", "replace")
    reply, _, status = text.rpartition("\n")
    method = args[args.index("-X") + 1] if "-X" in args else "GET"
    entry = {"t": time.time(), "method": method, "url": args[-1], "body": body.decode("utf-8", "replace"),
             "status": int(status) if status.strip().isdigit() else -1, "reply": reply}
    with open(log, "a") as f:
        fcntl.flock(f, fcntl.LOCK_EX)
        f.write(json.dumps(entry) + "\n")
sys.exit(r.returncode)
