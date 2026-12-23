#!/usr/bin/env python3
"""The phone's Wii Remote page, into src/porpoise_phonepad.cpp.

page.html is the page as it is written; i18n/<language>.json are its texts
(i18n/en.json has every key). This puts the texts into the page and the page
into kPage, the string Porpoise serves at https://<the PS5>:8866/.

    python3 tools/phone-page/embed.py          # rewrite kPage
    python3 tools/phone-page/embed.py --out f  # just write the finished page to f
"""
import json
import pathlib
import re
import sys

here = pathlib.Path(__file__).resolve().parent
root = here.parent.parent
page = (here / "page.html").read_text(encoding="utf-8")
english = json.loads((here / "i18n" / "en.json").read_text(encoding="utf-8"))

script = page[page.index("<script"):]
# English for what the script itself says (the rest is in the page's markup).
used = {key: text for key, text in english.items() if "'" + key + "'" in script}
languages = {}
for path in sorted((here / "i18n").glob("*.json")):
    if path.stem == "en":
        continue
    texts = json.loads(path.read_text(encoding="utf-8"))
    unknown = set(texts) - set(english)
    if unknown:
        raise SystemExit(f"{path.name}: keys that en.json doesn't have: {sorted(unknown)}")
    for key, text in texts.items():
        for mark in re.findall(r"\{[a-z]\}", english[key]):
            if mark not in text:
                raise SystemExit(f"{path.name}: {key} lost {mark}")
        if text.count("<b>") != english[key].count("<b>") or text.count("</b>") != english[key].count("</b>"):
            raise SystemExit(f"{path.name}: {key} has other <b> marks than the English")
    languages[path.stem] = {key: text for key, text in texts.items() if text != english[key]}


def js(value):
    return json.dumps(value, ensure_ascii=False, separators=(",", ":")).replace("</", "<\\/")


for mark, value in (("EN", used), ("I18N", languages)):
    slot = f"/*{mark}*/{{}}/*{mark}*/"
    if page.count(slot) != 1:
        raise SystemExit(f"page.html: {slot} not found once")
    page = page.replace(slot, js(value))
if ')PAGE"' in page:
    raise SystemExit('the page has )PAGE" in it')

if "--out" in sys.argv:
    pathlib.Path(sys.argv[sys.argv.index("--out") + 1]).write_text(page, encoding="utf-8")
    print(f"page: {len(page.encode('utf-8'))} bytes, {len(languages)} languages")
    raise SystemExit

source_path = root / "src" / "porpoise_phonepad.cpp"
source = source_path.read_text(encoding="utf-8")
start = source.index('const char kPage[] = R"PAGE(') + len('const char kPage[] = R"PAGE(')
end = source.index(')PAGE";', start)
source_path.write_text(source[:start] + page + source[end:], encoding="utf-8")
print(f"kPage: {len(page.encode('utf-8'))} bytes, {len(languages)} languages")
