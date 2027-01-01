---
paths:
  - "src/core/disk_store.*"
  - "src/core/http_cache.*"
  - "src/core/waveform.*"
  - "src/web/api_audio.cpp"
  - "src/web/pool.*"
  - "src/core/image_cache.h"
  - "tests/test_http_cache.cpp"
  - "tests/test_waveform.cpp"
  - "tests/test_disk_store.cpp"
  - "tests/test_pool.cpp"
  - "tests/test_image_cache.cpp"
---

# Caches and waveforms

- **Waveforms:** `utils.GetWaveformAsync` → `JsHost::waveform`; `Panel::waveform` decodes on a detached thread
  (`input_entry::g_open_for_decoding`, `input_flag_simpledecode`, the panel's abort) into `WaveformBuilder`
  (`waveform.cpp`, SDK-free: fixed-size blocks of ~points×4, merged into points at the end, so a wrong length still fills
  every point). `audio_sample` is `double` on Windows, so chunks are copied to `float`.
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
- **Art/image fetch pool:** `serve_artwork` and `serve_image_file` (`host.cpp`) post to `web::Pool` (`pool.cpp`,
  SDK-free, tested in `tests/test_pool.cpp`: a bounded worker pool, `clamp_workers(hardware_concurrency, 2, 6)`
  workers) instead of a detached thread each. A cold album grid asks for one cover per tile at once; unbounded
  that stormed Navidrome and spawned a thread per request. The pool is a leaked singleton (its workers are reclaimed
  at process exit, like the detached threads were), so nothing joins during fb2k shutdown. Results still hop to the
  main thread through `post`.
- **Shared image decode cache:** `gdi.Image(path)` looks a decoded `pui::gfx::ImagePtr` up in a
  process-wide `ImageCache` (`image_cache.h`, SDK-free LRU template, tested in
  `tests/test_image_cache.cpp`) keyed by path + `file_stamp` (size + mtime), so the same theme asset
  loaded by several panels, or after a reload, decodes once (64 MB / 256 entries, no single image
  over 16 MB). Safe to share because a `GdiBitmap`'s `image` is immutable: every edit materialises a
  per-bitmap `px` copy (`pixels_of`) and resets `image`, so the cached source is only ever read. It
  holds platform bitmaps, so `clear_image_cache()` runs in the Windows `on_quit` **before**
  `platform_images_shutdown()`; freeing a `Gdiplus::Bitmap` after `GdiplusShutdown` would crash. The
  cache is a plain static (not leaked): tests destroy it cleanly, and the quit clear empties it first.
- **Waveforms of Navidrome tracks read the whole file:** a server transcode (`format=mp3&maxBitRate=96`) was tried
  and dropped: Navidrome runs ffmpeg as it streams, and on the owner's server a FLAC's waveform took 35.7 s that way
  against 16–21 s for the whole file. The waveform cache already makes it a one-time cost per track.
