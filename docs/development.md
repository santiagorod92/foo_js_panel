# Developing JS Panel

Building from source and the test targets.

## Building from source

| | Used for development | Notes |
|---|---|---|
| **foobar2000 SDK** | `SDK-2026-12-03-v2` from [reupen/foobar2000-sdk-unmodified](https://github.com/reupen/foobar2000-sdk-unmodified) | shared sibling checkout, like Panels UI and foo_navidrome |
| **foo_ui_panels** | sibling checkout `../foo_ui_panels` | its `src/gfx` + canvas backends are compiled in (`PANELS_UI_SRC`) |
| **JS engine** | QuickJS-ng 0.18.0, vendored in `third_party/quickjs` (MIT) | |
| **lodash** | 3.10.1, vendored in `third_party/lodash` (MIT), built in for JScript Panel 3 scripts | |
| **Spider Monkey Panel docs** | `Flags.js`, `Helpers.js`, `Codepages.js` from TheQwertiest/foo_spider_monkey_panel, vendored in `third_party/smp_docs` (MIT), built in for `include` | |
| **miniz** | 3.1.2, vendored in `third_party/miniz` (MIT), for package `.zip` import and export | |
| **C++ standard** | C++20 | |
| **Windows** | clang-cl / lld-link (LLVM 23) + xwin, cross-compiled on Linux or macOS | x64 + x86 static CRT, ARM64EC dynamic CRT |
| **macOS** | CMake + Ninja (Xcode tools), universal arm64 + x86_64, macOS 11+ | |

**One-time setup** (macOS or Linux): install [mise](https://mise.jdx.dev), then run
`mise run setup` in the checkout (`make setup` does the same without mise). It installs the
pinned CMake, Ninja and Python from `mise.toml` and, depending on the OS, LLVM (Homebrew, pacman,
apt or dnf), the Xcode command line tools, the xwin splat of the Windows SDK/CRT in
`~/.local/share/xwin/sdk`, the foobar2000 SDK at the tag CI uses and the `../foo_ui_panels`
checkout; steps already done are skipped, so it's safe to run again. It ends with `make hooks`
(the git hooks running `scripts/conventions-check.py`, also CI's Conventions workflow). With
`mise activate` in your shell, the pinned tools are on `PATH` whenever you're in the checkout.

```
mise run setup     # once per machine (or make setup)
make test          # unit tests (engine + API on a recording canvas), ASan/UBSan
make build-all     # Windows x64, ARM64EC, x86 + the macOS bundle
make mac-smoke     # smoke test in this Mac's foobar2000, hosted by Panels UI
make mac-vm-smoke  # the same in the macOS VM on this Mac (terminal-mac; also mac-vm-jsp3, mac-vm-wsh, mac-vm-reload, mac-vm-menus, mac-vm-layout)
make mac-demo TEMPLATE=library-js   # this Mac's foobar2000 with a Panels UI JS layout (albums-js, playlist-js, library-js)
make mac-restore   # undo mac-demo / mac-local (skin, settings, the components you had)
make render SCRIPT=x.js OUT=x.png ARGS='--size 600x56 --playing'   # one frame, offline (macOS)
make theme-check LAYOUT=theme.fcl PROFILE=dir   # every SMP and WSH Panel Mod panel of a Columns UI layout, offline (macOS)
make themes-check          # other authors' themes from tests/themes.tsv, offline and sandboxed (macOS); THEMES='a b' picks some
make jsp3-check JSP3=dir   # every JScript Panel 3 sample of an unzipped foo_jscript_panel3 component, offline (macOS)
make win11-arm-smoke ARCH=arm64ec   # same in the Windows 11 ARM VM (also x64, x86)
make win11-arm-menus ARCH=arm64ec   # a popup menu, an InputBox and keys in the VM, with screenshots
make win11-arm-images ARCH=arm64ec  # off-screen images and translucent shapes in the VM, with a screenshot
make mac-vm-features / make win11-arm-features ARCH=arm64ec   # SMP docs files, jsp:ui, a dynamic main menu command, GetWaveformAsync and the typings in a real foobar2000
make mac-vm-mcp / make win11-arm-mcp ARCH=arm64ec   # the MCP server: every tool through scripts/mcp-check.sh (curl), the panel's PNG in build/ui-test/
make mac-vm-webui  # the Web UI with tests/webui as its template: the window.fb2k bridge in the macOS VM, with a screenshot
make mac-vm-webui-gf  # the same with tests/webui-gf: window.gf calls, then a theme update and its rollback
make win11-arm-webui ARCH=arm64ec / make win11-arm-webui-gf ARCH=arm64ec   # both in the Windows 11 ARM VM (WebView2; also x64, x86)
make mac-vm-webpanel / make win11-arm-webpanel ARCH=arm64ec   # a Web Panel next to a JS Panel in a Panels UI skin, and the template's hot reload
make win11-arm-dragdrop ARCH=arm64ec  # a real mouse drag between two panels + the track clipboard in the VM
make win11-arm-dragdrop-windowless ARCH=arm64ec  # the same drag onto a windowless panel (Panels UI's drop target)
make mac-dragdrop  # the same in this Mac's foobar2000 (moves the pointer; needs Accessibility)
make mac-reload / make win11-arm-reload ARCH=arm64ec   # a script edited on disk reloads by itself
make win11-arm-editor ARCH=arm64ec   # clicking a broken script's error opens the editor on its line, with a screenshot
make mac-vm-editor-error  # the same in the macOS VM
make mac-vm-httpcache  # a repeated fetch is answered from JS Panel's HTTP cache, in the macOS VM
make mac-vm-windowless / make win11-arm-windowless ARCH=arm64ec   # a windowless JS Panel drawn by Panels UI, clicked and typed into
make mac-jsp3 / make win11-arm-jsp3 ARCH=arm64ec   # a JScript Panel 3 style script, with a screenshot in the VM
make mac-wsh / make win11-arm-wsh ARCH=arm64ec     # a WSH Panel Mod style script, with a screenshot in the VM
make wine && make wine-provision   # once: foo_navidrome's Linux Wine container (Arch, wine-staging, the AUR foobar2000; colima + Rosetta on a Mac, x64 only)
make wine-ui-smoke                 # a scenario there (also webui, webui-gf, webpanel, menus, wheel, ...); make wine-test runs the unit tests there
```
