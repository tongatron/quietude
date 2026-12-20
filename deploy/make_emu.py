#!/usr/bin/env python3
"""Turn foma's browser emulator into files a page can load natively (no iframe, no page of its own).

    python3 deploy/make_emu.py build/web OUT_DIR

foma's build/web holds a whole page (index.html, with the Install and Rescue tabs) plus app.js. We do not
publish that page. We publish only the scripts, the firmware and the audio worklet, and app.js is patched
so that it can live inside our own pages:
  - every id it looks up gets the prefix "emu-" (our pages have ids of their own);
  - every class it puts on the panel gets the prefix "q-" (our pages have .btn, .device, .bezel ...);
  - files are fetched next to app.js, wherever it is served from;
  - it stops renaming the document and stops toggling tabs.
The markup it expects is in docs/emu-snippet.html, the styles in docs/emu/emu.css (both ours). If foma's app.js
changes so that a patch no longer matches, this script stops with an error instead of publishing a half-patch.
"""
import re
import shutil
import sys
from pathlib import Path

src, out = Path(sys.argv[1]), Path(sys.argv[2])
js = (src / "app.js").read_text(encoding="utf-8")


def sub(old, new, count=1):
    global js
    if js.count(old) != count:
        sys.exit(f"app.js changed: expected {count} x {old!r}, found {js.count(old)}")
    js = js.replace(old, new)


sub("const $ = (id) => document.getElementById(id)", "const $ = (id) => document.getElementById('emu-' + id)\nconst BASE = new URL('.', import.meta.url).href")
for c in ("tray", "bezel", "label", "knob", "btn"):
    n = len(re.findall(rf"add\('{c}'", js))
    if not n:
        sys.exit(f"app.js changed: add('{c}' not found")
    js = js.replace(f"add('{c}'", f"add('q-{c}'")
sub("add('key white'", "add('q-key q-white'", 1)
sub("add('key black'", "add('q-key q-black'", 1)
for c in ("held", "latched", "lit"):
    if f"toggle('{c}'" not in js:
        sys.exit(f"app.js changed: toggle('{c}' not found")
    js = js.replace(f"toggle('{c}'", f"toggle('q-{c}'")
sub("line.className = 'err'", "line.className = 'q-err'")
sub("document.querySelectorAll('.tab')", "document.querySelectorAll('.emu-tab')")
sub("document.querySelectorAll('nav a')", "document.querySelectorAll('.emu-nav a')")
sub("  document.title = `${b.name || 'FM-1'} firmware`\n", "")
for f in ("build.json", "firmware.wasm", "firmware.fwsc"):
    sub(f"fetch('{f}'", f"fetch(BASE + '{f}'")
sub("addModule('worklet.js')", "addModule(BASE + 'worklet.js')")

out.mkdir(parents=True, exist_ok=True)
(out / "app.js").write_text(js, encoding="utf-8")
for f in ("fm1ota.js", "fm1pkg.js", "worklet.js", "firmware.wasm", "build.json"):
    shutil.copy(src / f, out / f)
print("wrote", out, sorted(p.name for p in out.iterdir()))
