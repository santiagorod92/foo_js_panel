---
name: vm-testing
description: Run foo_js_panel runtime scenarios in a real foobar2000 (this Mac, the terminal-mac macOS VM, the Windows 11 ARM VM, the Linux Wine container): make mac-smoke, mac-vm-*, win11-arm-*, wine-ui-* targets, theme imports, Default UI layout tests. Use when verifying a change at runtime.
---

# Runtime testing

- `make mac-demo TEMPLATE=albums-js|playlist-js|library-js`: both bundles + that Panels UI wizard layout (written by Panels UI's
  `tools/install_templates.cpp`, built here) as the active skin; `make mac-restore` undoes it.
- `make mac-smoke`: installs this repo's bundle + `../foo_ui_panels/build-mac` into
  `~/Library/foobar2000-v2`, makes `panels-ui-embed` the active Panels UI skin, sets the default
  script to `tests/scripts/smoke.js`, turns verbose on, launches, asserts the log, then restores
  the skin/settings. `mac-local.sh` moves any component folder it replaces to
  `build/mac-local-backup/` and `--restore` puts it back: the user's own installs (e.g. a
  release Panels UI from the component updater) must survive a test run. Needs Panels UI as the
  mac UI module.
- `make mac-vm-catrox` / `win11-arm-catrox ARCH=…`: push CaTRoX (from `make themes-check THEMES=catrox`)
  to the VM, import it through Panels UI and assert its fonts, Menu/Top/SeekBar panels and a clean log;
  the skin, packages, `theme_settings` and fonts it added are removed afterwards.
- `make mac-vm-smoke` / `mac-vm-jsp3` / `mac-vm-wsh` / `mac-vm-reload` / `mac-vm-menus` / `mac-vm-layout`: the same
  scenarios in the terminal-mac VM (`ui-test.sh mac-vm`): `scripts/`, `tests/` and both bundles go to `~/jsp-test` in
  the guest and `mac-local.sh` runs there over ssh, so the restore logic is the same code. No `dragdrop` (see
  Test environments) and no `import` (no Eole in the guest).
- **macOS Default UI layout:** *Edit Layout* writes `<profile>/UI-Layout.txt` and sets `Mac.UI.layoutID` to
  `93759692-3FF5-4301-8E1A-237D98BCB38F` (absent = a built-in layout); `ui.module` `6EBCE8DE-…` is the Default UI.
  The `layout` scenario writes those three and restores them, so per-panel `script=` is tested without the editor.
- `make mac-vm-features` / `win11-arm-features ARCH=…`: `tests/scripts/features.js` (built, git-ignored, from the
  Waveform seekbar sample + `features-hook.js`): docs files from the real component folder, `jsp:ui`, a dynamic command
  run through `RunMainMenuCommand`, `GetWaveformAsync` on the first track, the typings menu command.
- `make win11-arm-smoke ARCH=…`: same in the Windows 11 ARM VM (config via `win11-arm.sh cfg`,
  x86 in `C:\fb2k-x86`), screenshot in `build/ui-test/`.
- `make wine-ui-<scenario>`: same under Linux Wine (`../foo_navidrome/scripts/wine-linux.sh`, `make wine` +
  `make wine-provision` once; x64 only). Known Wine-only failures there: no Segoe UI (`fonts`), the
  builtin `msvcp140_atomic_wait` aborts foobar2000 on a failed request (`fetch`; passes with
  `WINEDLLOVERRIDES='mscoree=;msvcp140_atomic_wait=n,b'`), no `ShowHTMLDialogEx` (`html dialog`).
- Panels UI only saves a window capture (`foo_ui_panels-previews/`) 60 s after a skin loads when
  nothing plays — handy for a mac screenshot without screen-recording permission.
