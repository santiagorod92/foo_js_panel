# About JS Panel

Where the project stands, what's next, and the work it builds on.

## Roadmap

### Done

- **Engine and panel:** scripts run in the same panel on Windows and macOS, in Default UI, Columns UI
  and Panels UI.
- **Spider Monkey Panel compatibility:** the 23 samples Spider Monkey Panel 1.6 ships (`basic`,
  JS Smooth, JSPlaylist) run unchanged, and so do JScript Panel 3 and WSH Panel Mod scripts, with
  stand-ins for the `ActiveXObject`s Windows themes create.
- **Themes:** Eole, CaTRoX and other Columns UI layouts imported from Panels UI's menu, font
  substitution on macOS, a samples gallery, and scripts installed straight from their authors
  (see [Themes](themes.md)).
- **Panels UI bridge:** scripts read and write skin variables and run skin actions, skins send
  messages to scripts, and `panel.<name>.windowless = 1` draws a panel into Panels UI's own frame.
- **Navidrome:** the server's library, artist info, search and lyrics, through foo_navidrome.
- **Beyond Spider Monkey Panel:** waveforms, the `jsp:ui` widgets, ES modules, `fetch`, typings and
  completion for writing scripts, package `.zip` import and export, and an MCP server for AI
  assistants.
- **Web UI:** Gatefold and foo_ui_webview2 themes as the user interface on Windows and macOS, and the
  Web Panel element for layouts (see [Web UI](web-ui.md)).
- **Updates:** new releases of JS Panel, Panels UI and Navidrome install from inside foobar2000.

### Under consideration

Ideas, in rough order, with no promised dates:

1. A real-time audio API for scripts: spectrum, oscilloscope samples and channel levels, with a
   sample that uses it.
2. Typings with real types instead of `any`.
3. Full-track analysis for Georgia-ReBORN's Audio Wizard (`PLR`, `PureDynamics`, `StereoWidth`,
   waveforms), which answers 0 or nothing today.
4. SVG and animated images in `gdi`.
5. More `jsp:ui` widgets: a virtual list, a text field, tabs.
6. Background workers, so heavy scripts don't hold up the interface.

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
