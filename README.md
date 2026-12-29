# JS Panel

JavaScript panels for [foobar2000](https://www.foobar2000.org/) v2 on **Windows** (x64, x86,
ARM64) and **macOS**. A panel runs a small script that draws it and reacts to the mouse and to
playback. Its API follows **Spider Monkey Panel**, so themes that only ever ran on Windows, such
as **Eole** and **CaTRoX**, run on macOS too. It also runs **web themes** such as **Gatefold**.

Nothing else needs installing: the JavaScript engine
([QuickJS-ng](https://github.com/quickjs-ng/quickjs)) is built in.

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/santirod)

![The Eole theme running on macOS with JS Panel and Panels UI](docs/screenshots/eole-nowplaying.png)

*[Eole](https://github.com/Ottodix/Eole-foobar-theme) by Ottodix on macOS, every panel a JS Panel
([more screenshots](docs/screenshots.md)).*

## Start here

- **foobar2000** is the music player. Its window is made of *panels*: the playlist, the cover,
  the seek bar…
- **JS Panel** (this component) is a panel whose contents are a script. A *theme* such as Eole is
  a set of those scripts plus a layout that places them.
- **[Panels UI](https://github.com/santiagorod92/foo_ui_panels)** (optional) replaces the whole
  window with a skin. Full themes like Eole need it next to JS Panel.
- **[foo_navidrome](https://github.com/santiagorod92/foo_navidrome)** (optional) brings the music
  of your own Navidrome server, and scripts see it like local files.

| I want to… | Install | Follow |
|---|---|---|
| Run **Eole**, **CaTRoX** or another Columns UI theme | JS Panel + Panels UI | [Running the Eole theme](docs/themes.md#running-the-eole-theme) |
| Run **Gatefold** or another web theme | JS Panel | [Web UI](docs/web-ui.md) |
| Add one scripted panel to foobar2000's Default UI | JS Panel | [Install](#install) below |
| Run a script written for JScript Panel 3 or WSH Panel Mod | JS Panel | [JScript Panel 3](docs/themes.md#jscript-panel-3-scripts), [WSH Panel Mod](docs/themes.md#wsh-panel-mod-scripts) |
| Change a theme or write my own scripts | JS Panel | [Customizing guides](docs/README.md) |
| Have an AI assistant write and fix scripts | JS Panel | [AI assistants](docs/ai-assistants.md) |

## Install

1. Download `foo_js_panel_<version>.fb2k-component` from the
   [Releases](https://github.com/santiagorod92/foo_js_panel/releases) page. The one file works on
   every platform.
2. Double-click it (or drag it onto foobar2000) and restart foobar2000.
3. Add a panel:
   - **Windows:** *View › Layout › Enable layout editing mode*, right-click where it goes ›
     *Add New UI Element…* › **JS Panel**.
   - **macOS:** *View › Layout › Edit Layout* and add a `foo_js_panel` line.
   - **Panels UI:** `$panel(MyPanel,JS Panel,x,y,w,h)` in the skin's script.

A new panel shows a built-in sample. Right-click it to **Edit script…**, pick one of the
**Samples** (now playing, album art, playlist, seek bar, waveform, lyrics…), **Choose script
file…** or **Install from the author** one of the supported scripts and themes. Settings are in
**Preferences › Display › JS Panel**. The [user guide](docs/user-guide.md) explains each option.

### Updates

JS Panel checks for new versions once a day and asks before installing them. To check right away,
use **View › JS Panel › Check for updates...**.

## Reporting a problem

Open an [issue](https://github.com/santiagorod92/foo_js_panel/issues/new/choose) and paste the
output of **Copy Diagnostics** (*Preferences › Display › JS Panel › Diagnostics*). Personal
details are removed: your home folder becomes `~` and your user name `<user>`. When a script stops
on an error, its **Copy details** button copies a report too.

## Documentation

| Guide | What's in it |
|---|---|
| [User guide](docs/user-guide.md) | Adding panels, the script editor and console, samples, Preferences, updates |
| [Themes and scripts](docs/themes.md) | Panels UI, Eole, CaTRoX and other Columns UI themes, JScript Panel 3 and WSH Panel Mod scripts |
| [Web UI](docs/web-ui.md) | Gatefold and other web themes on Windows and macOS |
| [Customizing guides](docs/README.md) | Changing [scripts](docs/js-panel-scripts.md) and [Web UI templates](docs/web-ui-templates.md) |
| [Script API reference](docs/api.md) | Everything a script can call |
| [AI assistants (MCP)](docs/ai-assistants.md) | Letting Claude, Cursor, VS Code and others write and fix scripts |
| [Screenshots](docs/screenshots.md) | Eole, the editor and scripts on both platforms |
| [About](docs/about.md) | Roadmap and credits |
| [Development](docs/development.md) | Building from source and the test targets |

## Credits

The JavaScript engine is [QuickJS-ng](https://github.com/quickjs-ng/quickjs). The API follows
[Spider Monkey Panel](https://github.com/TheQwertiest/foo_spider_monkey_panel) by TheQwertiest.
Thanks to Ottodix (Eole), NereaFantasia (foo_ui_webview2) and DEVIROYrus (Gatefold). None of their
themes ship with JS Panel. The full list is in [About](docs/about.md#credits).

## Support

JS Panel is free and open source, and I build it in my spare time. If it's useful to you,
you can buy me a coffee on [Ko-fi](https://ko-fi.com/santirod): it helps me keep testing on every
platform, follow foobar2000 SDK updates and add what the community asks for.

## License

MIT, see [LICENSE](LICENSE).
