# Releasing a version

Only with the owner's yes for that version (CLAUDE.md). The steps, in order:

1. Release notes. Copy what `docs/release-notes/unreleased.md` lists into `docs/release-notes/<tag>.md` (the tag
   with its `v`, for example `v0.17.1.md`), grouped under `###` headings, and start `unreleased.md` again with its first
   line naming the new tag. CI puts that file at the top of the GitHub release, and the site's Changelog shows it.
2. Tag. Commit and push to `main`, then `git tag -a <tag> -m "SMZ3 Universe <tag>"` and push the tag. CI
   (`.github/workflows/pc.yml`) builds every platform and publishes the GitHub release. `tools/prepare_assets.py` stops
   the build if the map tables are missing or short.
3. macOS on Apple silicon. CI cannot build it: `tools/release-mac-arm64.sh <tag>` builds
   `SMZ3-macos-arm64.tar.gz` on a Mac and uploads it with its `.sha256`. Check the release has it.
4. Server. If the release makes an older app build another game from the same settings, or changes the co-op messages,
   add its tag to `server/ladder/versions.js`; otherwise older apps keep playing with it. If anything under `core/gen`, `core/smgen`, `core/z3gen` or `server/ladder/smz3daily*.c` changed since
   the last release, rebuild `smz3daily` (also installed as `smz3draft`) from the tag with
   `server/ladder/build-daily.sh` on the server, and check it gives the same daily and Draft seeds as the old one for
   a few windows before installing it. If the proof rules changed, rebuild `smz3check` with
   `server/ladder/build-check.sh` the same way. Never restart the `smz3` service at release time, only in the window
   below: the apps carry a run over a short restart, but give it up after 5 minutes without the server. A release that
   changes nothing under `server/` needs none (`/api/version` reports the new tag within 15 minutes). One that does is
   staged for the weekly maintenance window, Tuesday 07:00-09:00 Spain time, with `SMZ3_SERVER_HOST=user@server
   tools/server-stage.sh <tag>`: the apps and smz3.com announce the window from a day before, new race and co-op rooms
   stop an hour before it (joining one never does), and a timer puts the patch in place and restarts `smz3` when it
   starts; a server that does not answer within about 10 seconds gets its old files back (`journalctl -u
   smz3-maint-apply` says which). `SMZ3_MAINT_QUIET=1` announces and refuses nothing. A rebuilt `smz3daily` or
   `smz3check` goes into `/srv/smz3/app.next` after staging, so it lands with it.
5. smz3.com. `frontends/site/deploy.sh` (with `SMZ3_SITE_HOST`) puts the site up and writes `changelog.json` from
   every tagged version's notes, so the changelog at the end of Downloads gets the new version. It also writes the
   Credits panel from `assets/credits.json`, the list the app's Credits screen is generated from (`tools/gen_credits.py`;
   CI's `tools/prepare_assets.py` stops a build whose generated credits are stale), so both name the same people. Downloads relabel themselves: the page
   reads the tag from `/api/version` and points each button at that release's file, hiding a button whose file the
   release does not have.
6. Browser version. `frontends/web/build.sh` from the tag, then `tools/web-deploy.sh` (with `SMZ3_WEB_HOST`). `smz3.wasm`
   has no version in its URL, so purge `/play/`, `/play/index.html` and `/play/smz3.wasm` on Cloudflare afterwards.
7. Check. On smz3.com: Downloads shows the new version and every button links a file of that release (the Apple
   silicon one once step 3 is done); `/changelog` shows the new version first; `/play/` reports the new version (`curl -s --compressed https://smz3.com/play/smz3.wasm | strings | grep v0.`). On a
   device, the in-app update offers the new version.
