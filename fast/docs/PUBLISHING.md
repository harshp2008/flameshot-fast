# Publishing

## Done so far

* The fork is on GitHub: `harshp2008/flameshot-fast` (`origin`), with
  `screencast-capture` pushed.
* Releases `v15.0.0-fast1` and `v15.0.0-fast2` are published (11 November 2026),
  the latest with a `.deb` and `SHA256SUMS`. `fast/packaging/install.sh` installs
  from there.
* Nothing has been opened on `flameshot-org/flameshot`.

GitHub's default branch is still `master` (the upstream mirror), so the front
page shows upstream's README until the default is changed to
`screencast-capture`.

`master` stays a mirror: `git fetch upstream && git checkout master && git merge --ff-only upstream/master && git push origin master`.

## A new release

1. Set the package revision (`FASTREV`, default in `fast/packaging/build-deb.sh`).
2. Build and test: `fast/scripts/build.sh && fast/scripts/test.sh`.
3. `fast/packaging/build-deb.sh` writes the `.deb` into `fast/out/dist/`. It
   bundles `~/.local/bin/spawn-at` when present (`--spawn-at PATH` to override).
4. Publish it with its checksum file, which the installer requires:

```bash
cd fast/out/dist
sha256sum flameshot-fast_*.deb > SHA256SUMS
gh release create v15.0.0-fastN flameshot-fast_15.0.0+fastN_amd64.deb SHA256SUMS \
   --repo harshp2008/flameshot-fast --target screencast-capture \
   --title "flameshot-fast 15.0.0+fastN"
```

## Ask upstream before sending code (their process)

Flameshot wants an RFC for substantial changes (`docs/RFC.md`) and prefers
talking first (Matrix space or GitHub Discussions). Suggested order:

1. Open a Discussion with the text of `fast/docs/UPSTREAM_RFC_DRAFT.md`
   (short form), numbers included.
2. If maintainers are open to an optional backend, send the RFC as a PR that
   adds `docs/RFC/0000-screencast-capture.md` (copy the draft).

```bash
gh discussion create --repo flameshot-org/flameshot \
   --title "Optional ScreenCast-portal capture backend (per-monitor, ~0.15 s on multi-monitor GNOME)" \
   --body-file fast/docs/UPSTREAM_RFC_DRAFT.md
```

(`gh discussion` may need the `gh-discussion` extension; otherwise paste the
text in the web UI under Discussions -> New -> Ideas.)

## Only if an RFC is accepted: a code PR

Upstream wants one change per branch, clean history, formatted with
clang-format 18. The capture backend is these files; take them from
`screencast-capture` (not the history, which mixes in the fork's other
features):

* new: `src/utils/screencast{grabber,portal,pipewire}.{h,cpp}`,
  `src/utils/screengrabberscreencast.cpp`
* parts of: `src/utils/screengrabber.{h,cpp}`, `src/utils/confighandler.{h,cpp}`
  (the `useScreenCastCapture` and `screenCast*` keys), `CMakeLists.txt`,
  `src/CMakeLists.txt`, `src/utils/CMakeLists.txt`

Open it ready for review (no `--draft`). Do not add a Co-Authored-By trailer
or a generated-by line.
