"""Check that Lites Studio advertises and implements the same app shortcuts."""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
APP = (ROOT / "studio" / "app.js").read_text(encoding="utf-8")
HTML = (ROOT / "studio" / "index.html").read_text(encoding="utf-8")
DOCS = (ROOT / "docs" / "STUDIO.md").read_text(encoding="utf-8")

checks = {
    "Monaco command palette binding": "['palette', 'Show all commands', M.CtrlCmd | M.Shift | K.KeyP]" in APP,
    "Monaco format binding": "['format', 'Format document', M.Shift | M.Alt | K.KeyF]" in APP,
    "Command palette global fallback": "mod && e.shiftKey && keyName === 'p'" in APP,
    "Build global fallback": "mod && e.shiftKey && keyName === 'b'" in APP,
    "Format global fallback": "e.shiftKey && e.altKey && keyName === 'f'" in APP,
    "New file global fallback": "mod && e.altKey && keyName === 'n'" in APP,
    "Open folder global fallback": "keyName === 'o') command = 'openFolder'" in APP,
    "Save global fallback": "keyName === 's') command = 'save'" in APP,
    "F8 debugger shortcut stays aligned": "['into', 'Step into', K.F8]" in APP and "['out', 'Step out', M.Shift | K.F8]" in APP,
    "UI command palette tooltip": 'title="All commands (Ctrl+Shift+P)"' in HTML,
    "UI format tooltip": 'title="Format (Shift+Alt+F)"' in HTML,
    "Docs mention command palette shortcut": "`Ctrl+Shift+P`" in DOCS,
    "Docs mention format shortcut": "`Shift+Alt+F`" in DOCS,
    "Docs mention debugger stepping": "`F8` into, `Shift+F8` out" in DOCS,
}

failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + "  " + name)
if failed:
    sys.exit(1)
print(f"{len(checks)} Studio shortcut checks passed.")
