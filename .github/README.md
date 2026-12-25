# flameshot-fast

A fork of [Flameshot](https://github.com/flameshot-org/flameshot) v15.0.0 with:

* a much faster screen capture on multi-monitor GNOME/Wayland: an optional backend
  that grabs monitors through the **ScreenCast portal + PipeWire** instead of asking
  the Screenshot portal for a PNG of the whole desktop;
* `flameshot ocr`: copy the **text** in a selection instead of the image;
* `flameshot color`: a color picker with a magnifier and a history.

For everything else Flameshot does (tools, settings, command line, other
platforms) see [upstream's README](../README.md).

## Install

Ubuntu 24.04, amd64, GNOME on Wayland:

```bash
curl -fsSL https://raw.githubusercontent.com/harshp2008/flameshot-fast/screencast-capture/fast/packaging/install.sh | bash
```

It replaces the distribution's `flameshot` package. Details, the manual `.deb`
route, building from source and uninstalling: [fast/docs/INSTALL.md](../fast/docs/INSTALL.md).

## State (December 2026)

* Latest release: **15.0.0+fast2** (11 November 2026), a `.deb` with `SHA256SUMS` on the
  [releases page](https://github.com/harshp2008/flameshot-fast/releases).
* Measured on one laptop with three monitors (11 November, 5 runs each, median):
  `flameshot gui` 0.63 s against 8.29 s for stock v15.0.0. See
  [fast/docs/FINDINGS.md](../fast/docs/FINDINGS.md), which also lists what has not been checked.
* Known problems in setup and `--undo`: see [UX audit](#ux-audit-24-december-2026).
* Not proposed to upstream.

The fork's work is on the branch `screencast-capture`; `master` is a clean mirror of
upstream. Where its code lives: [fast/docs/ARCHITECTURE.md](../fast/docs/ARCHITECTURE.md).
All fork documents are in [fast/docs/](../fast/docs/).

## Why

On GNOME/Wayland the Screenshot portal renders the **whole stage** as one PNG at
the largest monitor scale, single threaded. With a laptop panel plus two virtual
displays (4320x1080 logical, 10800x2700 px) that is 29 MP and takes 9 to 25 s;
see [fast/docs/FINDINGS.md](../fast/docs/FINDINGS.md) for the numbers. The ScreenCast portal
hands out per-monitor frames; a remembered permission makes the handshake about
10 ms and the first frame about 0.1 to 0.2 s (measured with a standalone
script, see FINDINGS for what is and is not verified here).

## Build and use from source

1. Build (installs into `./dist`, nothing system wide):

   ```bash
   fast/scripts/build.sh
   ```

   Needs the usual Flameshot build deps plus `libpipewire-0.3-dev` (without it
   the backend is compiled out: `-DUSE_SCREENCAST=OFF` does the same on purpose).

2. Run the offline tests (no display, no portal, no sudo; private D-Bus bus and
   private PipeWire daemon in a temp dir):

   ```bash
   fast/scripts/test.sh
   ```

3. Turn the backend on. It is **off by default**. In `flameshot.ini` (section
   `[General]`, normally `~/.config/flameshot/flameshot.ini`):

   ```ini
   useScreenCastCapture=true
   screenCastEmbedCursor=false   ; optional, draw the pointer into the capture
   ```

   `screenCastRestoreToken` is written by Flameshot itself; do not edit it.
   To try it without touching your real config, point `XDG_CONFIG_HOME` at a
   temp directory.

4. One-time setup (needs you): a normal capture **never** opens the permission
   dialog; without a saved permission it logs a hint and uses the stock path.
   Grant it explicitly, from the same launcher you will normally use:

   ```bash
   FLAMESHOT_SCREENCAST_SETUP=1 flameshot gui
   ```

   In the GNOME dialog click **every** monitor so they are all selected (Share
   stays greyed until something is selected), keep "Remember this selection",
   press Share. Flameshot stores the returned restore token in its own config;
   later captures are silent. If you cancel, a warning is logged and the normal
   Screenshot portal is used (no re-prompt for 5 minutes). If a monitor is
   missing from the grant or the layout changes, the token is dropped and the
   fast path stays off until you run the setup command again.

5. Benchmark (stock vs patched, same harness):

   ```bash
   fast/scripts/bench.sh -b fast/out/stock/flameshot -l stock -n 5 -m gui,edit0,full
   fast/scripts/bench.sh -b dist/bin/flameshot -l patched -n 5 -m gui,edit0 \
       -c fast/out/cfg-patched -s useScreenCastCapture=true
   ```

## Skipping the monitor selector

On Wayland Qt cannot read the pointer, so v15 always shows the monitor selector.
With the fast backend you can pick the monitor under the pointer instead: set a
command that prints the pointer as `x, y` (logical global coordinates) and
leave the selector off (default):

```ini
screenCastPointerCommand=/home/you/.local/bin/spawn-at query pointer
screenCastShowMonitorSelector=false   ; true = always show the selector
```

If the command is empty, fails, or the point is on no monitor, the selector is
shown as before. Only the one monitor is grabbed in this mode (less data, a
shorter sharing indicator). The command runs via `/bin/sh -c` from your own
config file, like any shell command you configure.

## `flameshot ocr`

Same GUI as `flameshot gui` (same options), but **Ctrl+C / the copy button put
the recognized text on the clipboard instead of the image**; save, pin etc. work
as usual. Text comes from the `tesseract` command line tool
(`sudo apt install tesseract-ocr tesseract-ocr-eng`; language via the
`ocrLanguage` config key, e.g. `eng+deu`). Line and paragraph breaks are kept;
form feeds and surrounding blank lines are removed. A desktop notification
shows the first 300 characters (or "No text found"); it needs
`showDesktopNotification=true` (Settings -> General -> "Show desktop
notifications"), which also enables the "Capture saved to clipboard"
notification for image copies.

## `flameshot color` (color picker)

A Windows PowerToys-style color picker. It freezes the monitor under the
pointer, shows a **magnifier** with the pixel grid and a small card with the
color under the pointer (hex and a name such as "Sky blue"). Click or Enter
picks, Esc or right click cancels, the mouse wheel zooms. The color is copied
(`colorPickerFormat` in `flameshot.ini`: `hex` default, `rgb`, `hsl`, `hsv`) and
a **Color Picker window** opens with the history of picked colors, shades of the
color, and HEX / RGB / HSL / HSV rows with copy buttons ("Copied to clipboard").
Its Pick button starts again; right-click a history swatch to remove it. The
history is `~/.local/share/flameshot/color-history.json` (24 colors). Only the
monitor under the pointer is shown, as with `gui` (it uses the same fast capture).
`flameshot-fast-setup` binds it to Super+Shift+G.

## Extra shortcuts inside the capture window

| Key | Action |
|---|---|
| Ctrl+Shift+C | copy the **recognized text** of the selection (OCR) from any `gui` capture, then close |
| G | pick a color from the screenshot (Flameshot's own eyedropper); it now also copies the hex code (config key `copyGrabbedColor`, default `true`) and shows "#rrggbb copied" |

Both are listed in the help overlay and can be rebound in Settings -> Shortcuts
(`TYPE_COPY_TEXT`, `TYPE_GRAB_COLOR`).

## Developer install (user level, no sudo)

For working on the fork; to just use it, follow [Install](#install) above. This
is a second script also called `install.sh`, and it sets different shortcuts.

```bash
fast/scripts/install.sh --build --shortcuts
```

Installs into `~/.local/opt/flameshot-fast`, writes its own config there,
checks the dependencies (tesseract, spawn-at) and prints the one `apt` command
for anything missing. `--shortcuts` creates Shift+Super+F (gui) and
Shift+Super+O (ocr) test shortcuts and touches no other shortcut.

## The sharing indicator

GNOME shows its orange screen-sharing indicator while a ScreenCast session is
open. It cannot be hidden for one application (deliberate security feature;
only a global extension hiding it for every app could). Sessions are closed
right after the first frame is copied, but the indicator can appear in the
captured picture of the top bar.

## What is covered

| Command | Behaviour |
|---|---|
| `flameshot gui` (several monitors) | all monitors are grabbed from one portal session (parallel streams), then the usual monitor selector is shown from those images |
| `flameshot screen -n N -e`, single-monitor desktops | only that monitor is grabbed |
| `flameshot screen` (no `-e`), `gui` after selection | same code path as above |
| `flameshot full` | **unchanged** (needs the whole stage as one image) |
| anything that fails | warning on stderr + log, then the unmodified Screenshot portal path |

Wayland sessions only. X11, macOS and Windows never touch the new code.

## Sync with upstream

```bash
fast/scripts/rebase-upstream.sh            # newest vX.Y.Z tag, fetches first
fast/scripts/rebase-upstream.sh v15.1.0 --no-fetch
```

The script rebases in a temp worktree and either creates a new local branch
`screencast-capture-on-<tag>` (clean) or lists the conflicting files and
changes nothing. Then rebuild and rerun `fast/scripts/test.sh`.
`master` is only ever fast-forwarded from `upstream/master`; never commit to it.

## UX audit (24 December 2026)

[fast/docs/ux-audit-2026-12-24.md](../fast/docs/ux-audit-2026-12-24.md) reviews the installer, setup and command line. Until
they are fixed: setup stops with a `SyntaxError` on an account that has no custom shortcuts yet, and
`flameshot-fast-setup --undo` restores the whole old `flameshot.ini`, dropping settings changed since.

## Known limits

* A fresh daemon must be granted the Share dialog once (needs a human).
* The remembered permission must include every monitor (hold Shift/Ctrl in the
  dialog); if a monitor is missing or its geometry changed, the token is dropped
  and the dialog comes back on the next capture (no back-off). Single-monitor
  captures (`screen -n N -e`) keep working while their monitor is in the grant.
* The pointer cannot be read on Wayland from Qt; the monitor selector keeps
  highlighting Qt's idea of the current screen exactly as in stock v15
  (`captureActiveMonitor` still errors out on Wayland, unchanged).
* DMA-BUF buffers are deliberately not requested; compositors that only offer
  DMA-BUF would fall back to the stock path.
* Frames are used at the monitor's native resolution (device pixel ratio =
  frame width / logical width), so saved images can be a little larger than
  with the stock path on fractionally scaled monitors.
* No settings-dialog UI; config keys only.
