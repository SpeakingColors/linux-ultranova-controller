#!/usr/bin/env python3
"""Puts the pages of docs/mockups into the single file docs/mockup/index.html (works offline, one file to open)."""
import json, os
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); p = root + "/docs/mockup/index.html"; s = open(p, encoding="utf-8").read()
mark = 'type="application/json">'; a = s.index(mark) + len(mark); b = s.index("</script>", a); d = json.loads(s[a:b])
for k in d["pages"]:
    t = open("%s/docs/mockups/%s.dc.html" % (root, k), encoding="utf-8").read(); d["pages"][k] = "\n".join(l for l in t.split("\n") if "fonts.googleapis.com" not in l)
for k in d["js"]: d["js"][k] = open(root + "/docs/mockups/" + k, encoding="utf-8").read()
open(p, "w", encoding="utf-8").write(s[:a] + json.dumps(d, ensure_ascii=False).replace("<!", "\\u003c!").replace("</", "\\u003c/").replace("<s", "\\u003cs") + s[b:])
