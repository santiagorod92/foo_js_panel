# JS Panel scripts

A JS Panel runs one JavaScript file. The script draws the panel, reacts to the mouse and the
keyboard, and follows playback, all through the same API as Spider Monkey Panel, so its scripts,
samples and tutorials work here too. The full list of objects and functions is the README's
[What's implemented](../README.md#whats-implemented).

## How a script works

foobar2000 calls functions with known names when something happens. You only write the ones you
need:

| Function | When it's called |
|---|---|
| `on_paint(gr)` | The panel must be drawn. `gr` is the canvas; everything you draw happens here. |
| `on_size(w, h)` | The panel changed size (`window.Width`, `window.Height` always hold it too). |
| `on_mouse_lbtn_up(x, y)` | Left click released at `x`, `y` (panel pixels). Also `on_mouse_move`, `on_mouse_leave`, `on_mouse_wheel(step)`, `on_mouse_rbtn_up`… |
| `on_playback_new_track(handle)` | A new track starts. |
| `on_playback_time(seconds)` | Once a second while playing. |
| `on_playback_pause(paused)`, `on_playback_stop(reason)`, `on_playback_seek(time)` | Pause, stop, seek. |
| `on_key_down(vk)` | A key, as a Windows key code (also on macOS). |

Nothing is redrawn by itself: after changing what the panel shows, call `window.Repaint()`, and
foobar2000 calls `on_paint` again.

## Basic lines

| Line | What it does |
|---|---|
| `function RGB(r, g, b) { return 0xff000000 \| (r << 16) \| (g << 8) \| b; }` | Colours are numbers `0xAARRGGBB`. This helper builds an opaque one from red, green and blue (0–255). |
| `const font = gdi.Font('Segoe UI', 16, 1);` | A font: face, size in pixels, style (0 normal, 1 bold, 2 italic, 3 bold italic). Segoe UI maps to the system font on macOS. |
| `const title = fb.TitleFormat('%title%');` | A titleformat expression, the same language as foobar2000's columns. `title.Eval()` gives the playing track's text (or the focused one when stopped). |
| `gr.FillSolidRect(x, y, w, h, colour);` | A filled rectangle. |
| `gr.FillRoundRect(x, y, w, h, 8, 8, colour);` | A rounded one (the two 8s are the corner radii). |
| `gr.DrawRect(x, y, w, h, 1, colour);` | An outline 1 pixel wide. |
| `gr.GdiDrawText(text, font, colour, x, y, w, h, flags);` | Text in a box. Flags: `0x1` centred, `0x2` right, `0x4` vertically centred, `0x20` one line, `0x8000` "…" when it doesn't fit. Add them with `\|`. |
| `gr.DrawImage(img, x, y, w, h, 0, 0, img.Width, img.Height);` | Draws an image (album art, a file loaded with `gdi.Image(path)`) scaled into the box. |
| `fb.IsPlaying`, `fb.IsPaused`, `fb.PlaybackTime`, `fb.PlaybackLength` | Playback state; set `fb.PlaybackTime` to seek. |
| `fb.PlayOrPause()`, `fb.Next()`, `fb.Prev()`, `fb.Stop()` | Transport. |
| `fb.RunMainMenuCommand('View/Console')` | Any main menu command by its path. |
| `window.GetProperty('Name', 'default')` | A setting saved for this script, so users can change it without editing code. |
| `window.SetInterval(fn, 1000)` | Calls `fn` every second (`setTimeout` and `setInterval` work too). |
| `console.log('text')` | Prints to the console of *Edit script…* and to the foobar2000 console. |

## Example 1: a now-playing card

The title, the artist and album, and a progress bar you can click to seek. Clicking anywhere
else plays or pauses.

```js
window.DefineScript('Now playing card', { author: 'me' });

function RGB(r, g, b) { return 0xff000000 | (r << 16) | (g << 8) | b; }

const colours = {
    background: RGB(24, 25, 30),
    title: RGB(240, 240, 245),
    artist: RGB(160, 165, 175),
    bar: RGB(52, 55, 64),
    accent: RGB(230, 120, 60),
};
const titleFont = gdi.Font('Segoe UI', 20, 1);
const artistFont = gdi.Font('Segoe UI', 14, 0);
const title = fb.TitleFormat('%title%');
const artist = fb.TitleFormat('[%artist%][  ·  %album%]');
const DT_SINGLELINE = 0x20, DT_END_ELLIPSIS = 0x8000;

function on_paint(gr) {
    const w = window.Width, h = window.Height;
    gr.FillSolidRect(0, 0, w, h, colours.background);
    if (!fb.IsPlaying) {
        gr.GdiDrawText('Nothing playing', titleFont, colours.artist, 16, 16, w - 32, 30, DT_SINGLELINE);
        return;
    }
    gr.GdiDrawText(title.Eval(), titleFont, colours.title, 16, 16, w - 32, 30, DT_SINGLELINE | DT_END_ELLIPSIS);
    gr.GdiDrawText(artist.Eval(), artistFont, colours.artist, 16, 48, w - 32, 22, DT_SINGLELINE | DT_END_ELLIPSIS);
    const barW = w - 32;
    gr.FillSolidRect(16, h - 20, barW, 4, colours.bar);
    if (fb.PlaybackLength > 0)
        gr.FillSolidRect(16, h - 20, Math.round(barW * fb.PlaybackTime / fb.PlaybackLength), 4, colours.accent);
}

function on_mouse_lbtn_up(x, y) {
    if (y > window.Height - 30 && fb.PlaybackLength > 0)
        fb.PlaybackTime = fb.PlaybackLength * Math.min(1, Math.max(0, (x - 16) / (window.Width - 32)));
    else
        fb.PlayOrPause();
}

function on_playback_new_track() { window.Repaint(); }
function on_playback_stop() { window.Repaint(); }
function on_playback_pause() { window.Repaint(); }
function on_playback_time() { window.Repaint(); }
function on_playback_seek() { window.Repaint(); }
```

What each part does:

| Part | Explanation |
|---|---|
| `window.DefineScript(…)` | Names the script (shown in diagnostics and menus). Optional. |
| `const colours = {…}` | All colours in one place: change these to restyle the card. |
| `gdi.Font(…)`, `fb.TitleFormat(…)` | Created once, at the top, not inside `on_paint` (that runs many times a second). |
| `'[%artist%][  ·  %album%]'` | Square brackets hide a part when its field is empty, so a track without an album shows just the artist. |
| `if (!fb.IsPlaying) { …; return; }` | Draws the stopped state and stops there. |
| `w - 32` | Leaves a 16-pixel margin on each side. |
| `barW * fb.PlaybackTime / fb.PlaybackLength` | How much of the bar is played. |
| `y > window.Height - 30` | A click near the bottom seeks: the click's position across the bar becomes the time. `Math.min`/`Math.max` keep it between the start and the end. |
| `on_playback_…() { window.Repaint(); }` | Redraw when the track, the state or the time changes. |

To try it: right-click a JS Panel › **Edit script…**, replace the text with the script and press
**OK**. Or save it as `card.js` and use **Choose script file…**.

## Example 2: transport buttons that light up

Three buttons centred in the panel, highlighted under the mouse. The highlight colour is a
setting users can change.

```js
function RGB(r, g, b) { return 0xff000000 | (r << 16) | (g << 8) | b; }

const accent = window.GetProperty('Accent colour (r,g,b)', '230,120,60').split(',').map(Number);
const colours = { background: RGB(24, 25, 30), normal: RGB(52, 55, 64), hover: RGB(accent[0], accent[1], accent[2]), text: RGB(240, 240, 245) };
const font = gdi.Font('Segoe UI Symbol', 18, 0);
const DT_CENTER = 0x1, DT_VCENTER = 0x4, DT_SINGLELINE = 0x20;

const buttons = [
    { label: '⏮', run: () => fb.Prev() },
    { label: () => (fb.IsPlaying && !fb.IsPaused ? '⏸' : '▶'), run: () => fb.PlayOrPause() },
    { label: '⏭', run: () => fb.Next() },
];
let hovered = -1;

function layout() {
    const size = Math.min(48, window.Height - 8), gap = 8;
    const total = buttons.length * size + (buttons.length - 1) * gap;
    let x = Math.floor((window.Width - total) / 2);
    const y = Math.floor((window.Height - size) / 2);
    return buttons.map(() => { const r = { x, y, w: size, h: size }; x += size + gap; return r; });
}

function hit(x, y) {
    return layout().findIndex((r) => x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h);
}

function on_paint(gr) {
    gr.FillSolidRect(0, 0, window.Width, window.Height, colours.background);
    layout().forEach((r, i) => {
        gr.FillRoundRect(r.x, r.y, r.w, r.h, 8, 8, i === hovered ? colours.hover : colours.normal);
        const label = typeof buttons[i].label === 'function' ? buttons[i].label() : buttons[i].label;
        gr.GdiDrawText(label, font, colours.text, r.x, r.y, r.w, r.h, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    });
}

function on_mouse_move(x, y) {
    const i = hit(x, y);
    if (i !== hovered) { hovered = i; window.Repaint(); }
}

function on_mouse_leave() { hovered = -1; window.Repaint(); }

function on_mouse_lbtn_up(x, y) {
    const i = hit(x, y);
    if (i >= 0) buttons[i].run();
}

function on_playback_pause() { window.Repaint(); }
function on_playback_starting() { window.Repaint(); }
function on_playback_stop() { window.Repaint(); }
```

| Part | Explanation |
|---|---|
| `window.GetProperty('Accent colour (r,g,b)', '230,120,60')` | Reads the saved setting, or saves the default the first time. Settings live in `foo_js_panel/properties/` in the profile folder; a script can show them with `window.ShowProperties()`. |
| `buttons = [{ label, run }]` | Each button is a label and what it does. Add a fourth (`{ label: '⏹', run: () => fb.Stop() }`) and the layout makes room for it. |
| `label: () => …` | A label that changes: play or pause, depending on the state. |
| `layout()` | Works out each button's rectangle from the panel's size, so it adapts when the panel is resized. |
| `hit(x, y)` | Which button is under the mouse (`-1`: none). |
| `if (i !== hovered)` | Only redraws when the highlighted button changes, not on every mouse move. |

## Changing an existing theme

Most themes keep their colours, fonts and sizes near the top of a file, or in settings:

1. **Preferences › Display › JS Panel › Code**, pick the panel's file (the list shows each panel
   by name, then the files it includes).
2. Look for `RGB(`, `gdi.Font(` or a `colours`/`theme` object, and change the numbers. Many
   themes (Eole, CaTRoX, Georgia-ReBORN) also have their own options in the panel's right-click
   menu: try those first, since they survive updates.
3. Press **Save**: the panel reloads. If the script stops with an error, the panel shows the
   message and its line; fix it or press **Revert**.

## When something goes wrong

- A script error stops the script and the panel paints the error with the file and line.
  *Edit script…* opens on that line, and its console shows `console.log` output and lets you run
  code in the live panel (`fb.Volume`, `window.Width`, your own variables).
- *View › JS Panel › Verbose logging* writes more to `foo_js_panel.log` in the profile folder.
- *View › JS Panel › Write API typings for code editors* gives VS Code autocompletion for the whole
  API.
