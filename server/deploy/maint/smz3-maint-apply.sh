#!/bin/sh
# Installed as /usr/local/sbin/smz3-maint-apply by tools/server-stage.sh, which also sets the one-shot timer that runs it
# when the maintenance window starts: the staged patch (/srv/smz3/app.next) goes over the app, the files it replaces
# are kept in backup-<date>-maint, and smz3 restarts. data/ is never touched.
set -eu
APP=/srv/smz3/app
NEXT=/srv/smz3/app.next
[ -d "$NEXT" ] || { echo "smz3-maint-apply: nothing staged"; exit 0; }
B="$APP/backup-$(date +%Y%m%d-%H%M)-maint"
install -d -o smz3 -g smz3 "$B"
for f in "$NEXT"/*; do
    n=$(basename "$f")
    if [ -e "$APP/$n" ]; then cp -a "$APP/$n" "$B/"; fi
done
cp -a "$NEXT"/. "$APP"/
rm -rf "$NEXT"
systemctl restart smz3
echo "smz3-maint-apply: patch in place, backup in $B"
