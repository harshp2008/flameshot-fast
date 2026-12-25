# TODO for Harsh

State on 25 December 2026. The first report (11 November) is in git history.

## Done since the first report

* First live run and live benchmark (11 November): the restore token is honoured
  on a fresh start; `flameshot gui` median 0.63 s against 8.29 s for stock
  v15.0.0, `screen -n 0 -e` 0.78 s against 6.70 s, 5 of 5 runs each. Numbers and
  caveats: [FINDINGS.md](FINDINGS.md) section 3.
* Published: releases `v15.0.0-fast1` and `v15.0.0-fast2`
  ([PUBLISHING.md](PUBLISHING.md)).

## Still to do (needs you, at the screen)

1. Look at a fast capture from each monitor: is the picture correct and current,
   also on the fractionally scaled virtual displays?
2. Watch the sharing indicator: does it vanish right after the capture?
3. Check the monitor choice by pointer (`screenCastPointerCommand`).
4. Fix or accept the problems in [ux-audit-2026-12-24.md](ux-audit-2026-12-24.md)
   (setup crashes on a new account; `--undo` drops later settings).
5. Make `screencast-capture` the default branch on GitHub, so the front page
   shows the fork.

## Housekeeping

* If a monitor was left out of the Share dialog the log says `No ScreenCast
  stream matches screen N ... will be asked again next time`; the next capture
  shows the dialog again, tick all monitors.
* To forget the permission: delete the `screenCastRestoreToken=` line in
  `flameshot.ini`, or revoke it in GNOME Settings -> Privacy -> Screen Sharing.

## Chance upstream accepts it

Low (an estimate of 10 to 20 % from November, lower for merging as-is): a
maintainer's stated view is that portal slowness belongs in the portal, other
capture adapters were dropped or never merged, the change is large, and it needs
libpipewire and a human click on first use. In its favour: opt-in, isolated,
real fallback tests, a measurable problem. Keeping it as a fork is the realistic
outcome. Draft for a discussion: [UPSTREAM_RFC_DRAFT.md](UPSTREAM_RFC_DRAFT.md).
