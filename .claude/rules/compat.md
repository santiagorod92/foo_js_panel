---
paths:
  - "src/core/js_engine.cpp"
  - "src/core/theme_patches.*"
  - "src/core/audio_meters.*"
  - "tests/test_audio_meters.cpp"
  - "tests/scripts/**"
  - "tests/themes.tsv"
  - "scripts/theme-check.sh"
  - "scripts/themes-check.sh"
  - "tools/**"
  - "third_party/smp_docs/**"
---

# Compatibility layers and themes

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
- **Eole without tools:** Panels UI's *Import Columns UI layout…* (`SKIN:IMPORT_FCL`) builds the
  skin and copies `themes/` + `wsh-data/` into the profile; JS Panel adapts Eole's files as it
  evaluates them (`patch_theme_source` in `theme_patches.cpp`: only paths under the theme's folder, each
  patch only when its anchor is found exactly once and its text isn't there yet, nothing written to
  disk). Eole branches on `window.Name`, so panels keep their FCL names. `kThemes` maps a theme folder
  (`/eole/`, `/georgia-reborn/`) to its patch table: Georgia's `CleanFilePath` split only at `\` and
  replaced `/` with `_`, which flattened macOS paths. `UIHacks.FrameStyle` ≥ 2
  runs `WINDOWSTYLE:hidetitlebar` through `panelsui`.
- **`window.IsVisible`** is the host window's visibility: Panels UI hides panels outside the
  current view without destroying them, and Eole only lets the visible one answer notifications.
- **Windows paths in scripts:** `fix_path` turns `\` into `/` off Windows for `include`,
  `gdi.Image` and the `utils` file functions (themes build paths as `fb.ProfilePath + 'a\\b.js'`).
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
- **Columns UI layout converter:** lives in Panels UI (`src/core/fcl_import.cpp`, its CLAUDE.md
  has the `.fcl` and Panel Stack Splitter formats). JS Panel's side is what the converted scripts
  call: `RefreshPSS()` / the "Panel Stack Splitter" main-menu command toggle the `pss.refresh`
  pvar through `panelsui`. Panels UI defers `SKIN:`/`WIZARD:`/`MENU` actions asked through the
  contract, so a script that switches skin is never destroyed inside its own callback.
- **`window.IsDark`:** `ui_config_manager::is_dark_mode()`, else the luminance of the system
  background colour (never the skin's: Georgia compares it with its theme and runs *View › Mode*).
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
