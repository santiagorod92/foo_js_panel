# About JS Panel

Where the project stands, what's next, and the work it builds on.

## Roadmap

1. **Phase 0 (this):** engine, panel on both platforms, first API slice, embedded in Panels UI.
2. **Phase 1, the Spider Monkey Panel core** (in progress, ordered by what Eole uses most): done:
   handles and lists, file info, `plman`, panel properties, `NotifyOthers`, `fb` paths, volume,
   menu commands and queries, `utils` files, the playlist and metadb callbacks, popup menus with
   the context and main menu managers, `utils.InputBox`, `window.SetCursor`, `on_key_up` /
   `on_char` / `on_focus` and the middle button, off-screen images (`gdi.CreateImage`,
   `GetGraphics`, `Resize`, `ApplyMask`, `StackBlur`, colour schemes), translucent shapes, async
   image loading, the global timers. Done: the 23 samples Spider Monkey Panel 1.6 ships (`basic`, JS Smooth, JSPlaylist) run unchanged (`make themes-check THEMES=smp-samples`).
3. **Phase 2, themes** (in progress): done: the `ActiveXObject` stand-ins above, and
   `make theme-check` to run every Spider Monkey Panel panel of a Columns UI layout export in the
   engine (with Eole's layout, 17 of its 18 panels load and paint offline; the last one needs a
   playing track), and Eole running as a Panels UI skin. Done since: any Columns UI layout
   imported from Panels UI's menu, Eole's patches applied in memory (no Python scripts any more,
   see [Running the Eole theme](themes.md#running-the-eole-theme)), font substitution on macOS, a samples
   gallery, per-panel scripts in the macOS layout, JScript Panel 3 scripts, WSH Panel Mod scripts,
   CaTRoX imported whole (Panel Stack Splitter's splitter layout, theme fonts without installing them).
4. **Panels UI bridge** (done: `panelsui` reads and writes Panels UI variables and runs its
   actions, and skins send messages and variable changes to scripts).
5. **More from foo_navidrome** (done: every track in `fb.GetLibraryItems()` and artist info with
   v3 of its library contract, the server's search with v4).
6. **JS drawn straight into Panels UI** (done: `panel.<name>.windowless = 1` in a skin draws the
   panel into Panels UI's own frame, with drag and drop and the pseudo-caption).
7. **Beyond Spider Monkey Panel** (done: waveforms read by JS Panel itself, the `jsp:ui` widgets,
   typings and completion for writing scripts, the Waveform seekbar and Lyrics samples, package
   `.zip` import and export, Spider Monkey Panel 1.6's dynamic main menu commands).
8. **Web UI** (done: foo_ui_webview2's `window.fb2k` and Gatefold's `window.gf` as a user
   interface on Windows (WebView2, x64, ARM64 and x86) and macOS, so Gatefold 1.x and 2.x run on both,
   a template installer, and the Web Panel element for Default UI, Columns UI and Panels UI layouts).

## Credits

- [QuickJS-ng](https://github.com/quickjs-ng/quickjs) (MIT), the JavaScript engine.
- The [Microsoft Edge WebView2 SDK](https://www.nuget.org/packages/Microsoft.Web.WebView2)
  (BSD-3-Clause, Copyright (C) Microsoft Corporation): its static loader is linked into the Windows
  DLLs for the Web UI.
- The API follows [Spider Monkey Panel](https://github.com/TheQwertiest/foo_spider_monkey_panel)
  by TheQwertiest, itself after WSH Panel Mod and JScript Panel. No code is taken from them.
- Thanks to [Ottodix](https://github.com/Ottodix), author of the
  [Eole](https://github.com/Ottodix/Eole-foobar-theme) theme, the target that drove much of this
  work, and to WilB for the Biography script that ships with it. Eole isn't redistributed here;
  [Running the Eole theme](themes.md#running-the-eole-theme) only imports and adapts your own copy.
- Thanks to [NereaFantasia](https://github.com/NereaFantasia), author of
  [foo_ui_webview2](https://github.com/NereaFantasia/foo_ui_webview2), whose `window.fb2k` API the
  [Web UI](web-ui.md#web-ui-gatefold-and-foo_ui_webview2-themes) speaks. It's reimplemented from its
  documentation; no code is taken from it.
- Thanks to [DEVIROYrus](https://github.com/DEVIROYrus), author of
  [Gatefold](https://github.com/DEVIROYrus/gatefold-foobar2000), the theme the Web UI was built to run
  on macOS; its `window.gf` API is followed from the theme's own code. Gatefold isn't redistributed
  here: you install your own copy from its releases.
