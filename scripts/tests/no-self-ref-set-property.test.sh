#!/usr/bin/env bash
# `obj->setProperty(name, obj->getProperty(other))` hands the object a reference into its own storage: adding a
# property can move that storage and the app crashes. Copy the value into a local first.
set -euo pipefail
cd "$(dirname "$0")/../.."
python3 - <<'PY'
import pathlib, re, sys
pattern = re.compile(r'(\w+)(?:->|\.)setProperty\([^;]*?(?<![\w.>])\1(?:->|\.)getProperty\(')
assert pattern.search('o->setProperty(id, o->getProperty(key));')
assert not pattern.search('a->setProperty(id, b->getProperty(key));')
bad = []
for root in ('Source', 'Tools', 'Tests'):
    for path in pathlib.Path(root).rglob('*'):
        if path.suffix in ('.cpp', '.h'):
            text = path.read_text(errors='ignore')
            bad += [f"{path}:{text[:m.start()].count(chr(10)) + 1}" for m in pattern.finditer(text)]
if bad:
    sys.exit("setProperty fed from the same object's getProperty (copy the value first):\n" + "\n".join(bad))
PY
