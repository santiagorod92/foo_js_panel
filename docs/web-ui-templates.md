# Web UI templates

The Web UI replaces foobar2000's whole window with a web page: a **template**, a folder with an
`index.html` and its CSS, JavaScript and images, like any small website. Gatefold and the other
foo_ui_webview2 themes are templates. The page talks to foobar2000 through `window.fb2k`.

## Where templates live

- Each template is a folder in `webview-ui` inside the foobar2000 profile folder, with
  `index.html` directly inside (`webview-ui/my-player/index.html`).
- **Preferences › Display › JS Panel › Web UI** picks which one the Web UI loads, installs one from
  its `.zip`, or opens its folder. It shows a picture of the template: a `preview.png`, `preview.jpg`,
  `screenshot.png` or `screenshot.jpg` next to `index.html`, or, without one, a capture of the page
  taken a few seconds after it loads (once something plays, or after a minute).
- **Preferences › Display**: choose **Web UI (JS Panel)** as the user interface and restart
  foobar2000 to use it.
- **Preferences › Display › JS Panel › Code** edits the template's files. **Save** reloads the page
  at once, so you see each change straight away.

## Talking to foobar2000

| Line | What it does |
|---|---|
| `await fb2k.invoke('playback.playOrPause')` | Runs a command. Every call returns a Promise of an object with `success` plus the answer's fields. |
| `const r = await fb2k.invoke('playback.getCurrentTrack')` | `r.found` is false when nothing plays; otherwise `r.track` has `title`, `artist`, `album`, `date`, `genre`, `duration` (seconds), `handle`… |
| `(await fb2k.invoke('playback.getState')).state` | `'playing'`, `'paused'` or `'stopped'`. |
| `fb2k.invoke('playback.next')`, `'playback.previous'`, `'playback.stop'` | Transport. |
| `fb2k.invoke('playback.setVolume', { volume: 50 })` | Commands with arguments take them as an object (here the volume, 0–100). |
| `fb2k.invoke('titleformat.eval', { pattern: '%codec% %bitrate%' })` | Any titleformat expression, for the playing track. |
| `const off = fb2k.on('playback:trackChanged', (track) => …)` | Listens to an event; call `off()` to stop listening. |
| `'playback:stateChanged'`, `'playback:time'`, `'playback:stopped'`, `'playback:volumeChanged'` | Other events: the new state, the position once a second, a stop (with its `reason`), the volume. |
| `` `fb2k://artwork/?path=${encodeURIComponent(track.handle)}&type=front&maxSize=440` `` | An image URL for a track's cover (`type`: `front`, `back`, `disc`, `artist`), usable in `<img src>` or CSS. |
| `console.log('…')` | With *View › JS Panel › Verbose logging* on, goes to `foo_js_panel.log` in the profile folder. |

The commands and events are foo_ui_webview2's: its documentation lists them all (playlists, the
library, search, queue, tags, menus, files, DSP, output devices…). A template whose
`gatefold.json` asks for Gatefold's component gets Gatefold's own `window.gf` instead.

## Example: a small player of your own

Three files in `webview-ui/my-player/`: the page, its look and its behaviour. It shows the cover,
the title, the artist and album, a progress bar and three buttons.

**index.html**

```html
<!doctype html>
<html>
<head>
<meta charset="utf-8">
<title>My player</title>
<link rel="stylesheet" href="style.css">
</head>
<body>
<main class="player">
  <img id="cover" alt="">
  <div class="info">
    <h1 id="title">Nothing playing</h1>
    <p id="artist"></p>
    <div class="bar"><div id="progress"></div></div>
    <div class="buttons">
      <button id="prev">⏮</button>
      <button id="play">▶</button>
      <button id="next">⏭</button>
    </div>
  </div>
</main>
<script type="module" src="player.js"></script>
</body>
</html>
```

| Part | Explanation |
|---|---|
| `<link rel="stylesheet" href="style.css">` | Loads the look from the file next to it (paths are relative to the template folder). |
| `id="cover"`, `id="title"`… | Names the script uses to find each element and fill it in. |
| `<script type="module" src="player.js">` | The behaviour. `type="module"` allows `await` at the top level of the script. |

**style.css**

```css
:root {
  --bg: #18191e;
  --text: #f0f0f5;
  --muted: #a0a5af;
  --accent: #e6783c;
  --radius: 12px;
}
body { margin: 0; height: 100vh; display: grid; place-items: center; background: var(--bg); color: var(--text); font: 14px system-ui, sans-serif; }
.player { display: flex; gap: 24px; align-items: center; }
#cover { width: 220px; height: 220px; border-radius: var(--radius); object-fit: cover; background: #2a2c33; }
h1 { margin: 0 0 4px; font-size: 26px; }
#artist { margin: 0 0 16px; color: var(--muted); }
.bar { width: 320px; height: 4px; border-radius: 2px; background: #34373f; overflow: hidden; }
#progress { width: 0; height: 100%; background: var(--accent); }
.buttons { display: flex; gap: 8px; margin-top: 16px; }
button { width: 48px; height: 48px; border: 0; border-radius: var(--radius); background: #34373f; color: var(--text); font-size: 18px; cursor: pointer; }
button:hover { background: var(--accent); }
```

| Part | Explanation |
|---|---|
| `:root { --bg: …; --accent: …; }` | The palette as CSS variables. Change these five lines to restyle everything: `--accent` colours the progress and the buttons under the mouse, `--radius` rounds the cover and the buttons. |
| `display: grid; place-items: center` | Centres the player in the window. |
| `object-fit: cover` | Fills the square with the cover without stretching it. |
| `#progress { width: 0 }` | The played part of the bar; the script sets its width. |

**player.js**

```js
const $ = (id) => document.getElementById(id);
let duration = 0;

function showTrack(track) {
  $('title').textContent = track ? track.title : 'Nothing playing';
  $('artist').textContent = track ? [track.artist, track.album].filter(Boolean).join(' · ') : '';
  duration = track ? track.duration : 0;
  $('cover').src = track ? `fb2k://artwork/?path=${encodeURIComponent(track.handle)}&type=front&maxSize=440` : '';
}

function showState(state) {
  $('play').textContent = state === 'playing' ? '⏸' : '▶';
}

function showPosition(position) {
  $('progress').style.width = duration > 0 ? `${(100 * position) / duration}%` : '0';
}

$('prev').onclick = () => fb2k.invoke('playback.previous');
$('play').onclick = () => fb2k.invoke('playback.playOrPause');
$('next').onclick = () => fb2k.invoke('playback.next');

fb2k.on('playback:trackChanged', (track) => showTrack(track));
fb2k.on('playback:stateChanged', (e) => showState(e.state));
fb2k.on('playback:time', (e) => showPosition(e.position));
fb2k.on('playback:stopped', (e) => {
  if (e.reason === 'starting_another') return;
  showTrack(null);
  showState('stopped');
  showPosition(0);
});

const now = await fb2k.invoke('playback.getCurrentTrack');
showTrack(now.found ? now.track : null);
showState((await fb2k.invoke('playback.getState')).state);
showPosition((await fb2k.invoke('playback.getPosition')).position);
console.log('my-player: ready, playing ' + (now.found ? now.track.title : 'nothing'));
```

| Part | Explanation |
|---|---|
| `showTrack`, `showState`, `showPosition` | Each puts one piece of information on the page. |
| `[track.artist, track.album].filter(Boolean).join(' · ')` | Joins artist and album, leaving out an empty one. |
| `$('prev').onclick = () => fb2k.invoke('playback.previous')` | Each button runs a foobar2000 command. |
| `fb2k.on('playback:trackChanged', …)` | Keeps the page up to date: a new track, play/pause, the position once a second. |
| `e.reason === 'starting_another'` | A stop that is only the switch to the next track; the page keeps showing the track until the new one arrives. |
| `await fb2k.invoke('playback.getCurrentTrack')` | When the page opens, shows what is already playing instead of waiting for the next event. |

To try it: create `webview-ui/my-player` in the profile folder with the three files, pick
**my-player** in **Preferences › Display › JS Panel › Web UI**, and choose **Web UI (JS Panel)**
as the user interface.

## Changing Gatefold (or another theme)

Gatefold has many options in its own **Settings** (theme, colours from the cover, fonts, sizes):
use those first. For anything more, keep your changes in a stylesheet of your own instead of
editing Gatefold's files, so they're easy to find again after an update:

1. In the template's `css` folder, create `custom.css`. You can do it from the **Code** tab's folder
   (**Web UI › Open Folder**), then reopen Preferences so the new file shows in the list.
2. In `index.html`, after the line `<link rel="stylesheet" href="css/islands.css">`, add:

   ```html
   <link rel="stylesheet" href="css/custom.css">
   ```

3. Put your changes in `custom.css`. Gatefold sizes everything through CSS variables, so a few
   lines go a long way:

   ```css
   :root {
     --side-w: 280px;
     --bar-h: 104px;
     --r: 14px;
     --r-lg: 22px;
     --fs-hero: 60px;
   }
   ```

| Variable | What it changes |
|---|---|
| `--side-w` | Width of the left sidebar (Gatefold's default: 236px). |
| `--bar-h` | Height of the player bar at the bottom (92px). |
| `--tb-h` | Height of the title bar (46px). |
| `--r-sm`, `--r`, `--r-lg` | Corner rounding of small, normal and large elements (6, 10, 16px). |
| `--fs-hero` | Size of the big headline on Home (52px); `--fs`, `--fs-lg`, `--fs-xl` are the body and heading sizes. |
| `--font-ui`, `--font-display` | The fonts for text and for headlines. |

Gatefold's accent colour comes from the playing cover, and its own scripts set the text sizes from
Settings, so change those in Settings rather than in CSS.

When Gatefold updates itself, its folder is replaced (the previous one is kept as `.gatefold.old`
in `webview-ui`): copy `custom.css` back and add the `<link>` line again.
