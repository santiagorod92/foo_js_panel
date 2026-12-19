# foo_js_panel — JS Panel (foobar2000 v2)

JavaScript panels for **foobar2000 v2 — Windows x64 + ARM64EC + x86, macOS (universal)**, on
QuickJS-ng, with a Spider Monkey Panel compatible API. Born from foo_ui_panels issue #17 (Eole /
JS themes on macOS). Goal: SMP scripts and themes run unchanged on both platforms.

## Working rule: every change is cross-platform
Same rule as foo_ui_panels (its CLAUDE.md "Working rule"): every feature/fix lands on BOTH
platforms, all builds + CI legs green, release zip = `mac/` bundle + `x64/` + `arm64ec/` DLLs + the
x86 DLL at the zip root.
- The engine and the JS API are SDK-free C++ in `src/core` (`js_engine`, `js_api_util`,
  `sample_script`), unit-tested on a recording canvas. fb2k glue is platform-free in `src/core`
  (`panel`, `settings`, `diagnostics_collect`) and only includes `../fb2k.h`. Windowing is per
  platform in `src/platform/{win,mac}` behind `jsp::Surface`; `make check-portable` compiles
  `src/core` and `src/mcp` without Windows headers.
- **Every change is verified on both platforms before it ships:** (1) `make test` +
  `make check-portable`, new API covered by a test in `tests/test_js_engine.cpp`; (2) `make
  build-all`; (3) runtime: `make mac-vm-smoke` (the terminal-mac VM; `make mac-smoke` = this Mac's own
  foobar2000) and `make win11-arm-smoke
  ARCH=arm64ec|x64|x86` (Windows 11 ARM VM), or Wine (`make run`) on Linux. Exercise the changed
  API from a script, not just "it loads". Anything that couldn't be checked goes in the PR.

## Shared conventions (foo_ui_panels ⇄ foo_navidrome ⇄ foo_js_panel)

foo_ui_panels (Panels UI), foo_navidrome and foo_js_panel (JS Panel) are sister components,
sibling checkouts under one parent (`../foo_ui_panels`, `../foo_navidrome`, `../foo_js_panel`).
They're developed together, installed together and tested in the same foobar2000. **This section
is identical in all three repos' CLAUDE.md** and holds only what's true for more than one;
anything repo-specific stays in the repo's own sections.
- **Editing it:** change all three copies in the same round, keep the subsection order below, one
  terse bullet per fact (`**Topic:** fact`), no narrative or session logs. Check they match:
  `for r in foo_navidrome foo_js_panel; do diff <(awk '/^## Shared conventions/{f=1} /^## /&&!/^## Shared/{f=0} f' ../foo_ui_panels/CLAUDE.md) <(awk '/^## Shared conventions/{f=1} /^## /&&!/^## Shared/{f=0} f' ../$r/CLAUDE.md); done`.
- **What goes here:** a rule, tool, layout or gotcha that's useful in more than one repo (SDK,
  build layout, versioning, logging, release, test environments, troubleshooting). If it's useful
  in only one repo, it goes in that repo's own sections.

### How they work together
- **Contracts:** foo_navidrome publishes `service_base` interfaces, and foo_ui_panels vendors a
  GUID-matched copy of the contract header and finds it with `service_enum_t` at runtime. There's
  no build coupling, and the feature is a no-op when the other component is missing. foo_navidrome's
  "Cross-compatibility with other same-author components" section is the full list: each
  interface, its consumers and its vendored copies.
- **Current links:** `navidrome_rating_api` drives Panels UI's star ratings on `navidrome://`
  tracks, which also read the `NAVIDROME_RATING` field. `navidrome_library_api` feeds the
  Panels UI album grid (`album_list`), `library_tree` (its tracks too), `quick_search` (the
  server's search) and `biography` (`artist_info`), and JS Panel's `navidrome` script object.
  `navidrome_lyrics_api` feeds Panels UI's `lyrics_panel` and JS Panel's `navidrome.GetLyricsAsync`.
- **Shared source:** foo_js_panel compiles foo_ui_panels' `src/gfx/canvas.h` and its backends
  (`src/platform/win/gdi_canvas.*`, `src/platform/mac/mac_canvas.*`), `src/mcp/` and the Windows
  preferences page's dark mode (`src/platform/win/dark_mode.*`) from the sibling checkout (`PANELS_UI_SRC`); its CI checks foo_ui_panels out next to it. A change to those
  files is built in both repos in the same round, and foo_ui_panels is pushed first.
- **MCP servers:** foo_ui_panels (skins, port 41760+) and foo_js_panel (panel scripts, port 41750+)
  each serve MCP on 127.0.0.1, off by default, a Bearer token on every request, *View › <component>
  › MCP server* and the Preferences page's MCP tab (token masked behind an eye button, *Copy command*
  per client from `client_setups`: Claude Code, Codex, Gemini CLI, Cursor, VS Code, Claude Desktop).
  The SDK-free core is foo_ui_panels' `src/mcp/` (`pui::mcp`: JSON, HTTP, JSON-RPC,
  listener, PNG, `on_thread`, the file tools with per-component roots, check and after-write hooks),
  tested in foo_ui_panels' `tests/test_mcp.cpp`; each component only adds its tools and lifecycle.
  `scripts/mcp-check.sh` (curl) in each repo drives every tool in a real foobar2000.
- **Hosting:** Panels UI hosts JS Panel like any foreign UI element, by name
  (`$panel(<name>,JS Panel,…)`), and hands it the skin's `panel.<name>.script` through the
  `js_panel_api.h` contract (foo_js_panel's original, vendored byte-identical in foo_ui_panels):
  Windows = the element's `ui_element_config` data (UTF-8 path), macOS = the `instantiate()`
  dictionary key `script`. The wizard's `albums-js` layout needs it.
- **Skin → script:** the same header carries `js_panel_notify_api`, published by JS Panel: Panels
  UI calls `notify(name, info)` for a `JSPANEL:<name>[:<info>]` action and
  `variable_changed(name, value)` from `save_pvars` for each changed skin variable (not the `_`
  ones); JS Panel hands them to every panel as `on_notify_data` / `on_panelsui_variable_changed`.
  `js_panel_notify_api_v2::state_changed(name, value)` (`mini_mode`, `zoom`, `panel.<name>` =
  `x,y,w,h` or empty when hidden; sent after a render that changed them; a receiver ignores names it
  doesn't know, so a new state needs no new interface) becomes `on_panelsui_mini_mode` /
  `on_panelsui_zoom` / `on_panelsui_panel_changed`.
- **Windowless panels:** `js_panel_windowless_api` (same header, published by JS Panel) creates a
  JS Panel with no window of its own for a `panel.<name>.windowless = 1` skin panel. Panels UI
  calls `paint(pargb, w, h, scale)` at the `$panel` call's place in the frame, with the skin drawn
  so far in the caller's buffer, and puts the result back, so later skin drawing lands on top. It
  forwards mouse, wheel, focus and the native key event (`MSG*` / `NSEvent*`, so the VK mapping
  stays JS Panel's) and answers the panel through `js_panel_windowless_host` (invalidate, cursor,
  tooltip, `to_native` for menus). Drag and drop is `js_panel_windowless_v2::drag(kind, x, y,
  keys, effects, native)`: Panels UI's main window is the drop target (Windows: an OLE
  `IDropTarget` passing the `IDataObject*`, which hands drops outside a windowless panel on as
  `WM_DROPFILES`; macOS: the root view also registers `js_panel::drag_type_tracks` and passes the
  `NSDraggingInfo`) and JS Panel inserts the tracks.
- **Script → skin panels:** `panels_ui_api_v2` (queried from the v1 service) names a hosted JS
  Panel's slot from its native view (HWND / NSView), gives panel rects and, for a
  `panel.<name>.transparent = 1` panel, the skin pixels beneath it (`get_backdrop`, PARGB into the
  caller's buffer, so no allocation crosses the DLLs), the skin's colours and fonts for
  `window.GetColour*`/`GetFont*` (`get_colour`/`get_font`, Default UI kind numbers) and
  `eval` (titleformat through the skin's hook, drawing into a throwaway canvas), and
  `get_value`/`set_value` (unsaved values the skin reads with `$getvalue`; fb2k's own `$get` never
  reaches the hook). While Panels UI creates an embedded panel, `panel_name` answers with that
  panel's name, so a script's top-level code already sees `panelsui.PanelName`.
  `panelsui.ShowPanel`/`MovePanel`/… are `PANEL:` actions sent through `run_action`.
- **Changing a contract:** a change to a contract header (GUID, vtable order, sink signatures)
  lands in both repos in the same round, and the vendored copy stays byte-identical to the
  original. A new interface also gets a bullet in foo_navidrome's cross-compatibility list.
- **Runtime check:** test a feature that crosses the boundary with both DLLs installed (Wine,
  macOS VM). Also check that each side still works with the other component missing:
  `ui-test.sh <platform> solo` in either repo moves the other component out of the profile for
  the run (restored after) and runs that repo's smoke steps.

### SDK
- **Source:** `reupen/foobar2000-sdk-unmodified`, tags `SDK-YYYY-MM-DD`. Don't use the
  `marc2k3` or `razielanarki` mirrors: they're stale and missing `helpers-mac/`.
- **Location:** one checkout, shared by all three repos: `../foobar2000/{SDK,helpers,helpers-mac,
  shared,foobar2000_component_client}` + `../pfc`. A bump therefore affects every repo at once. CI
  checks out the tag pinned next to `repository: reupen/foobar2000-sdk-unmodified` (`ref:`).
- **In use: SDK-2026-12-03-v2.** foobar2000 v2.26; C++20 is required (since 2026-09-16).
- **Bump procedure:**
  1. Clone the tag into a scratch dir.
  2. Run `diff -rq` against the sibling SDK folders.
  3. Read foobar2000.org/changelog-sdk.
  4. `git grep` every repo for every symbol the diff touches.
  5. Copy the changed files into the siblings.
  6. Build every leg of every repo and run every test suite.
  7. Update the version in "In use" above (all copies), in each README's development table and in
     the CI `ref:` of every repo (Renovate's PR does the `ref:`).
- **Sync history:**
  - 2026-09-16: C++20 is required. pfc now redirects to `shared.dll` through
    `wrap_pfc_hooks.h`, and the ARM64EC link needed the hooks. `skipTrack.h` was added.
  - 2026-10-01: pfc's ARM64EC `/alternatename` is fixed (`#` names). `now_playing_album_art_notify`
    may now pass null data.
  - 2026-12-03 (v2): pfc's `cpuid.cpp` calls `_xgetbv`, which clang-cl lacks on ARM64EC: stubbed in
    `arm64ec_compat.h` (foo_ui_panels, foo_js_panel). `win32_op.cpp` moved from libPPUI to pfc.
- **Upstream breakage:** a sync can break a build with no change on our side (a renamed
  target, a new required integration step). Diff the live upstream files and read the SDK
  changelog before debugging our code.

### Build, version, release
- **Toolchain:** local Windows builds are done on Linux with clang-cl + lld-link + xwin (splat
  `--arch x86,x86_64,aarch64`), static `/MT` CRT, x64 + x86. Release builds also include ARM64EC:
  foo_ui_panels and foo_js_panel build it with clang-cl, foo_navidrome with MSBuild in CI. macOS ships as a
  universal bundle, and the x86_64 slice must stay (the VM guest is Intel).
- **macOS CI runner:** the release-path mac jobs (foo_js_panel/foo_ui_panels `build-mac` on push +
  `release-mac`, foo_navidrome's `build-mac`) run on the owner's MacBook, labels `[self-hosted, macOS,
  ARM64, mac-local]`: hosted macOS arm64 runners often went unassigned for 15 min and got cancelled.
  PRs stay on `macos-latest`, and fork PR workflows need approval for every external contributor, since
  a PR runs its own workflow and could target the Mac. foo_navidrome's `scripts/mac-runner.sh
  install|status|remove` sets it up: a hidden `ghrunner` user (no admin, so no `sudo` in a job; Xcode via
  `DEVELOPER_DIR`), one runner per repo as a LaunchDaemon. Jobs wipe the persistent workspace first. A
  job waits while the Mac is off or asleep.
- **Version:** `scripts/version.sh` is the same resolver in every repo: env override
  (`PUI_VERSION` / `NAVIDROME_VERSION` / `JSP_VERSION`) → `git describe` against `v*` → `version.txt`
  (`export-subst`). No version is kept by hand. CI checks out with `fetch-depth: 0`. Run
  `git fetch --tags` after each release.
- **Release:** semantic-release with Conventional Commits (`feat` = minor;
  `fix`/`perf`/`refactor` = patch; `chore`/`docs`/`ci`/`style`/`test` = no release). Releases
  are pushed straight to `main` (the owner bypasses the PR rule) and nothing is committed back.
  `notify-n8n` publishes to foobar2000.org. If the head commit is non-releasing, dispatch the
  workflow by hand.
- **Changelog = release notes:** `CHANGELOG.md` is kept by hand: the release commit adds
  `## [X.Y.Z](compare link) (date)` with `### Highlights`/`Added`/`Fixed`/`Changed`, written for
  users. `scripts/release-notes.sh X.Y.Z` (same file in every repo) prints that section with
  wrapped lines joined; it is the GitHub release body (`generateNotesCmd`) and therefore what
  foobar2000.org gets. `verifyReleaseCmd` runs it first, so a release whose version has no
  section fails before tagging: predict the next version from the commits and write it.
- **Release asset:** one `<component>_<version>.fb2k-component` per release, labelled
  `<component> <version> (macOS + Windows x86/x64/ARM64)`. Every place that uploads it
  (`.releaserc.json`, any `gh release upload --clobber` re-upload) uses that same label.
- **Commits:** author Santiago Rodriguez only, no AI trailers. Push only at the end of an
  iteration.
- **Renovate:** each repo's `renovate.json` extends foo_navidrome's `renovate/shared.json` (Mend
  Renovate GitHub app, weekly, `chore(deps)` commits so a merge never releases, no Dependency
  Dashboard issue). PRs: the SDK tag, GitHub Actions, runner images, semantic-release, LLVM, xwin,
  and the vendored `third_party/` libraries (QuickJS-ng, miniz, bzip2, Columns UI SDK), whose PR,
  labelled `vendored`, only bumps the recorded version: the new upstream files are committed onto
  that branch by hand. Not tracked: WTL (SourceForge), lodash 3 and smp_docs (frozen on purpose).
- **CI path filters:** files that aren't part of the component don't trigger CI builds:
  `**.md`, issue forms, `LICENSE`, `.gitignore`, and local-only dev/test scripts and tools. The
  `paths-ignore` lists live in foo_ui_panels' and foo_js_panel's `build.yml` (push + PR; a new
  PR push cancels the superseded run) and in foo_navidrome's `release.yml` (push). A new
  local-only script or tool is added to that list in the same change. Anything CI builds, tests or packages with stays off
  it. A release-worthy commit that only touches ignored paths doesn't release; dispatch the
  workflow by hand.

### Code style and working rules
- **Cross-platform:** every feature or fix lands on Windows and macOS. Logic goes in shared,
  SDK-free code covered by unit tests; only the wiring is per-platform.
- **No code comments:** none in `src/`, `tests/`, `scripts/`, `tools/`, the `Makefile` or the
  workflows. The *why* goes in CLAUDE.md or the commit message.
- **README:** every user-visible change updates the README in the same change.
- **Make targets:** a command run more than once, or with easy-to-forget flags, becomes a
  `make` target.

### Logging and diagnostics
- **Log file:** `<profile>/<component>.log` (`foo_ui_panels.log`, `foo_navidrome.log`,
  `foo_js_panel.log`). Shape:
  - WARN+ by default; INFO when the component's verbose toggle is on.
  - Rotates to `.1` past 2 MB.
  - Each session opens with an always-written NOTE banner (component, foobar2000, OS, arch,
    Wine versions).
  - Lines from before the log path is known are buffered.
- **Copy Diagnostics:** an in-memory ring of recent lines feeds the Copy Diagnostics report in
  Preferences (JS Panel: *View › JS Panel*), on both platforms. The text is pasted into public issues, so it is always
  redacted: home → `~`, user name, server host, auth/URLs (`scrubAuth`). Issue forms live in
  `.github/ISSUE_TEMPLATE/`.
- **Keep the logging matched:** a new logging or diagnostics feature (level, field, redaction,
  rotation) is mirrored in the other repos unless there's a stated reason not to.

### Test environments
- **Wine:** `~/.foobar2000` (fb2k v2.26 x64), with the components in
  `profile/user-components-x64/<name>/`. Each repo's `win-build`/`deploy` installs its own DLL,
  and the others stay as last installed. `tools/wclick.c` (originally from foo_ui_panels) posts
  clicks and keys without touching the host pointer.
- **macOS VM:** `../macos-devbox` (`mvm`, dockur/macos, Intel guest). **Windows 11 VM:**
  `../windows-devbox` (`wvm`, dockur/windows), for Dark Mode, DPI and native theming that Wine
  fakes. Never `docker prune`/`rm`/`rmi`.
- **macOS VM on a Mac (terminal-mac):** foo_navidrome's `scripts/terminal-mac.sh` over
  github.com/govijr/terminal-mac (VM `default`, latest macOS, user `dev`). Files, config and
  logs go over ssh (Remote Login on in the guest, key put there by `provision`); screenshots
  and input go through terminal-mac's guest helper, in screen points. It has `mvm`'s commands, so
  on a Mac `MVM` and `ui-test.sh mac` (foo_ui_panels, foo_navidrome) and foo_js_panel's
  `ui-test.sh mac-vm` use it, and this Mac's own foobar2000 and desktop stay untouched.
  `provision` also makes Panels UI the UI module and puts two silent tracks in the default
  playlist; `seed` copies foo_navidrome's settings. Its drag is one atomic action, too quick for
  an `NSDraggingSession`. "No guest display is available" = the guest's display slept, which
  also locks the session: `provision` sets `pmset displaysleep 0 sleep 0` so it doesn't, and a
  locked session is unlocked by hand from `terminal-mac open`/`view`. Its menu bar ignores a
  click right after foobar2000 launches, so the mac drivers wait for `lsappinfo front` and retry.
- **Windows 11 ARM VM (Apple Silicon Mac):** foo_navidrome's `scripts/win11-arm.sh` (QEMU +
  HVF, launchd jobs). Every repo drives it with the same `make win11-arm*` targets; foo_ui_panels
  and foo_js_panel point at `../foo_navidrome/scripts/win11-arm.sh` (`WIN11_ARM=`). `deploy <dll>` installs into
  `user-components-arm64ec/<dll name>`, `push` copies a folder in, `COMPONENT=` picks the log
  `fb2k log` reads, `make win11-arm-test` runs each repo's unit tests in the guest. Windows
  ignores the QEMU tablet, so `click [X Y]` and `tap 'X,Y;wait,MS;key,VK'` click from inside
  the desktop session (scheduled task + `SetCursorPos`/`mouse_event`); `tap` runs a whole
  sequence in one go so a popup menu stays open for the next click.
- **All three Windows builds run in that one VM:** ARM64EC natively, x64 in the same ARM
  foobar2000 (an ARM64EC process loads x64 DLLs), x86 in a portable 32-bit foobar2000 at
  `C:\fb2k-x86` (`FB2K_ARCH=x86`, foo_ui_panels and foo_js_panel: `ARCH=x86`; `provision` installs it once and
  seeds its profile from the ARM one). `fb2k stop` closes whichever build is running.
- **UI tests:** every repo drives the real foobar2000 with one script,
  `scripts/ui-test.sh <platform> <scenario>` (foo_ui_panels and foo_navidrome: `wine|win11|mac`;
  foo_js_panel so far: `mac` = this Mac's foobar2000, `mac-vm`, `win11-arm`): each scenario is written once over a small
  per-platform driver and asserts on the component log, the process and crash reports.
  `ui-test.sh compare <scenario> [platforms]` prints a step matrix that marks where platforms
  differ (`PARALLEL=1` runs them at once; one test agent per platform works the same way).
  Run Windows changes on Wine *and* the Win11 VM: Wine is an emulation and real Windows
  differs (dark-mode theming, popups, focus). Check the screenshots, not only the log.

### Troubleshooting
- **DLL fails to load** ("No access to memory location"; fb2k falls back to the Default UI):
  usually a foobar2000 object created at static init. Create it lazily.
- **Is the DLL loaded under Wine?** `grep -i foo_ /proc/$(pgrep -f 'foobar2000[.]exe')/maps`.
  Check the component log for a new session banner.
- **`pkill -f`/`pgrep -f`:** a pattern that also appears in your own command line kills your
  shell. Use `'foobar2000[.]exe'`.
- **No debugger:** logging is the diagnostic channel. Add log lines at decision points instead
  of guessing.
- **Build breaks right after an SDK sync:** see SDK › "Upstream breakage" before touching our
  code.

## Key decisions
- **Engine: QuickJS-ng**, vendored in `third_party/quickjs` (version in `VERSION.txt`, upstream
  files unmodified). Plain C, builds with clang-cl for every Windows arch and with Apple clang;
  SpiderMonkey/V8 don't fit the cross toolchain and JavaScriptCore is mac-only. No JIT: fine for
  SMP-era scripts.
- **API errors are thrown with `throw_api_error()`** (`js_engine.cpp`): an `InternalError`, like SMP,
  that scripts can catch. QuickJS-ng 0.18 makes every `JS_ThrowInternalError` uncatchable (its own
  interrupt and out-of-memory errors), so the helper calls `JS_ResetUncatchableError` after throwing;
  calling `JS_ThrowInternalError` directly for an API error would make `try/catch` in scripts miss it.
- **API target: Spider Monkey Panel 1.6** (names, argument order, ARGB colours, `DT_*` and packed
  StringFormat flags, pixel font sizes). JScript Panel 3 may come later as a shim over it.
- **A layout element, not part of Panels UI:** `ui_element` (DUI) on Windows, `ui_element_mac` on
  macOS, both named "JS Panel" with GUID `5EB08677-…`. Works in Default UI, Columns UI (DUI
  wrapper) and Panels UI. Never depend on Panels UI at runtime.
- **Drawing is Panels UI's `gfx::Canvas`**, compiled from `../foo_ui_panels/src` (never copied):
  `gdi_canvas.cpp` on Windows, `mac_canvas.mm` on macOS. Engine-side needs that the canvas lacks
  get a new `Canvas` method in foo_ui_panels (both backends) in the same round.
- **Script choice:** Windows keeps it in the element's config (per instance, in the layout); macOS
  layout elements have no config, so the global default script (`cfg_var.4876F6EE-…`) is used.
  A host hands a panel its own script through `src/core/js_panel_api.h` (the original of the
  contract Panels UI vendors, see Shared conventions › Hosting): config data on Windows, the
  `script` dictionary key on macOS; such a script is never written back as the default.
- **Panel properties:** `window.GetProperty/SetProperty` live in
  `<profile>/foo_js_panel/properties/<FNV-1a of the stored script path>.json` (`sample.json` for the
  built-in one), written once after a callback that changed them. Panels running the same script
  share them; a converted theme gives each panel its own script file.
- **Portable script paths:** a script under the profile is stored as `%fb2k_profile_path%<rest>`
  (`stored_script_path` / `script_from_stored` in `settings.cpp` over `portable_path` /
  `expand_portable_path`): Windows element config, the default script `cfg_var`, and the properties
  key, so a portable install synced to another path keeps both. `load_properties` falls back to the
  old absolute-path key. `window.DPI` / `AppliedDPI` are `JsHost::dpi()`: 96 unless the *Scale
  scripts with the display DPI* toggle is on (Windows `GetDpiForWindow`; macOS stays 96, points).
- **Deferred dispatch:** `NotifyOthers` (info cloned as JSON), the playlist/metadb callbacks and
  `window.Reload`/`fb.Exit` go through `Panel::later` (`fb2k::inMainThread` + the panel's abort),
  like SMP's posted messages: scripts may modify playlists from them and never destroy the engine
  they're running in. Playback callbacks are synchronous, but the engine itself never re-enters a
  running script: `Impl::call` queues a callback that arrives while JS is on the stack
  (`running > runningBase`, counted by `Budget`) and `drain_jobs` runs the queue once the outer code
  returns. CaTRoX's `refresh_pss` plays and stops from its top-level code and its `on_playback_starting`
  used a variable not set yet. `on_paint`/`on_size`/`on_script_unload` and callbacks that return a
  value (keys) stay synchronous (SMP's sent messages re-enter too; `gr` can't wait), and `Impl::modal`
  raises `runningBase`, so callbacks inside a menu, dialog or `DoDragDrop` run at once.
- **Menus:** `MenuObject` keeps SMP's mutable tree (`AppendTo` links the child, so later edits
  show) and `flatten`s it to a `jsp::Menu` value tree for `Surface::popup_menu` (depth-capped, a
  menu appended to itself is fine). The managers are host `MenuSource`s: context = the
  `contextmenu_manager` node tree, main = `mainmenu_manager_v2::generate_menu()` (portable since
  fb2k 2.0). Ids are `base + n` in build order; `ExecuteByID(n)` runs the n-th command.
- **Modal calls:** `TrackPopupMenu` and `InputBox` run through `Impl::modal` (the time spent
  doesn't count against the 5 s budget; `Budget` is RAII so nested callbacks in the modal loop keep
  the outer deadline) and `Panel::reload` waits while `in_modal()`.
- **No `SetForegroundWindow` before `TrackPopupMenu`:** on a window that isn't foreground it
  hides the menu and stops the panels painting. A right-click already makes the window
  foreground; the VM UI test clicks first (`win11-arm.sh move` + `click`) for the same reason.
- **Off-screen images:** pixels are `pui::gfx::Pixels` (premultiplied `0xAARRGGBB`), with
  `image_pixels` / `image_from_pixels` / `pixels_canvas(px, scale)` in Panels UI's canvas
  backends. GDI can't write alpha, so the Windows pixel canvas draws every call on a copy over
  black and one over white and recovers alpha from the difference; CoreGraphics draws straight
  into the buffer. A `GdiBitmap` holds a drawable image and/or pixels (`pixels_of` reads them on
  first use, `drawable` rebuilds the image after an edit); the pixel operations are SDK-free in
  `image_ops.cpp`. Each `gr` carries its canvas (`Graphics`): `on_paint`'s is cleared after the
  call, `GetGraphics`' writes back on `ReleaseGraphics` or when collected. `Graphics::~Graphics` runs
  `release_graphics` (canvas first, then the bitmap): the Windows `PixelsCanvas` writes its pixels
  in its destructor, and with the bitmap freed first a `gr` collected at shutdown wrote into freed
  memory. `Bitmap::open` is the bitmap's live `gr`, so JSP3's argument-less `ReleaseGraphics()`
  finds it and a new `GetGraphics` closes the previous one.
- **Alpha:** `Canvas` only has alpha for rectangles and images, so `with_alpha` draws a
  translucent shape or `DrawString` opaque into a box-sized pixel canvas (at the device scale)
  and composites it with the colour's alpha. `GdiDrawText` stays opaque, as in SMP.
- **Vertical text alignment:** GDI's `DT_VCENTER`/`DT_BOTTOM` only apply to single-line text and
  the canvases don't place wrapped text vertically either, so the engine does it: `GdiDrawText`
  through `dt_text_rect` (also the rect it returns), `DrawString` (StringFormat line alignment 1
  centre / 2 far) by measuring the wrapped height and moving the box when the text fits.
- **Arcs:** SMP's `FillRoundRect` arcs are radii; `Canvas::fill_round_rect` takes the corner
  ellipse's size (GDI `RoundRect`), so the engine passes `2 * arc` and `FillEllipse` the full size.
- **ActiveX stand-ins:** `ActiveXObject` is JS in `kPrelude`, dispatching on the ProgID to
  stand-ins over the hidden native `__jsp` object (disk via `std::filesystem` straight, not through
  the host, so FSO and `stat`/`list` agree; HTTP, shell, clipboard and message box through the
  host). HTTP is the SDK's `http_client` (`Panel::run_http`, a detached thread + `inMainThread` for
  async); `WScript.Shell.Run` is `ui::shell_run` (`ShellExecuteW` / `NSWorkspace`; Windows-only
  commands do nothing on macOS), except `cscript` of a download VBS (XMLHTTP + `SaveToFile`), which
  becomes `__jsp.download`. `htmlfile` is a small DOM: elements keep offsets into the parsed
  source, so `innerHTML` is the original markup, not a re-serialisation, except that numeric character
  references are decoded as IE's serialiser does (not `&<>"` or NBSP): Eole's Biography reads
  last.fm's `innerHTML` and only decodes `&#39;`, while last.fm now writes `&#x27;`. `SetPseudoCaption` is a
  rect in main-window client coordinates; a left-down there drags the window
  (`WM_NCLBUTTONDOWN HTCAPTION` / `performWindowDragWithEvent`) instead of reaching the script.
  Unknown ProgIDs throw, as in JScript.
- **`UIHacks.MainWindowState` on macOS:** 2 (maximized) only when the window is zoomed *and* fills
  the screen's visible frame. `NSWindow.zoomed` alone is also true for a window shrunk to its
  `contentMaxSize` (the standard frame is capped by it), and Eole's `on_size` would read that as
  maximized and leave mini mode right after entering it.
- **`UIHacks.MinSize` / `MaxSize`** clamp the main window's content area (macOS `contentRect`,
  Windows client rect, so without the frame and Panels UI's menu bar): Eole computes them from
  its own panel heights and saves the mini playlist height back, so a frame counted in would
  shrink it on every round trip. `UIWizard` (Georgia-ReBORN) is the same window control under other
  names, plus geometry through `Surface::window_rect`/`set_window_rect` (content area and the
  monitor's work area, screen coordinates from the top left) for `SetWindowSize`, `SetWindowPosition`
  and `SetWindowPositionInGrid`.
- **Eole without tools:** Panels UI's *Import Columns UI layout…* (`SKIN:IMPORT_FCL`) builds the
  skin and copies `themes/` + `wsh-data/` into the profile; JS Panel adapts Eole's files as it
  evaluates them (`patch_theme_source` in `theme_patches.cpp`: only paths under the theme's folder, each
  patch only when its anchor is found exactly once and its text isn't there yet, nothing written to
  disk). Eole branches on `window.Name`, so panels keep their FCL names. `kThemes` maps a theme folder
  (`/eole/`, `/georgia-reborn/`) to its patch table: Georgia's `CleanFilePath` split only at `\` and
  replaced `/` with `_`, which flattened macOS paths. `UIHacks.FrameStyle` ≥ 2
  runs `WINDOWSTYLE:hidetitlebar` through `panelsui`.
- **Theme fonts:** `Panel::reload` registers new font files in `<profile>/foo_js_panel/fonts/` for the
  process (`ui::register_font`: `AddFontResourceExW(FR_PRIVATE)` / `CTFontManagerRegisterFontsForURL`
  process scope), so the canvases of both components find them. Panels UI's import copies a theme's
  `fonts/` there (as it copies packages to `foo_spider_monkey_panel/packages`); `render_script` loads
  the same folder of its `--profile` and `themes-check` copies the theme's fonts into it. Marlett and
  Segoe Fluent Icons / MDL2 Assets are emulated in Panels UI's mac canvas (`CGCanvas::shown` maps
  Marlett's glyph letters and the Fluent code points JSP3's samples use to Unicode symbols).
- **`window.IsVisible`** is the host window's visibility: Panels UI hides panels outside the
  current view without destroying them, and Eole only lets the visible one answer notifications.
- **Theme checks run third-party code:** `make theme-check` executes a theme's scripts, so
  `render_script --sandbox PROFILE` refuses every write, move or delete outside the theme's
  profile (`JsHost::may_write`, checked by every FSO/`utils` write) and the renderer has no shell,
  network or clipboard. Still run it only on a theme the user asked for, never from CI.
- **HTML dialogs:** `utils.ShowHtmlDialog` hands `Surface::html_dialog` the page and `options.data`
  as a `DialogValue` tree (functions become indexes the platform calls back through `DialogCall`).
  Windows: MSHTML's `ShowHTMLDialogEx` (the engine SMP used), the page written next to its own file
  (so relative links work) or to %TEMP%; `dialog_html` turns `window.external.dialogArguments` into
  the dialog's `window.dialogArguments` (a `VT_ARRAY` VARIANT, so `.toArray()` works; functions are
  `IDispatch` objects) and adds a `resizeTo` shim after the X-UA-Compatible meta. macOS: a modal
  `NSPanel` with a `WKWebView` and a document-start script that defines `window.external`,
  `close` and `resizeTo` over a `jsp` message handler; a `<base>` gives relative links. Each dialog runs its own
  modal session (`beginModalSessionForWindow` + a `done` flag, ended in LIFO order) and gives the key window back:
  with `runModalForWindow`, two panels' dialogs nested and the first one's `stopModal` ended the other's session,
  leaving an orphan modal session that blocked every mouse-moved event and tooltip in the app. When no
  engine answers (Wine without Gecko) the old fallback stays: the dialog kind from the element ids
  (`btn_cancel`, `btn_later`, `input_container`, `radio_container`) through `message_box`, or Cancel
  for forms.
- **Windows paths in scripts:** `fix_path` turns `\` into `/` off Windows for `include`,
  `gdi.Image` and the `utils` file functions (themes build paths as `fb.ProfilePath + 'a\\b.js'`).
- **`include` as in SMP 1.6:** a relative path is tried next to the calling function's file
  (`JS_GetScriptOrModuleName(ctx, 1)`: level 0 is the C function itself; SMP uses
  `DescribeScriptedCaller`), then next to the file being evaluated (`includeDirs`), then in the
  running package's `scripts/` (`package_dir`: the main script sits in `…/packages/<id>/`), then in `fb.ComponentPath` (SMP's last search path; its samples `include('docs/Flags.js')`). Paths are
  `lexically_normal`ised before reading, and `Impl::included` makes each file run once unless
  `{ always_evaluate: true }` (CaTRoX includes shared files from several packages). A miss throws SMP's own text (`include failed:\nPath does not point to a valid file: <first candidate, native separators>`): regorxxx's helpers call `include('')` and read their folder from it, unless `window.ScriptInfo.Path` (JSplitter's) exists, which they check first and which works on macOS too. `window.Parent` is `foo_js_panel` and so is our playlist lock's name, as SMP answers its own name for both (regorxxx's helpers take a lock named `window.Parent` as their host's); regorxxx asked for it and updates his host check to accept `foo_js_panel` (issue #13). A real SMP installed alongside never takes our locks for its own.
- **Text decoding:** `decode_text` (`js_api_util.h`) strips a UTF-8 BOM and decodes UTF-16LE/BE with
  a BOM; every text read goes through it (`Panel::read_text_file`, `native.readText` for FSO,
  `render_script`). Writes stay UTF-8 (FSO's Unicode flag is ignored), which the same reader reads
  back.
- **Sample copies:** *Samples* copies a sample to `<profile>/foo_js_panel/samples/` for editing, and
  `refresh_samples` (once per process, from `Panel::reload`) rewrites a copy nobody edited when the built-in
  source changes: `classify_sample_copy` (SDK-free, tested) compares the copy's hash (FNV-1a, CR ignored)
  with the current source, the hash recorded in `samples/.written` when we wrote it, and
  `kShippedBeforeRecords` (every version shipped up to 1.12.1, before the record existed, taken from the
  tags; frozen, never extended). Anything else is the user's edit and is kept.
- **Edit script:** `Surface::open_editor` (one editor window per panel, closed with it; Windows
  `win_editor.cpp` = RichEdit (see Editor colours), macOS `NSTextView` in `mac_element.mm`). Applying writes
  the file and reloads; the built-in sample is saved as `<profile>/foo_js_panel/script[-N].js`.
  The syntax check is `check_syntax()` (QuickJS compile-only, own small runtime). The script editor (not the
  properties one) has a console: `EditorHooks::evaluate` (silent, for watches) / `run` (typed lines, logged at
  INFO as `console: EXPR = RESULT`) go to `JsEngine::evaluate` (`JS_Eval` global, under the call budget, an
  exception never stops the script, `busy` while `running > 0` so a modal call is never re-entered, the value
  formatted by `__jsp.inspect`, native objects named by `native.className` with their prototype getters), and
  `console_lines` hands over the panel's buffered `console.log` lines (200 kept). QuickJS-ng has no debugger
  API (no line hooks, breakpoints or locals), hence a console + watches instead of breakpoints. The commands
  (`:watch`, `:unwatch`, `:clear`, `:help`) and the watch text are `EditorConsole` (`editor_console.cpp`,
  SDK-free, tested); each platform polls it every 500 ms. F6 switches between the code and the console.
- **foo_navidrome:** `navidrome` script object over the vendored `navidrome_library_api.h`
  (identical to Panels UI's copy). `list_albums[_v2]` blocks, so `Panel::navidrome_albums` runs it on
  a detached thread with the panel's `abort_callback` and hands the result back with
  `fb2k::inMainThread`; the engine resolves the Promise only while it's alive (`Impl::alive`).
  Artists are derived from the albums (`library_artists`). v3 adds `list_tracks` (merged into
  `fb.GetLibraryItems()`) and `artist_info` (`GetArtistInfoAsync`; `theme_patches.cpp` makes
  Eole's Biography fetch artist photos from it, since last.fm's photo pages now answer non-browser
  clients with a JS challenge).
  `GetLyricsAsync` goes through the vendored `navidrome_lyrics_api.h` (identical to Panels UI's
  copy): resolves `null` for a track `is_navidrome_track` refuses, so a script can call it for any
  track.
- **SDK exceptions vs. hosts:** an SDK call that throws (e.g. `config_object::g_get_data_bool_simple`
  throws `exception_service_not_found` for an object that doesn't exist, like
  `bool_ui_always_on_top` on macOS) must not escape `Panel`'s constructor: Panels UI swallows the
  exception from `instantiate()` and the half-built `Panel` stays in `live()`, so the next
  broadcast crashes. Host methods look services up with `g_find`/`tryGet`, and `Panel::reload`
  catches what still gets through and logs it as an ERROR.
- **State callbacks:** config flags (`config_object_notify`), DSP (`dsp_config_callback`),
  ReplayGain (`replaygain_manager_v2::add_notify`) and output (`output_manager_v2::addCallback`)
  are global services that `Panel::broadcast` to every live panel through `later`.
  `fb.AlwaysOnTop` falls back to `Surface::set_always_on_top` (NSWindow level) where foobar2000
  has no such setting, and broadcasts the callback itself. `on_main_menu(n)` comes from the
  *View › JS Panel › Script commands* group (10 commands, as SMP).
- **Playlist locks:** `SetPlaylistLockedActions` installs our own `playlist_lock` (one per
  playlist, kept in `js_locks()`, index tracked by `on_playlist_index_change`); a playlist locked
  by another component is refused. Locks aren't persisted: scripts reapply them on load, as in SMP.
- **Drag and drop:** the engine passes `DropTargetAction` as a plain JS object and reads its fields
  back; the platform asks the panel at enter/over/drop and inserts on a drop with an effect and a
  playlist through `Panel::drop_notify` (abort-guarded). Windows: `IDropTarget` per HWND +
  `ole_interaction` data objects for `DoDragDrop` and the clipboard (`win_dragdrop.cpp`). macOS
  has no SDK pasteboard format, so the view writes our own type (`subsong\tpath` lines, any scheme,
  so `navidrome://` survives) plus file URLs, and reads ours back with `metadb::handle_create`
  (the SDK's synchronous `process_locations` crashes on macOS); Finder files go through
  `process_locations_async`. `NSDraggingSession` is asynchronous, so `start_drag` pumps events
  (`nextEventMatchingMask` in `NSEventTrackingRunLoopMode` + `sendEvent`, 120 s cap) until the source's
  `endedAtPoint:operation:` and returns that operation as a `DROPEFFECT`, as Windows' modal `DoDragDrop` does.
  `make win11-arm-dragdrop` drives a real drag (`win11-arm.sh tap drag,…`); `make mac-dragdrop`
  does the same with `mac-click.sh … drag` and moves this Mac's pointer.
- **Panel fonts:** the panel menu's *Font…* (`Panel::choose_font`, an `input_box`) stores
  `Face[, px][, bold][, italic][, underline]` (`parse_font_override`, the format of Panels UI's `font.*`)
  per stored script path, like the properties, as `key\tspec` lines in `cfg_var.805DA140-…`
  (`keyed_line`/`set_keyed_line`). `Panel::ui_font` answers it before Panels UI's `get_font` and the host,
  for every kind but the console (5), and a change reloads the panels running that script, since most
  scripts read their fonts once. The `smoke` UI scenario sets it and asserts `GetFontDUI`.
- **UI colours and fonts:** the engine maps DUI and CUI kinds to `UiColour` (CUI kinds go to their DUI
  equivalents: there's no Columns UI SDK here) and keeps a dark table as the fallback. Windows asks
  the element's `ui_element_instance_callback` (`query_std_color`, `getSysColor`, `query_font_ex`);
  macOS resolves semantic `NSColor`s under the view's effective appearance and answers "Segoe UI"
  (the canvas maps it to the system font). `ui_config_callback_impl` sends
  `on_colours_changed`/`on_font_changed`; macOS also sends the first on an appearance change.
- **JScript Panel 3 layer:** `is_jsp3_script` (a `==PREPROCESSOR==` import of `lodash` or
  `%fb2k_component_path%`, or a JSP3-only call) makes `JsEngine::load` eval `kJsp3Prelude`, then the
  `@import`s, then the script. It sets `__jsp.caseless` like the WSH layer: JSP3's IDispatch resolved
  names case-insensitively and Playlist Organizer calls `window.repaint()`. The playlist recycler is
  `playlist_manager_v3`'s and
  `fb.GetAudioChunk` reads a `visualisation_stream` each `Panel` creates on first use. The prelude
  adds names to the class prototypes (`__jsp.proto`) and
  replaces the few that clash with SMP (`FillEllipse`/`DrawEllipse` take centre + radii,
  `GetFontDUI/CUI` return JSON strings, `InputBox`/`ColourPicker` have no window id), so SMP scripts
  never see it. lodash is vendored and embedded at build time (`cmake/embed_js.cmake` →
  `bundled_js("lodash")`, handed out by `JsHost::bundled_import`). `%fb2k_component_path%` is
  `<profile>/foo_js_panel/jsp3/`; JSP3's own helpers and samples (marc2003's) are never shipped.
  lodash is **3.10.1**, not 4: JSP3 scripts rely on 3.x (`forEach(list, fn, thisArg)`,
  `sortByOrder`); `kLodashMixins` adds JSP3's `nest`. JSP3 3.8.5 no longer ships
  `samples/js/lodash.min.js` (older JSP3s shipped 3.10.2) and users copy in a lodash 4, so
  `jsp3_import_name` maps a `%fb2k_component_path%…/lodash[.min].js` import to the built-in one.
  `PushLayer`/`PopLayer` are `Canvas::push_clip`/`pop_clip` (shared canvas, both backends; GDI's `RestoreDC` also drops the
  selected font, so `pop_clip` re-selects it), and clips left open are popped after `on_paint`.
  `make jsp3-check JSP3=<unzipped component>` runs every JSP3 sample in `render_script --sandbox`
  (37/37 for 3.8.5).
- **WSH Panel Mod layer:** `is_wsh_script` (a `@feature` line or a WSH-only name; only asked when
  `is_jsp3_script` says no, so JSP3's markers win) makes `JsEngine::load` eval `kWshPrelude(features)`,
  the `@import`s (`%fb2k_path%` too), the script, then `__jsp.wshReady(watching)`. Without
  `@feature "v1.4"` that wraps `on_selection_changed` (gets `fb.GetSelection()`) and, only when the
  source calls `WatchMetadb(`, `on_metadb_changed` (the watched handle, else nothing): a script
  picked by a weak marker (`.toArray()`) keeps its SMP-style `on_metadb_changed`. The prelude only
  adds names, never replaces SMP ones. `fb.AddFiles` & co. and `GetSelectionType` are SMP API and
  live in `kPrelude`. JScript resolved COM names case-insensitively (`fb.PlayBackOrder`), so the
  prelude sets `__jsp.caseless` and the missing-API proxy (below) answers a miss with the
  watched object's same-name-other-case property, for get and set. `GlowText` is a blurred
  (`StackBlur`) copy drawn at `1 - (1 - a)^width` (what Text Designer's stacked translucent strokes add up to);
  outlines are a ring of copies. The WSH samples (timonwong/foo_uie_wsh_panel_mod) are
  third-party code: they're run locally with `render_script --sandbox` (23/24; `Preprocessor`
  needs a file copied next to foobar2000.exe), and `tests/scripts/wsh.js` is our own script with
  their patterns.
- **Missing-API log:** `kPrelude` ends by making a `Proxy` the prototype of `fb`, `gdi`, `utils`,
  `window`, `plman`, `panelsui` and the class prototypes (`native.proto`). Its `get` only runs when a
  lookup misses, so names that exist cost nothing; PascalCase misses go through `__jsp.missing` →
  `JsHost::missing_api` (Panel logs one WARN per name, 100 at most) → `PanelInfo::missing` in Copy
  Diagnostics, with the script's dialect. `recordMissing` is off while the preludes and bundled
  imports (lodash) run. `render_script` prints them (`not implemented:`), so `make theme-check`
  shows a theme's gaps. Not mirrored in the sister repos: they have no script engine.
- **Columns UI layout converter:** lives in Panels UI (`src/core/fcl_import.cpp`, its CLAUDE.md
  has the `.fcl` and Panel Stack Splitter formats). JS Panel's side is what the converted scripts
  call: `RefreshPSS()` / the "Panel Stack Splitter" main-menu command toggle the `pss.refresh`
  pvar through `panelsui`. Panels UI defers `SKIN:`/`WIZARD:`/`MENU` actions asked through the
  contract, so a script that switches skin is never destroyed inside its own callback.
- **Hot reload:** the engine records every file it evaluates (`source_files()`: the script, its
  `include()`s, its `@import`s, its ES `import`s); `Panel::watch_files` stamps their mtimes after each load and polls them
  on a `Surface` timer with an id no JS timer reaches (`kWatchTimer`), reloading on a change unless a
  modal call is running. Off with the *Reload scripts when their files change* toggle.
- **ES modules:** a script is a module when a line starts with an `import`/`export` statement
  (`is_module_source`; QuickJS-ng's `JS_DetectModule` says yes to almost any script that also parses as
  a module, so it isn't used). `module_normalize` resolves relative to the importing file, `module_load`
  reads through the host and records the file for hot reload; the module's exports are copied onto the
  global object so `export function on_*` are callbacks. QuickJS-ng resolves imports already at
  compile time, so `check_syntax` ignores "could not load module".
- **`fetch`:** JS in `kPrelude` over `native.httpAsync` (the XMLHTTP stand-in's path). `http_reply`
  only answers headers by name, so `run_http` asks for a fixed list (`kResponseHeaders`) and
  `HttpResponse::headers` feeds `Response.headers`, XMLHTTP's `getResponseHeader` and the JSON of
  `utils.HTTPRequestAsync`, which is SMP-wide (Georgia-ReBORN calls it without a window id; the
  JSP3 form with one is told apart by the type of the second argument).
- **`window.IsDark`:** `ui_config_manager::is_dark_mode()`, else the luminance of the system
  background colour (never the skin's: Georgia compares it with its theme and runs *View › Mode*).
- **Profiling:** `Impl::Timed` wraps every `call()` and timer (keyed by callback name, timers as
  `timers`), minus `modalUs` (time inside `Impl::modal`); `Panel::info()` hands it with the memory to
  Copy Diagnostics (top five per panel).
- **Editor colours:** `highlight_js` (`js_highlight.cpp`, SDK-free, tested) returns spans in UTF-16
  units. macOS paints them as `NSLayoutManager` temporary attributes (not in the undo stack); Windows'
  editor is RichEdit (`Msftedit.dll`) and paints through TOM `ITextDocument` with `tomSuspend` around
  it, only the visible lines ±40 (repainted on scroll), so big themes stay fast. RichEdit counts a line
  break as one character (CR), so the text is read with `EM_GETTEXTEX GT_DEFAULT` and CR → LF;
  Ctrl+V pastes plain text and its formatting shortcuts are swallowed.
- **AudioWizard meters:** `compute_meters` (`audio_meters.cpp`, SDK-free, tested against BS.1770's reference
  levels) reads the last 3 s of the panel's `visualisation_stream` once per refresh (`native.audioMeters`, cached in the
  stand-in for the script's refresh rate): RMS, peaks and correlation over the chunk the script asked for, momentary
  LUFS over the last 400 ms, short-term over the whole window, both K-weighted. Done in C++ because a 3 s window is
  ~300k samples, too many for QuickJS each frame. `make win11-arm-audio` / `mac-vm-audio` play the active playlist
  through Null Output (restored afterwards; the macOS VM has no audio device, so a real output stalls at 0.2 s).
- **SMP's `docs` files:** `third_party/smp_docs` (Flags, Helpers, Codepages; upstream, unmodified) is embedded with
  lodash by `cmake/embed_js.cmake` (`bundled_js(name)`, handed out by `JsHost::bundled_import`). `include` serves one
  only when no file was found and the path is `<fb.ComponentPath>docs/<name>` (`component_doc_name`, case-folded):
  regorxxx's scripts include `fb.ComponentPath + 'docs\\Codepages.js'`. Bundled files aren't recorded for hot reload.
- **Timers' `this`** is the global object (`timer` calls with it, the extra-arguments wrapper `apply`s it), as in
  SMP and browsers: strict-mode code passes methods (`setTimeout(this.check, …)`).
- **`FbProfiler`** is a constructor of its own (start times in a `WeakMap`) and `fb.CreateProfiler` uses the local
  binding: regorxxx wraps both, and a global that called `fb.CreateProfiler` recursed.
- **Dynamic main menu (SMP 1.6):** `fb.RegisterMainMenuCommand` keeps `{name, description}` per id in the engine
  (`JsEngine::menu_commands`, gone with a reload); `PanelCommands` (`mainmenu_commands_v2`, settings.cpp) builds
  *View › JS Panel › Panel commands › <window.Name>* from `Panel::live()` in `dynamic_instantiate` (duplicate names get
  ` (2)`), node GUIDs from `menu_command_guid(label, id)` so shortcuts survive restarts, and posts
  `on_main_menu_dynamic(id)` to the panel if it's still live. `RunMainMenuCommand` falls back to walking dynamic nodes.
- **Waveforms:** `utils.GetWaveformAsync` → `JsHost::waveform`; `Panel::waveform` decodes on a detached thread
  (`input_entry::g_open_for_decoding`, `input_flag_simpledecode`, the panel's abort) into `WaveformBuilder`
  (`waveform.cpp`, SDK-free: fixed-size blocks of ~points×4, merged into points at the end, so a wrong length still fills
  every point). `audio_sample` is `double` on Windows, so chunks are copied to `float`.
- **`jsp:ui`:** the widget module is JS in a raw string (`ui_module.cpp`); `module_normalize` keeps `jsp:` names and
  `module_load` serves `jsp:ui` (any other `jsp:` name throws), not recorded for hot reload.
- **Typings and completion:** `native.complete(path)` (own names up the prototype chain, never reading a getter except
  along the dotted path; globals for `''`) and `native.typings(ui)` live at the end of `kPrelude`; `api_typings()` runs a
  fresh SMP-dialect engine on a `NullHost` and imports `jsp:ui` for its block, so the `.d.ts` never drifts from the API.
  Natives have no parameter names (`argN?: any`); JS ones get theirs from `toString`. `render_script --typings OUT` writes
  it; *View › JS Panel › Write API typings…* writes `<profile>/foo_js_panel/typings/jsp.d.ts` (+ a `jsconfig.json` once).
  The editors' completion: `completion_query`/`filter_completions` (`editor_console.cpp`), Windows Ctrl+Space shows a
  `TrackPopupMenu` at the caret and replaces the prefix, macOS answers NSTextView's completion delegate (Ctrl+Space, F5,
  ⌥Esc) with each name's tail past the word range NSTextView picked.
- **Packages (.zip):** `packages.cpp` (SDK-free) over `third_party/miniz` (3.1.2, the same copy as foo_ui_panels):
  `package.json` at the top or in one folder (the shallowest), paths with `..`/absolute refused, 20 000 entries / 512 MB
  caps, id limited to `[A-Za-z0-9{}_.-]`; installs into `.<id>.partial` then renames over the old copy. Panel menu
  *Import package…* / *Export package…* (only while a package runs); `Surface::choose_file(FileChoice)` is the one
  open/save dialog (it replaced `choose_script_file`).
- **MCP server:** embedded, not a separate package (the reference foo_ui_webview2 one is Node over CDP; JS
  Panel has no CDP, so only the component can reach live panels). The core is foo_ui_panels' `src/mcp/`
  (Shared conventions › MCP servers): `Json`, HTTP/1.1 parsing, JSON-RPC (Streamable HTTP, plain JSON
  replies, no SSE: GET is 405, a notification is 202), a `Listener` (one thread, `select` + one
  connection at a time, Winsock/POSIX in one file, `SO_NOSIGPIPE`/`MSG_NOSIGNAL`) and the file tools. Every request needs `Authorization: Bearer <token>`, a
  local Host name (any port, so an ssh tunnel works) and no foreign Origin (DNS rebinding); it binds
  127.0.0.1 only, port 41750 or the next nine. `src/mcp/mcp_tools.cpp` is the fb2k glue: the tools run on the
  main thread (`mcp::on_thread` over `fb2k::inMainThread`, a 30 s wait that gives up when foobar2000 quits), off by default
  (`cfg_var.6D3B1F84-…`), token in `cfg_var.0E8C4A17-…`, menu *View › JS Panel › MCP server*.
  `get_api_reference` serves the README's "What's implemented" section (embedded as `bundled_js("readme")`)
  and `api_typings()`, so the docs never drift. `screenshot_panel` paints through `pixels_canvas` and
  `img::encode_png` (miniz). `set_panel_script` refuses a syntax error and keeps the first original in
  `backups/`. The file tools are rooted at the profile and the folders of the open panels' source files;
  a `.js` write is syntax-checked first and reloads the panels whose `source_files()` include it. A panel's console lines carry a running count (`console_since`), so the editor and the MCP
  don't take lines from each other. `make mac-vm-mcp` / `win11-arm-mcp` drive every tool with
  `scripts/mcp-check.sh` (curl; win11-arm through an ssh tunnel). The guest's `/bin/bash` is 3.2, which
  mangles `\"` inside a nested `"$(…)"` (and this Mac's bash brace-expands a JSON with commas there): build
  JSON bodies in a variable first. The Web UI's tools are `src/mcp/mcp_web.cpp`: `list_web_windows`, `web_console`
  (`console_push`/`console_since` in `bridge.cpp`, fed by `log_page`, 500 lines) and `web_reload` run like the
  others; `web_evaluate`, `web_screenshot` and `web_call` answer later on the main thread, so they skip
  `on_thread` and wait on the listener thread themselves (`waiting`, same 30 s). `web_evaluate` is
  `eval_script` run in the page (host-injected, so a template's CSP doesn't block it) and answered through
  `__fb2kInvoke('__mcp.result')`; the code is an expression when QuickJS compiles it inside
  `async () => (…)`, else statements. `web_screenshot` is `WebWindow::capture` (WKWebView `takeSnapshot`,
  WebView2 `CapturePreview`). The template folder is a file root and a write under it reloads the web windows.
  The `webui` scenarios turn the server on and run `MCP_CHECK_WEB=1 mcp-check.sh` against `tests/webui`.
- **Web UI (`window.fb2k` and `window.gf`):** a second engine next to QuickJS, a `user_interface` named "Web UI
  (JS Panel)" that runs a template from `<profile>/webview-ui/<name>/` (`cfg_var.2D6B9E14-…` picks one; else the first
  non-hidden folder with an `index.html`). Two protocols over one method registry: foo_ui_webview2's `window.fb2k`
  (names as they are) and Gatefold 2.x's `window.gf` (registered as `gf/<name>`; `gf.call` unwraps the envelope and
  throws an `Error` with `.code`). A template whose `gatefold.json` `requires.foo_gatefold` gets only `window.gf`:
  Gatefold 2.x's `boot.js` shows its Windows-only upgrade page whenever `window.fb2k` exists. `gf.info.version` is the
  `window.gf` level we implement (`kGfProtocol`, ≥ Gatefold's `HOST_MIN`, else it nags about an old component) and
  `dataDir` is `%profile%`, which Gatefold's `gfnative.js` maps to `storage.*` relative paths (rooted in
  `foo_js_panel/web-data/<template>/`). The protocol is read from Gatefold's MIT `js/gfnative.js`; foo_ui_webview2 is
  GPL-3 and only its docs are used. Code: `src/web/bridge.cpp` SDK-free and tested (registry, envelopes, `Call`
  params over `pui::mcp::Json`, windows and subscriptions, the injected JS), `host.cpp` the fb2k glue (tracks,
  playlists, paths, `serve` for template files, `fb2k://artwork`, `/~art/track`, `/~art/file`, `/__pcm/`),
  `api_*.cpp` both protocols side by side over the same helpers (`JSP_WEB_API` registrars run on the first window;
  the always-registered callbacks return at once while nothing subscribed). Per platform only the webview, windows
  (`WebWindow`), dialogs, shell and popup menus: `mac_web.mm` (WKWebView, the page on the loopback
  `PageServer`, `postMessage` with reply carrying JSON strings, only the main frame of our origin reaches the bridge,
  `pageZoom`) and `win_web.cpp` (WebView2: `https://foo-ui-webview2.local/*` and `fb2k://` served from
  `WebResourceRequested` with a deferral completed on the main thread, `chrome.webview.postMessage` both ways with an
  id per call, messages only from that origin, the bridge only in the top frame). `<html>` gets `platform-mac` / `platform-windows`.
  WebView2 runs document-created scripts before `<html>` exists, so the bridge marks the root once it appears.
  WebView2 has its own `chrome.webview`, so the bridge reroutes its `sharedbufferreceived` listeners to the shim.
  **The page has a web origin** because YouTube's embedded player answers error 153 to a page without an http(s)
  Referer (`webui://app` failed even with `origin=https://<bundle id>`). Windows uses foo_ui_webview2's own
  `https://foo-ui-webview2.local` (Gatefold already knows it). WKWebView can't handle `https` with a scheme handler nor
  set a subframe's Referer, so macOS serves the template from `PageServer` (`page_server.cpp`, SDK-free, tested in
  `tests/test_page_server.cpp`): `127.0.0.1:41790` (+9 tries; the port is part of the origin, so it stays fixed),
  keep-alive, a thread per connection, requests handed to `serve()` on the main thread; only while the Web UI is open
  (`start_pages`/`stop_pages`), and only requests carrying the `jsp_page` cookie (a fresh token per start, set
  `SameSite=Lax` in the default `WKHTTPCookieStore` before the first load: `Strict` wasn't sent on the navigation
  from `webui://`). The MCP `Listener` didn't fit (one connection at a time, `Connection: close`, `no-store`). The
  origin move copies `localStorage` once (Gatefold's settings live there): the main window first loads
  `webui://app/__jsp_migrate.html`, which posts every key, then a document-start `restore_script` (top frame of the new
  origin only: WebView2 also runs it in iframes, YouTube's included) sets the missing ones; `webui-origin-migrated` in
  `foo_js_panel/` marks it done. IndexedDB isn't moved (Gatefold rebuilds its snapshots).
  The WebView2 SDK isn't committed (its static loaders are 33 MB): `scripts/webview2-sdk.sh` fetches the pinned
  NuGet package (SHA-256 checked) into `SDK_ROOT/webview2-<version>/` and build.sh passes it to CMake. The x64
  `WebView2LoaderStatic.lib` is also linked into the ARM64EC DLL (there's no ARM64EC one; it works, tested), so no
  `WebView2Loader.dll` ships. Its version is bumped by hand (Renovate doesn't track it: the SHA-256 changes too).
  Gatefold's `app-region` CSS is read by the bridge on both platforms (WebView2's own non-client regions didn't
  move a windowed host); a frameless window keeps its resize borders (`WM_NCCALCSIZE` drops only the caption).
  A data folder per profile: `foo_js_panel/webview2/`. On Windows foobar2000 keeps the UI module as the GUID blob
  `cfg_var.094A28DA-…` and the modules it has seen in `cfg_var.AD13B1D4-…` (count + GUIDs sorted by bytes); a
  module missing from that list brings up the *New user interface module(s) found* dialog, so the VM scenarios
  write both and put the old bytes back (every Windows scenario lists the Web UI as seen, since the DLL brings it). Gatefold's live spectrum (*Live spectrum* seek bar, spectrum, VU meters) reads a WebView2 shared ring buffer that `gf.onAudioStream` hands out (16 `u32` header: [6] capacity in frames, [7] sequence, odd while writing, [8] frames written, [15] next slot; interleaved floats from index 16); `gf/audio.openStream` sends each new stretch of the `visualisation_stream` as base64 floats (`__gfstream`, 60 Hz while playing) and the bridge writes them into an `ArrayBuffer` it keeps (a new one, handed out again, for each `openStream` session: Gatefold drops the buffer when it unsubscribes and waits for a new one), so both platforms share the path; Gatefold's `gfnative` has no `audio.subscribeSpectrum`, so without it every spectrum stayed flat. The bridge also takes over WebView2's `dispatchEvent` for `sharedbufferreceived`, since gfnative dispatches its own events there. PCM reaches the page as a `/__pcm/<task>` fetch: the
  `sharedbufferreceived` shim for `fb2k`, `gf.onPcm` for `gf`. foobar2000 mac can't instantiate the main menu with
  a null root, so both menu APIs build it from the standard groups. *Install Web UI template…* reuses
  `packages.cpp`'s zip reader (`read_zip_folder` with `index.html` as the marker, `install_folder` keeps `.<name>.old`).
  `dispatch` logs every call or reply slower than 250 ms (`kSlowCallMs`) with its size: Gatefold's "tracks: N in X ms"
  counts its own idle wait (`trackstore.js` reads in the background once the user and the library are quiet), the
  host answers 6 600 tracks in ~0.3 s. Gatefold keeps its snapshots in IndexedDB, which WebKit persists per origin.
  WebKit has no `app-region`, so on macOS the `gf` bridge reads the `app-region: drag / no-drag` rules from the page's
  `<style>` elements (gfnative's `dragCss`) and turns a press there into `__window.drag` (`performWindowDragWithEvent`,
  or the double-click action from `AppleActionOnDoubleClick`); it hides Gatefold's `#caption`, pads `#titlebar` by 80 px
  and reports the drag band's height (`__window.chrome`, × `pageZoom`) so the traffic lights centre on it.
  `gf/window.setFrame` answers a custom frame only where `supports_css_drag()`.
  macOS's green button (native full screen) is reported to the page as *maximized*: `fullscreen` is only true when the
  page asked for it (`set_fullscreen`, Gatefold's immersive mode that hides its sidebar), and leaving it only exits
  the native full screen the page itself entered. `html.mac-fullscreen` drops the traffic lights' padding there.
  Gatefold's own updater (`updater.js` `installOwn`) checks the release's SHA-256 in the page, writes it with
  `storage.write` to `themes/<version>.new/`, then calls `gf/theme.activate`: the host copies that folder over the
  template with `install_folder(…, keepOld)` (previous one = `.<name>.old`) and reloads; `gf/theme.rollback` swaps the
  two. On macOS `WebWindow::reload` clears WebKit's memory and disk cache first: WebKit reuses a `<link rel="modulepreload">` script
  from its memory cache across navigations even with `no-cache`/`no-store`, so Gatefold (which preloads all its modules)
  ran the old version after an update until a restart; WebView2 revalidates them. `capabilities` is `rgWrite` (`tags.write` takes `replayGain` / `clearReplayGain`, written through
  `file_info::set_replaygain`, since foobar2000 keeps ReplayGain out of the meta fields) and `playlistEdit`
  (`playlist.replace`, `playlist.relink`, `playlist.undo`/`redo`, whose `revision` is `content_version`: an undo
  with a stale one answers `done: false`); never `componentUpdate`, so it never tries `component.update`
  (Gatefold's Windows DLL). `kGfProtocol` follows Gatefold's `HOST_MIN` (`js/version.js`): below it, Gatefold
  shows its "component older than the interface" note once a day; raise it only with the calls that level adds. On macOS the bridge script sets `ctrlKey` on key and mouse
  events with `metaKey` (capture listeners), so Windows-minded templates take ⌘ as Ctrl.
- **Web Panel:** the template as a layout element (`kWebPanelGuid`, named "Web Panel": Panels UI finds a hosted
  element by a case-insensitive *contains* match, so a name with "JS Panel" in it would capture
  `$panel(…,JS Panel,…)`). `MacWebPanel` / `WinWebPanel` subclass the window classes with the window calls as
  no-ops, `panel = true` (`window.getMode` answers `panel`), ids `panel-N`; on macOS `forget` tolerates a panel
  already gone after `shutdown_all`, which never closes a panel's host `NSWindow`. `make mac-vm-webpanel` /
  `win11-arm-webpanel` host one next to a JS Panel (`tests/skins/panels-ui-webpanel`, `tests/webui-panel`).
- **Template hot reload:** `host.cpp`'s `watch_template` (a 1 s `fb2k::registerTimer` while the host runs, only
  with *Reload scripts when their files change*) stamps the template's `template_files` (path, size, mtime) and
  reloads every web window on a change; a write through the MCP or Preferences resets the stamp, so it isn't
  reloaded twice.
- **Caches:** the disk side of every cache is `DiskStore` (`disk_store.cpp`, SDK-free, tested): `<fnv>.<ext>` files
  whose first line is the full key (a collision is a miss), written through a temp file + rename, a hit touches the
  file, and the folder is pruned to the newest N every N/10 writes (not on every write: the art cache writes hundreds
  of files while a grid loads). `WaveformCache` (`waveform.cpp`: LRU in memory + `<profile>/foo_js_panel/cache/waveforms`,
  2000 files, key = path, subsong, size, mtime, points, range) serves `Panel::waveform` and the Web UI's waveform
  calls. The art cache (`host.cpp`, `cache/art`, 3000 files, 7 days) keeps the resized answer of `serve_artwork` for
  remote tracks only (any scheme but `file://`): a local file's art can change behind its handle (`folder.jpg`), a
  Navidrome one is a network round trip. `HttpCache` (`http_cache.cpp`: 32 MB in memory + `cache/http`, 1000 files, 8 MB per entry)
  wraps `Panel::run_http`: only GETs with no body and no auth/cookie/cache/conditional headers, only 200s without
  `set-cookie`, fresh for `max-age` − `Age` or `Expires` − `Date` (`no-store`/`no-cache`/`Vary: *` = never). Both
  write through a temp file + rename and prune the oldest files by mtime (a hit touches the file).
  The Web UI's waveform calls (`gf/audio.waveform`, `audio.generateFullWaveform`) go through `waveform_job`
  (`api_audio.cpp`): one decode per key with every waiter attached, and a window's newer request for another key
  drops its waiter from the older job (answered `ABORTED`) and aborts that job when nobody else waits. A
  `navidrome://` decode downloads the whole file, so unaborted decodes from track skips piled up and starved playback.
- **Waveforms of Navidrome tracks read the whole file:** a server transcode (`format=mp3&maxBitRate=96`) was tried
  and dropped: Navidrome runs ffmpeg as it streams, and on the owner's server a FLAC's waveform took 35.7 s that way
  against 16–21 s for the whole file. The waveform cache already makes it a one-time cost per track.
- **Template loading:** `serve` answers template files with an `ETag` (size + mtime) and a 304 when it matches;
  `page_loaded` (called on a finished navigation) logs the load time, files, how many were unchanged and, on macOS,
  the longest wait for the main thread (`PageServer` requests hop to it). WebView2 only sends `If-None-Match`
  for responses it cached, so Windows is unaffected when it doesn't.
- **Web call timings:** `dispatch` adds every call (not the `__` ones) to `web::call_timings()`, which Copy
  Diagnostics lists as "Web UI calls (slowest in total)", top 10.
- **Error click:** a left click on a failed panel runs `edit_script`; `error_location(message, main, source_files())`
  picks the earliest `file:line` of a source file in the error (an `include`d one too) and the editor edits that
  file. The Windows unit tests build with `/DNOMINMAX` (`page_server.cpp` uses `std::max`).
- **Preferences page:** *Display › JS Panel* (`prefs_page_guid`, opened by *View › JS Panel › Preferences...*),
  shaped like Panels UI's: an SDK-free `PrefsModel` (`prefs_model.cpp`, tested in `tests/test_prefs_model.cpp`) over a
  `PrefsBackend` (`prefs_store.cpp`: the `cfg_var`s, `web::` templates, `Panel::live()` files), and a native page per
  platform (`win_preferences.cpp` with Panels UI's `dark_mode.cpp`, `mac_preferences.mm`). Windows applies through the
  page's Apply; macOS commits each control at once (no Apply button), so the Code tab's unsaved edits are asked about
  on `NSWindowWillCloseNotification` (the host doesn't send `viewWillDisappear` when the window closes). The Code tab
  lists the Web UI template's text files (`template_files`: hidden folders and `node_modules` skipped, 1000 files, depth 8)
  and each live panel's `source_files()`; edits are kept per file until saved, normalised to LF in the editor and written
  back with the file's own line endings and UTF-8 BOM, `.js`/`.mjs` refused on a `check_syntax` error. A save goes
  through `keep_original` (the same `backups/<name>.<fnv1a>.orig` the MCP keeps) and reloads `Panel::using_file` plus
  `web::reload_windows_for`, the MCP's `after_write` path. `web::template_root` only caches a found template, so one
  copied in by hand appears without a restart.
- **Hardening:** 5 s budget per call (interrupt handler), 512 MB runtime memory, 1 MB stack. A
  script error stops the script (timers killed) and the panel paints the error + stack, like SMP.
- **Windowless panels** (`windowless.cpp`, see Shared conventions › Windowless panels):
  `WindowlessSurface` decorates a platform `Surface` anchored to the main window
  (`make_owner_surface`: menus, dialogs, window state) and sends invalidate, cursor and tooltip to
  the host; timers are `fb2k::registerTimer`. `paint` draws into the host's buffer through
  `pixels_canvas` (on Windows that canvas draws twice to recover alpha: the cost of no window).
  Keys go through `windowless_key` (`mac_key` / `char_from`, shared with the windowed element).
  `has_backdrop` makes a transparent panel skip `get_backdrop`: the buffer already holds the skin.
  Drops go through `windowless_drag` (the same `drag_event` the windowed element's `IDropTarget` /
  `NSDraggingDestination` use) and `DoDragDrop` through the owner surface (macOS `start_drag` with a
  shared `NSDraggingSource`). The pseudo-caption is `Surface::caption_drag`, which hit-tests the
  current message's position (`GetMessagePos` / `NSApp.currentEvent`), so it works from a
  forwarded click; Panels UI only takes the mouse capture when a button is still down after the
  panel handled the click, since the window-move loop has already eaten the button-up.

## Release publishing
- `release.yml`'s `notify-n8n` posts each release to the n8n workflow
  `infra-foundations/n8n/foo_js_panel/` (webhook `/webhook/foo-js-panel-release`), which uploads it
  to foobar2000.org component **359**. The id lives only in that workflow (one workflow per
  component, so a release can't land on another component). Needs the repo variable
  `FOOBAR_ORG_PUBLISH=true`, the secrets `N8N_FOOBAR_RELEASE_WEBHOOK_URL` (that webhook's LAN URL)
  and `N8N_FOOBAR_RELEASE_WEBHOOK_SECRET` (the shared one), and the homelab runner
  `github-runner-js-panel` (infra-foundations `github_runner_instances`).

## Repo conventions
- Remote: `origin` → github.com/santiagorod92/foo_js_panel. Branch `main`.
- **Commits: author Santiago Rodriguez <santiagom9992@gmail.com> ONLY — no Co-Authored-By trailer.**
- **Contributions (PRs from forks):** commits keep the contributor as author, but never carry an
  AI trailer or attribution (`Co-Authored-By: Claude …`, "Generated with …"): strip it before
  pushing, since removing it after the merge means rewriting `main`. A `feat`/`fix` PR also adds
  its user-facing entry to `CHANGELOG.md` under the next version's `## [X.Y.Z](compare link)
  (date)` section (create it, predicted from the commits since the last `v*` tag, if it isn't
  there): without it the merge's `version` job fails at `verifyRelease` (Shared conventions ›
  Changelog = release notes) and nothing is released.
- **No code comments** anywhere in `src/`, `tests/`, `scripts/`, `cmake/`, `CMakeLists.txt`,
  `build.sh`, the `Makefile` and `.github/` (same rule as the sister repos). JS inside raw strings
  (`sample_script.cpp`) is data.
- **Every user-visible change updates `README.md`** ("What's implemented" API table, Roadmap).
- **This file is for stable rules/decisions only**, no session logs.
- Never commit build outputs or third-party themes (Eole etc.): test against them locally, never
  redistribute.
- **README screenshots** live in `docs/screenshots/`, cropped (`sips`) from the UI tests'
  captures in `build/ui-test/` to the foobar2000 or editor window: never a server name or the
  guest's desktop widgets, and album art or artist photos only in the Eole and Gatefold demos (the
  owner's choice; the VM's library is their Navidrome server).

## Code map
- `src/core/js_engine.{h,cpp}` — `JsEngine` (pimpl over QuickJS): globals `window`, `fb`, `gdi`,
  `console`, `utils`, `include`; classes `GdiGraphics` (`gr`, valid only inside `on_paint`),
  `GdiFont`, `FbTitleFormat`; callback dispatch, timers, promise jobs, error capture. Everything
  fb2k/platform goes through `JsHost`. New API = a `JSCFunctionListEntry` row + function + test.
  New callbacks with plain arguments go through `JsEngine::invoke(name, {Arg…})`; small stubs
  (`CreateTooltip`, `fb.CreateProfiler`) are JS in `kPrelude`.
- `src/core/image_ops.{h,cpp}` — SDK-free pixel operations (crop, resize, mask, alpha, invert,
  rotate/flip, stack blur, colour scheme), tested in `tests/test_image_ops.cpp`.
- `src/core/js_api_util.h` — SMP conventions → canvas: ARGB, `DT_*`, StringFormat, font style.
- `src/core/sample_script.cpp` — built-in sample (tested in both states).
- `src/core/panel.{h,cpp}` — `Panel`: one engine per element, `JsHost` over the SDK
  (titleformat cache, playback_control, play_callback), context menu, script loading; `Surface`
  is what a platform window does (invalidate, timers, file picker, popup menu tree, cursor,
  input box: `win_input.cpp` / `NSAlert`).
- `src/core/settings.cpp` — `cfg_var`s (verbose, default script) + *View › JS Panel* menu.
- `src/core/{log,diagnostics,fs_util}` — same shape as the sister repos (session banner, ring,
  rotation, redaction); `diagnostics_collect.cpp` starts the log (`initquit`) and builds the report.
- `src/platform/win/win_element.cpp` — DUI element: child HWND, double-buffered `GdiCanvas`, mouse
  (capture, leave tracking), `SetTimer`, `TrackPopupMenu`, `GetOpenFileNameW`.
  `win_platform.cpp` — OS/Wine version, clipboard, GDI+ shutdown at quit.
- Keyboard: the hosts take focus on a click (Windows `SetFocus` + `WM_GETDLGCODE` = all keys;
  macOS `makeFirstResponder`) and send `on_key_down` Windows VK codes (`mac_key_to_vk` in
  `js_api_util.h`, tested); a key the script doesn't handle goes to
  `keyboard_shortcut_manager::on_keydown_auto` (Windows) / `super keyDown` (macOS). On macOS ⌘ is
  `VK_LWIN`/`VK_RWIN` for `IsKeyPressed`, so scripts can tell ⌘A from ⌃A, and it still counts as
  `VK_CONTROL`, so Windows scripts take ⌘C as Ctrl+C (`mac_modifier_pressed`, tested). AppKit drops
  `keyUp:` for keys released while ⌘ is down, so a local `NSEventMaskKeyUp` monitor delivers those to
  the first-responder panel in its window and consumes them (returns `nil`), giving ⌘ combos their
  `on_key_up`.
- `src/platform/mac/mac_element.mm` — `ui_element_mac`: flipped `NSView`, `CGCanvas` at backing
  scale, tracking area, `NSTimer`s, `NSMenu`, `NSOpenPanel`, plus the `ui::` platform functions.
- `tests/` — `test_js_engine.cpp` (`FakeHost` + `RecordingCanvas`), log, diagnostics. `make test`
  builds QuickJS once without sanitizers and our code with ASan/UBSan.
- `tests/scripts/smoke.js` + `tests/skins/panels-ui-embed` — runtime smoke (`scripts/ui-test.sh`).
- The Panels UI wizard's JS layouts' scripts live in `../foo_ui_panels/src/core/skin_templates.cpp`
  (raw strings `JSNOW` now_playing, `JSPAL` lib/palette, `JSLIB` library_tree, `JSNDA`
  navidrome_artists); `tests/test_js_engine.cpp` extracts and runs them (`PANELS_UI_SRC_DIR`), so
  there is one copy and both repos test it.
- Tracks cross the SDK-free boundary as `jsp::Track` (Panel's `SdkTrack` wraps a
  `metadb_handle_ptr`); `FbMetadbHandle`/`FbMetadbHandleList` hold `TrackPtr`s. Album art:
  `Panel::album_art` (worker `album_art_manager_v2`; for the now-playing front cover first
  `now_playing_album_art_notify_manager::current()`, else it waits for that manager's notify —
  the only path that has Navidrome covers). Results go through `fb2k::inMainThread`, guarded by
  the panel's abort and the engine's `alive` token. The library tree starts from
  `fb.GetLibraryItems()` and rebuilds on the library callbacks (the library is still loading
  when a panel starts with foobar2000).
- `src/core/js_highlight.{h,cpp}` — the editors' JS tokenizer (UTF-16 spans), tested in `tests/test_js_highlight.cpp`.
- `src/core/editor_console.{h,cpp}` — the editor console's commands and watch list, tested in `tests/test_editor_console.cpp`.
- `src/core/audio_meters.{h,cpp}` — AudioWizard's real-time meters (BS.1770), tested in `tests/test_audio_meters.cpp`.
- `src/core/theme_patches.{h,cpp}` — Eole's and Georgia-ReBORN's in-memory patches, applied by `include()` and `JsEngine::load`.
- `src/core/waveform.{h,cpp}` — `WaveformBuilder` (peaks/RMS per point) and `WaveformCache`, tested in `tests/test_waveform.cpp`.
- `src/core/http_cache.{h,cpp}` — `HttpCache` and the freshness rules, tested in `tests/test_http_cache.cpp`.
- `src/web/` — the Web UI: `bridge.{h,cpp}` (SDK-free, `tests/test_web_bridge.cpp`), `page_server.{h,cpp}` (the macOS
  loopback server, SDK-free, `tests/test_page_server.cpp`), `host.{h,cpp}` (fb2k glue +
  platform hooks), `api_*.cpp` (foo_ui_webview2's methods); `src/platform/mac/mac_web.mm` and
  `src/platform/win/win_web.cpp` host it, `tests/webui/` is the test template (`make mac-vm-webui`, `win11-arm-webui`).
- `src/mcp/mcp_tools.{h,cpp}` — the MCP tools over `Panel`, settings and lifecycle; its `mcp/mcp.h` and
  `mcp/mcp_files.h` includes are foo_ui_panels' `src/mcp/` (the shared core, through `PANELS_UI_SRC`).
- `src/core/prefs_model.{h,cpp}` + `prefs_store.{h,cpp}` — the Preferences page's model and its fb2k backend;
  `src/platform/win/win_preferences.cpp`, `src/platform/mac/mac_preferences.mm` draw it.
- `src/core/ui_module.{h,cpp}` — the `jsp:ui` module source. `src/core/packages.{h,cpp}` — package zip read/install/zip,
  tested in `tests/test_packages.cpp`. `src/core/bundled_js.h` — the embedded files (`build*/generated/bundled_js.cpp`).
- `tools/fcl_extract.py` + `scripts/theme-check.sh` (`make theme-check`) — pull every Spider
  Monkey Panel (and JScript WSH Panel Mod) panel out of a Columns UI `.fcl` export and run each with `render_script`
  (`--profile`, `--properties`). Two formats: SMP 1.x binary config (version, GUID, edge style,
  properties, window placement, script) and SMP 1.6 JSON settings (a length-prefixed
  `{"id":"settings","version":"1","scriptType":N,"payload":…}`; 1 in-memory script, 3 file by
  `locationType`, 4/5 package id → `panel-NN.package`, run from the profile's packages folder).
  Panels UI's `fcl_import.cpp` reads both; a 1.6 package panel becomes a script that `include`s the
  package's `main.js`, so `package_dir` is the first evaluated file sitting in `packages/<id>/`.
- `tests/themes.tsv` + `scripts/themes-check.sh` (`make themes-check`) — other authors' themes at
  pinned commits, fetched into `build/themes/src` (never committed), run sandboxed (`fcl` through
  theme-check with the repo's packages installed, `script`, `package`, `samples` = every `samples/*/*.js` of a
  component folder with `render_script --component` as `fb.ComponentPath`, `jsp3` = the checkout copied into a
  profile, JSP3's `helpers.txt` + `samples/` (the theme's bundled `foo_jscript_panel3/` folder, else `JSP3=`, else
  the copy `make jsp3-check` left) where `%fb2k_component_path%` points; JSP3 is no longer on GitHub or
  foobar2000.org, so it's never fetched), report in
  `build/themes/report.md`. It runs third-party code, so the auto-mode classifier may stop it;
  each `render_script --sandbox` call on its own is allowed by `.claude/settings.local.json`.
- `tools/render_script.mm` (`make render`, macOS) — runs a script once on a `CGCanvas` (`--rounds`
  of pending timers, 3 by default; async loaders like Georgia-ReBORN's need ~300; `window.Reload`
  loads the script again, up to 3 times, as a first-run config write expects; `--click`s, `--art`,
  a TSV `--library`/`--navidrome`) and writes the frame as a PNG. The JS layouts' wizard previews are Panels UI's `albums.png`/`playlist.png` (demo library)
  with these renders composited in at the 1170×600 → 600×308 scale.

## Build
- `./build.sh` (`WIN_ARCH=x64|arm64ec|x86`) and `./scripts/mac-build.sh`, same toolchain, flags
  and gotchas as foo_ui_panels (its CLAUDE.md "Cross-build gotchas"; `cmake/` and
  `scripts/ucrt-arm64ec-lib.sh` are copies). `scripts/toolchain.sh` also resolves `PANELS_UI_SRC`.
- `third_party/quickjs/VERSION` would shadow `<version>` on case-insensitive file systems (macOS),
  breaking libc++: the file is `VERSION.txt`.
- QuickJS compiles as C (`qjs` static lib, `/w`/`-w`); the unit-test Windows modes pass it with
  `/Tc`.

## Runtime testing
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
- `make mac-vm-webui` / `mac-vm-webui-gf`: the Web UI as the UI module with `tests/webui` (`window.fb2k`) or
  `tests/webui-gf` (`window.gf`: gf calls, then `theme.activate` and `theme.rollback`) as its template;
  ui.module and the template setting are put back. `make win11-arm-webui` / `win11-arm-webui-gf ARCH=…` are the same
  in the Windows 11 ARM VM. Gatefold itself is tested by hand from its release zip (third-party code, never committed
  or bundled).
- `make mac-vm-navidrome` / `win11-arm-navidrome ARCH=…`: the Web UI with `tests/webui-nd` against a real Navidrome
  (`NAVIDROME_TEST_URL`, `NAVIDROME_TEST_USERNAME`, `NAVIDROME_TEST_PASSWORD`, a read-only account, kept in the owner's
  `~/.zshrc`, never committed; both VMs reach the server's LAN name through this Mac's Tailscale). foo_navidrome's server
  settings are saved as SQL before and put back after, and the waveform cache is cleared so every waveform downloads.
  The page skips six tracks every 1.5 s through Null Output, asking for each waveform as Gatefold does; the script prints
  the per-track timings and fails when the host logs `waveform decoding, N at once` with N > 1. A locked terminal-mac
  session hides the window and WebKit then pauses the page's timers, so `ui-test.sh mac-vm` refuses to start on one.
- `make mac-vm-features` / `win11-arm-features ARCH=…`: `tests/scripts/features.js` (built, git-ignored, from the
  Waveform seekbar sample + `features-hook.js`): docs files from the real component folder, `jsp:ui`, a dynamic command
  run through `RunMainMenuCommand`, `GetWaveformAsync` on the first track, the typings menu command.
- `make win11-arm-smoke ARCH=…`: same in the Windows 11 ARM VM (config via `win11-arm.sh cfg`,
  x86 in `C:\fb2k-x86`), screenshot in `build/ui-test/`.
- Panels UI only saves a window capture (`foo_ui_panels-previews/`) 60 s after a skin loads when
  nothing plays — handy for a mac screenshot without screen-recording permission.
