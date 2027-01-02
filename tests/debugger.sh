#!/bin/sh
# The debug build pauses at a breakpoint and reports variables.
set -e
cd "$(dirname "$0")/.."
T=$(mktemp -d)
printf 'var.a = 2\nvar.b = var.a * 21\nshow var.b\n' > "$T/d.li"
cat > "$T/drive.py" <<'PY'
import json, os, subprocess, sys, time, urllib.error, urllib.request, urllib.parse
lites, src = sys.argv[1], sys.argv[2]
p = subprocess.Popen([lites, "studio", src], stdout=subprocess.PIPE, text=True,
                     env=dict(os.environ, LITES_STUDIO_NOWINDOW="1"))
try:
    p.stdout.readline(); url = p.stdout.readline().strip()
    base = url.split("/#")[0]; token = url.split("token=")[1].split("&")[0]
    def api(name, body=b"", **q):
        u = base + "/api/" + name + "?" + urllib.parse.urlencode({"token": token, **q})
        return json.load(urllib.request.urlopen(urllib.request.Request(u, data=body, method="POST")))
    r = api("run", path=src, debug="1", stop="0", breaks="d.li:3"); assert r["error"] is None, r
    err = ""
    for _ in range(100):
        time.sleep(0.05); err += api("poll")["err"]
        if "\n" in err: break
    state = json.loads(err.split("\x1e")[1])
    assert ["b", "42"] in state["stack"][0]["vars"], state
    api("input", b"continue\n"); out = ""
    for _ in range(100):
        time.sleep(0.05); s = api("poll"); out += s["out"]
        if not s["running"]: break
    assert out.strip() == "42", out
    try: api("hello", token="x"); raise SystemExit("bad token accepted")
    except urllib.error.HTTPError: pass
    print("Debugger checks passed")
finally:
    p.kill()
PY
python3 -I "$T/drive.py" "$PWD/out/lites" "$T/d.li"
rm -rf "$T"
