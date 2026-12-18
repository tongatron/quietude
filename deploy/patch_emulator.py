#!/usr/bin/env python3
"""Make the browser emulator embed-only.

The home page embeds /emulator/?embed=1 in an iframe. The emulator's own page (tabs Emulator / Install / Rescue)
is foma's (web/), which is not ours to edit, so the site must not show it. Run this on the built copy
(build/web/index.html, or the deployed emulator/index.html) after every build and before publishing:
opened without ?embed=1, the page sends the visitor to the home. Safe to run twice.

    python3 deploy/patch_emulator.py build/web/index.html
"""
import sys

OLD = 'if (/[?&]embed\\b/.test(location.search)) document.documentElement.classList.add("embed")'
NEW = 'if (!/[?&]embed\\b/.test(location.search)) location.replace("/"); else document.documentElement.classList.add("embed")'

path = sys.argv[1]
s = open(path, encoding="utf-8").read()
if NEW in s:
    print("already patched:", path)
elif OLD in s:
    open(path, "w", encoding="utf-8").write(s.replace(OLD, NEW))
    print("patched:", path)
else:
    sys.exit("the embed line was not found in " + path + ": foma's page changed, look at it")
