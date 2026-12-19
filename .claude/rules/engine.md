---
paths:
  - "src/core/js_engine.*"
  - "src/core/js_api_util.h"
  - "src/core/image_ops.*"
  - "src/core/ui_module.*"
  - "src/core/bundled_js.h"
  - "cmake/embed_js.cmake"
  - "tests/test_js_engine.cpp"
  - "tests/test_image_ops.cpp"
---

# Script engine

- `src/core/js_engine.{h,cpp}` — `JsEngine` (pimpl over QuickJS): globals `window`, `fb`, `gdi`,
  `console`, `utils`, `include`; classes `GdiGraphics` (`gr`, valid only inside `on_paint`),
  `GdiFont`, `FbTitleFormat`; callback dispatch, timers, promise jobs, error capture. Everything
  fb2k/platform goes through `JsHost`. New API = a `JSCFunctionListEntry` row + function + test.
  New callbacks with plain arguments go through `JsEngine::invoke(name, {Arg…})`; small stubs
  (`CreateTooltip`, `fb.CreateProfiler`) are JS in `kPrelude`.
- **API errors are thrown with `throw_api_error()`** (`js_engine.cpp`): an `InternalError`, like SMP,
  that scripts can catch. QuickJS-ng 0.18 makes every `JS_ThrowInternalError` uncatchable (its own
  interrupt and out-of-memory errors), so the helper calls `JS_ResetUncatchableError` after throwing;
  calling `JS_ThrowInternalError` directly for an API error would make `try/catch` in scripts miss it.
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
- **Missing-API log:** `kPrelude` ends by making a `Proxy` the prototype of `fb`, `gdi`, `utils`,
  `window`, `plman`, `panelsui` and the class prototypes (`native.proto`). Its `get` only runs when a
  lookup misses, so names that exist cost nothing; PascalCase misses go through `__jsp.missing` →
  `JsHost::missing_api` (Panel logs one WARN per name, 100 at most) → `PanelInfo::missing` in Copy
  Diagnostics, with the script's dialect. `recordMissing` is off while the preludes and bundled
  imports (lodash) run. `render_script` prints them (`not implemented:`), so `make theme-check`
  shows a theme's gaps. Not mirrored in the sister repos: they have no script engine.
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
- **Profiling:** `Impl::Timed` wraps every `call()` and timer (keyed by callback name, timers as
  `timers`), minus `modalUs` (time inside `Impl::modal`); `Panel::info()` hands it with the memory to
  Copy Diagnostics (top five per panel).
- **Timers' `this`** is the global object (`timer` calls with it, the extra-arguments wrapper `apply`s it), as in
  SMP and browsers: strict-mode code passes methods (`setTimeout(this.check, …)`).
- **`FbProfiler`** is a constructor of its own (start times in a `WeakMap`) and `fb.CreateProfiler` uses the local
  binding: regorxxx wraps both, and a global that called `fb.CreateProfiler` recursed.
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
- **Dynamic main menu (SMP 1.6):** `fb.RegisterMainMenuCommand` keeps `{name, description}` per id in the engine
  (`JsEngine::menu_commands`, gone with a reload); `PanelCommands` (`mainmenu_commands_v2`, settings.cpp) builds
  *View › JS Panel › Panel commands › <window.Name>* from `Panel::live()` in `dynamic_instantiate` (duplicate names get
  ` (2)`), node GUIDs from `menu_command_guid(label, id)` so shortcuts survive restarts, and posts
  `on_main_menu_dynamic(id)` to the panel if it's still live. `RunMainMenuCommand` falls back to walking dynamic nodes.
- **Hot reload:** the engine records every file it evaluates (`source_files()`: the script, its
  `include()`s, its `@import`s, its ES `import`s); `Panel::watch_files` stamps their mtimes after each load and polls them
  on a `Surface` timer with an id no JS timer reaches (`kWatchTimer`), reloading on a change unless a
  modal call is running. Off with the *Reload scripts when their files change* toggle.
- **Hardening:** 5 s budget per call (interrupt handler), 512 MB runtime memory, 1 MB stack. A
  script error stops the script (timers killed) and the panel paints the error + stack, like SMP.
- The Panels UI wizard's JS layouts' scripts live in `../foo_ui_panels/src/core/skin_templates.cpp`
  (raw strings `JSNOW` now_playing, `JSPAL` lib/palette, `JSLIB` library_tree, `JSNDA`
  navidrome_artists); `tests/test_js_engine.cpp` extracts and runs them (`PANELS_UI_SRC_DIR`), so
  there is one copy and both repos test it.
