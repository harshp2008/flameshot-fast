# Where the fork's code lives

flameshot-fast is upstream Flameshot v15.0.0 plus a small set of additions. The
rule for layout: new behaviour goes in new files; upstream files get only the
few lines that connect it, so rebasing stays cheap.

## Source (`src/`)

| Path | What it is |
|---|---|
| `utils/screencastgrabber.{h,cpp}` | ScreenCast capture: the portal session steps, matching streams to monitors, frame conversion |
| `utils/screencastportal.{h,cpp}` | Its D-Bus side: request/response calls, session close, decoding the streams |
| `utils/screencastpipewire.{h,cpp}` | Its PipeWire side: the first frame of each monitor's stream |
| `utils/screengrabberscreencast.cpp` | The fork's members of `ScreenGrabber`: when to use ScreenCast, pointer monitor, restore tokens |
| `utils/ocr.{h,cpp}` | Text recognition with the `tesseract` program, and its notification |
| `utils/desktophandoff.{h,cpp}` | Clipboard that outlives the process (`wl-copy`), and a short event-loop pause |
| `utils/colornames.{h,cpp}` | Color names, HEX/RGB/HSL/HSV text, shades, picked-color history |
| `widgets/colorpicker/colorpickerflow.{h,cpp}` | `flameshot color`: grab, pick, copy, show the window |
| `widgets/colorpicker/colorpickeroverlay.{h,cpp}` | The full-screen magnifier |
| `widgets/colorpicker/colorpickerwindow.{h,cpp}` | The history and values window |

`widgets/capture/colorpicker.*` is upstream's radial color menu inside the
capture window, not the fork's picker.

## How a capture flows

`ScreenGrabber::grabEntireDesktop()` asks `pointerMonitor()` and
`tryScreenCast()`. On success the per-monitor images are kept and
`cropToMonitor()` returns them; on any failure the unchanged Screenshot portal
path runs. Details and reasons: [DESIGN.md](DESIGN.md).

Upstream files the fork edits are listed by:

```bash
git diff v15.0.0 --diff-filter=M --stat
```

## Everything else (`fast/`)

| Path | What it is |
|---|---|
| `packaging/install.sh` | The published one-line installer (downloads the release `.deb`). Its URL is public: do not move it |
| `packaging/build-deb.sh` | Builds the `.deb` |
| `packaging/flameshot-fast-setup` | Per-user setup and `--undo` (installed by the `.deb`) |
| `packaging/flameshot-fast-launch` | What the packaged shortcuts run |
| `scripts/build.sh`, `test.sh`, `bench.sh` | Build into `dist/`, offline tests, capture timing |
| `scripts/install.sh`, `launch.sh` | Developer install into `~/.local/opt/flameshot-fast` with its own test shortcuts and a debugging launcher |
| `scripts/rebase-upstream.sh` | Try a rebase onto a newer upstream tag |
| `tests/` | Offline tests: pure logic, a mock portal on a private bus, a private PipeWire daemon |
| `docs/` | Fork documents ([index](README.md)) |

The fork's GitHub front page is `.github/README.md`; the root `README.md` is
upstream's, untouched.

## Build and test

```bash
fast/scripts/build.sh     # configures build/, installs into dist/
fast/scripts/test.sh      # offline; also builds build-tests/
```

`test.sh` does not stop when its own test build fails; check the first lines of
its output for compiler errors.

Generated folders, all ignored by git: `build/`, `build-tests/`, `build-deb/`,
`dist/`, `fast/out/`.
