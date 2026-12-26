#!/usr/bin/env bash
# Stages a server patch for the weekly maintenance window (Tuesday 07:00-09:00, Spain time), the only time the online
# server restarts, and only when a release changes it:
#   SMZ3_SERVER_HOST=user@server tools/server-stage.sh <tag or commit>
# It copies the tag's server/ladder to /srv/smz3/app.next, writes data/maintenance.json (the apps announce the window and
# new race and co-op rooms stop an hour before it) and sets a one-shot timer that puts the patch in place and restarts
# smz3 when the window starts (server/deploy/maint/smz3-maint-apply.sh). The window is the first Tuesday at least 24 h
# away; SMZ3_MAINT_START="YYYY-MM-DD HH:MM" (Spain time) picks another start, for staging. SMZ3_MAINT_QUIET=1 writes no
# maintenance.json: nothing is announced or refused.
set -euo pipefail
cd "$(dirname "$0")/.."
tag="${1:?usage: tools/server-stage.sh <tag or commit>}"
HOST="${SMZ3_SERVER_HOST:?set SMZ3_SERVER_HOST to the server (user@host)}"
git rev-parse -q --verify "$tag^{commit}" >/dev/null || { echo "no tag or commit $tag" >&2; exit 1; }
read -r start end when < <(SMZ3_MAINT_START="${SMZ3_MAINT_START:-}" python3 - <<'EOF'
import os
from datetime import datetime, timedelta
from zoneinfo import ZoneInfo
tz = ZoneInfo('Europe/Madrid')
now = datetime.now(tz)
if os.environ['SMZ3_MAINT_START']:
    d = datetime.strptime(os.environ['SMZ3_MAINT_START'], '%Y-%m-%d %H:%M').replace(tzinfo=tz)
else:
    d = (now + timedelta(hours=24)).replace(hour=7, minute=0, second=0, microsecond=0)
    if d < now + timedelta(hours=24): d += timedelta(days=1)
    while d.weekday() != 1: d += timedelta(days=1)
end = d + timedelta(hours=2)
print(int(d.timestamp() * 1000), int(end.timestamp() * 1000), d.astimezone(ZoneInfo('UTC')).strftime('%Y-%m-%d %H:%M:%S'))
EOF
)
git archive "$tag" server/ladder server/deploy/maint | ssh "$HOST" 'rm -rf ~/smz3-stage && mkdir ~/smz3-stage && tar -x -C ~/smz3-stage'
ssh "$HOST" "set -e
sudo install -m 0755 ~/smz3-stage/server/deploy/maint/smz3-maint-apply.sh /usr/local/sbin/smz3-maint-apply
sudo rm -rf /srv/smz3/app.next
sudo install -d -o smz3 -g smz3 /srv/smz3/app.next
sudo cp -a ~/smz3-stage/server/ladder/. /srv/smz3/app.next/
sudo sh -c 'rm -f /srv/smz3/app.next/test_*.js'   # the glob needs root: /srv/smz3 is closed to this user
sudo chown -R smz3:smz3 /srv/smz3/app.next
[ -n '${SMZ3_MAINT_QUIET:-}' ] || echo '{\"start\":$start,\"end\":$end,\"tag\":\"$tag\"}' | sudo -u smz3 tee /srv/smz3/app/data/maintenance.json >/dev/null
sudo systemctl stop smz3-maint-apply.timer 2>/dev/null || true
sudo systemctl reset-failed smz3-maint-apply.service smz3-maint-apply.timer 2>/dev/null || true
# unit files, not systemd-run: the timer has to outlive the unattended reboot
printf '[Unit]\nDescription=SMZ3 Universe: staged server patch\n[Service]\nType=oneshot\nExecStart=/usr/local/sbin/smz3-maint-apply\n' | sudo tee /etc/systemd/system/smz3-maint-apply.service >/dev/null
printf '[Unit]\nDescription=SMZ3 Universe: maintenance window\n[Timer]\nOnCalendar=%s UTC\nAccuracySec=1s\n[Install]\nWantedBy=timers.target\n' '$when' | sudo tee /etc/systemd/system/smz3-maint-apply.timer >/dev/null
sudo systemctl daemon-reload
sudo systemctl enable --quiet smz3-maint-apply.timer
sudo systemctl start smz3-maint-apply.timer
rm -rf ~/smz3-stage
systemctl list-timers smz3-maint-apply.timer --no-pager | head -2"
echo "$tag staged for the window starting $when UTC"
