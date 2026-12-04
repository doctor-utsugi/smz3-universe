# SMZ3 Universe: rules for agents

## Releases

Never release a version without asking the owner (Doctor Utsugi) first, every time. Pushing a `v*` tag makes CI publish a
GitHub release for every platform, and the owner decides when that happens. Committing and pushing to `main` is fine;
tagging, creating a GitHub release and bumping the version for a release need the owner's yes for that specific release.

Once the owner says yes, the release is every step of `docs/RELEASING.md`, in order, in the same turn: notes, tag, macOS
on Apple silicon, server, smz3.com, browser version, and the final check on the live site. It is not out until that check
passes; never report a release as done after only pushing the tag.

CI has no Apple silicon runner, so a release also needs `SMZ3-macos-arm64.tar.gz` (the site and the arm64 build's
updater ask for it). `tools/release-mac-arm64.sh <tag>` builds it on a Mac over SSH (`SMZ3_MAC_HOST`) and uploads it
with its `.sha256`. The owner's machine runs it by itself for the latest release when that file is missing; after a
release, check that it is there.

Every step of a release (notes, tag, Apple silicon build, server, smz3.com Changelog and Downloads, browser version,
checks) is in `docs/RELEASING.md`.

## Fixing a problem

A fix is not done when the case that was reported works. Before calling it fixed, look for every other place where the
same cause is at work: the other modes (normal, online, daily, draft, races, co-op), the other platforms (3DS, Android,
PC, PortMaster handhelds, the browser) and the other files that do the same thing. Fix each one, or name each one left
and why, in the same answer. Never ask for or prepare a release while you know of a case still there: a known remaining
case is said and dealt with before the release, never mentioned after it.
