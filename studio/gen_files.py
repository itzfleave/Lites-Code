"""Embed the Studio web files into a C++ header. usage: gen_files.py OUT.h"""
import gzip, pathlib, sys
root = pathlib.Path(__file__).resolve().parent.parent
files = [("/index.html", "studio/index.html"), ("/style.css", "studio/style.css"), ("/logo.png", "studio/logo.png"),
         ("/app.js", "studio/app.js"), ("/lang.js", "studio/lang.js"),
         ("/vs/loader.js", "third_party/monaco/loader.js.gz"),
         ("/vs/editor/editor.main.js", "third_party/monaco/editor.main.js.gz"),
         ("/vs/editor/editor.main.nls.js", "third_party/monaco/editor.main.nls.js.gz"),
         ("/vs/editor/editor.main.css", "third_party/monaco/editor.main.css.gz"),
         ("/vs/base/common/worker/simpleWorker.nls.js", "third_party/monaco/simpleWorker.nls.js.gz"),
         ("/vs/base/worker/workerMain.js", "third_party/monaco/workerMain.js.gz"),
         ("/vs/base/browser/ui/codicons/codicon/codicon.ttf", "third_party/monaco/codicon.ttf.gz")]
types = {"html": "text/html; charset=utf-8", "css": "text/css; charset=utf-8",
         "js": "application/javascript; charset=utf-8", "ttf": "font/ttf", "png": "image/png"}
with open(sys.argv[1], "w") as out:
    rows = []
    for i, (name, path) in enumerate(files):
        data = (root / path).read_bytes()
        zipped = path.endswith(".gz")
        if not zipped:
            data, zipped = gzip.compress(data, 9, mtime=0), True
        out.write("static const unsigned char F%d[] = {%s};\n" % (i, ",".join(map(str, data))))
        rows.append('{"%s", "%s", F%d, %d, true}' % (name, types[name.rsplit(".", 1)[1]], i, len(data)))
    out.write("struct StudioFile { const char* name; const char* type; const unsigned char* data; unsigned size; bool gzip; };\n")
    out.write("static const StudioFile STUDIO_FILES[] = {%s};\n" % ",".join(rows))
