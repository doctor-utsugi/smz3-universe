#!/bin/sh
# Installed as /usr/local/sbin/smz3-maint-apply by tools/server-stage.sh, which also sets the one-shot timer that runs it
# when the maintenance window starts: the staged patch (/srv/smz3/app.next) goes over the app, the files it replaces
# are kept in backup-<date>-maint, and smz3 restarts. A server that does not answer afterwards gets the old files back:
# the apps retry a lost server by themselves, but give a run up after 5 minutes. Of data/ only maintenance.json goes,
# which ends the window.
set -eu
APP=/srv/smz3/app
NEXT=/srv/smz3/app.next
[ -d "$NEXT" ] || { echo "smz3-maint-apply: nothing staged"; exit 0; }
for f in "$NEXT"/*.js; do
    /usr/local/bin/node --check "$f" || { echo "smz3-maint-apply: $f does not parse, nothing changed"; rm -f "$APP/data/maintenance.json"; exit 1; }
done
# version is the server alone, the open rooms need Redis too
answers() {
    for _ in $(seq 20); do
        if curl -fsS -m 2 -o /dev/null http://127.0.0.1:3360/api/version && curl -fsS -m 2 -o /dev/null "http://127.0.0.1:3360/api/coop/open?game=z3" &&
            curl -fsS -m 2 -o /dev/null http://127.0.0.1:3360/api/race/open; then return 0; fi
        sleep 0.5
    done 2>/dev/null
    return 1
}
B="$APP/backup-$(date +%Y%m%d-%H%M)-maint"
install -d -o smz3 -g smz3 "$B"
for f in "$NEXT"/*; do
    n=$(basename "$f")
    if [ -e "$APP/$n" ]; then cp -a "$APP/$n" "$B/"; fi
done
# a Map Rando seed being built (15-30 s) dies with the server and the apps do not ask again: wait for a gap, 5 minutes at most
for _ in $(seq 300); do
    pgrep -u smz3 -x smz3-maprando >/dev/null || { sleep 2; pgrep -u smz3 -x smz3-maprando >/dev/null || break; }
    sleep 1
done
cp -a "$NEXT"/. "$APP"/
rm -rf "$NEXT"
systemctl restart smz3 || true
rm -f "$APP/data/maintenance.json"
if answers; then echo "smz3-maint-apply: patch in place, backup in $B"; exit 0; fi
cp -a "$B"/. "$APP"/
systemctl restart smz3
answers && echo "smz3-maint-apply: the new server did not answer, the old one is back" || echo "smz3-maint-apply: no server answers, look now"
exit 1
