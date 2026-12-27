# See run.sh. SPDX-License-Identifier: GPL-3.0-or-later
import os, shutil, sqlite3, subprocess, sys, time
helper, root = sys.argv[1:3]
shutil.rmtree(root, ignore_errors=True)
data = root + "/data/porpoise"; art = data + "/home-art"; db = root + "/system_data/priv/mms/app.db"
for d in (art, os.path.dirname(db)): os.makedirs(d)
blob = open(helper, "rb").read(); mark = b"PORPOISE-TILE-HELPER-ASK-V1"
at = next(i for i in range(len(blob)) if blob[i:i + len(mark)] == mark and blob[i + len(mark):i + 1024] == bytes(1024 - len(mark)))
def start(wait=0):
    text = ("%s\n%d" % (data, wait)).encode()
    p = helper + "-run"
    if os.path.exists(p): os.remove(p)
    open(p, "wb").write(blob[:at] + text + bytes(1024 - len(text)) + blob[at + 1024:]); os.chmod(p, 0o755)
    return subprocess.Popen([p], env={"ASAN_OPTIONS": "detect_leaks=0"})
def run(wait=0):
    assert start(wait).wait(60) == 0
con = sqlite3.connect(db, isolation_level=None)
con.execute("PRAGMA journal_mode=WAL")
con.execute("CREATE TABLE tbl_contentinfo (titleId TEXT, titleName TEXT, localConceptId TEXT)")
con.execute("CREATE TABLE tbl_conceptmetadata (localConceptId TEXT PRIMARY KEY, logoImageInfo TEXT)")
def install(t, concept=None, external=False):
    con.execute("DELETE FROM tbl_contentinfo WHERE titleId=?", (t,))
    con.execute("INSERT INTO tbl_contentinfo VALUES (?,?,?)", (t, t, concept or "c" + t))
    con.execute("INSERT OR REPLACE INTO tbl_conceptmetadata VALUES (?,NULL)", (concept or "c" + t,))
    os.makedirs(root + "/user/appmeta/" + ("external/" if external else "") + t, exist_ok=True)
def logo(t): return con.execute("SELECT logoImageInfo FROM tbl_conceptmetadata m JOIN tbl_contentinfo c USING(localConceptId) WHERE titleId=?", (t,)).fetchone()[0]
def png(name, n):
    p = art + "/" + name; open(p, "wb").write(b"\x89PNG\r\n\x1a\n" + bytes([n]) * 90000); return p
def want(**kw): open(art + "/logos.txt", "w").write("".join(k + "\t" + v + "\n" for k, v in kw.items()))
def at_home(t, external=False): return root + "/user/appmeta/" + ("external/" if external else "") + t + "/logo.png"
a, b = png("a-logo.png", 1), png("b-logo.png", 2)
install("PPSA98001"); install("PPSA98002", external=True); install("PPSA01234"); install("PPSA98005", "shared"); install("PPSA07777", "shared")
con.execute("UPDATE tbl_conceptmetadata SET logoImageInfo='https://store/logo' WHERE localConceptId='cPPSA01234'")
want(PPSA98001=a, PPSA98002=b, PPSA01234=a, PPSA98005=a, PPSA98000=a, junk="x")
run()
assert logo("PPSA98001").startswith("/user/appmeta/PPSA98001/logo.png?ts="), logo("PPSA98001")
assert logo("PPSA98002").startswith("/user/appmeta/external/PPSA98002/logo.png?ts=")
assert open(at_home("PPSA98001"), "rb").read() == open(a, "rb").read() and open(at_home("PPSA98002", True), "rb").read() == open(b, "rb").read()
assert logo("PPSA01234") == "https://store/logo" and logo("PPSA98005") is None  # not ours; a concept shared with another title
first = sqlite3.connect(art + "/app.db.before-logos").execute("SELECT count(*) FROM tbl_conceptmetadata WHERE logoImageInfo LIKE '/user%'").fetchone()[0]
assert first == 0
# nothing to do: nothing changes
was = logo("PPSA98001"); time.sleep(1.1); run(); assert logo("PPSA98001") == was
# installed again: it's put back
install("PPSA98001"); shutil.rmtree(root + "/user/appmeta/PPSA98001"); os.makedirs(root + "/user/appmeta/PPSA98001")
run(); assert logo("PPSA98001").startswith("/user/appmeta/PPSA98001/logo.png")
# Porpoise itself: its logo, also when the console lists it twice, but it's never taken away
install("PPSA99764"); con.execute("INSERT INTO tbl_contentinfo VALUES ('PPSA99764','again','cPPSA99764')")
want(PPSA98001=a, PPSA99764=a); open(art + "/remove.txt", "w").write("PPSA99764\n"); run()
assert logo("PPSA99764").startswith("/user/appmeta/PPSA99764/logo.png?ts=") and logo("PPSA98001").startswith("/user/appmeta/PPSA98001/")
assert con.execute("SELECT count(*) FROM tbl_contentinfo WHERE titleId='PPSA99764'").fetchone()[0] == 2 and os.path.exists(root + "/user/appmeta/PPSA99764")
# another picture; then none
want(PPSA98001=b, PPSA98002="-"); run()
assert open(at_home("PPSA98001"), "rb").read() == open(b, "rb").read() and logo("PPSA98002") is None and not os.path.exists(at_home("PPSA98002", True))
# not a PNG: left as it is
open(art + "/bad.png", "wb").write(b"GIF89a" * 100); was = logo("PPSA98001"); want(PPSA98001=art + "/bad.png"); run()
assert logo("PPSA98001") == was and open(at_home("PPSA98001"), "rb").read() == open(b, "rb").read()
# a tile made now and installed in a moment, with the home screen busy meanwhile; a second helper leaves at once
want(PPSA98007=a); p = start(60); time.sleep(1); t = time.time(); run(60); assert time.time() - t < 2
con.execute("BEGIN IMMEDIATE"); time.sleep(3); con.execute("COMMIT"); want(PPSA98007=a, PPSA98008=b)
install("PPSA98007"); install("PPSA98008"); assert p.wait(30) == 0
assert logo("PPSA98007") and logo("PPSA98008")
# tiles taken away: ours go, with what they left behind; one made again, another's and one the console won't let go of stay
want(PPSA98007=a)
def param(t, mark="PORPOISEFWD"): open(root + "/user/appmeta/" + t + "/param.json", "w").write('{"contentId": "UP9000-%s_00-%s98020"}' % (t, mark))
def there(t): return con.execute("SELECT count(*) FROM tbl_contentinfo WHERE titleId=?", (t,)).fetchone()[0]
for t in ("PPSA98020", "PPSA98021", "PPSA98022", "PPSA98666"): install(t); param(t); os.makedirs(root + "/user/app/" + t, exist_ok=True); open(root + "/user/app/" + t + "/mount.lnk", "w").write("x")
param("PPSA98022", "SOMEONEELSE"); os.makedirs(root + "/data/homebrew/PPSA98021"); param("PPSA01234")
open(art + "/remove.txt", "w").write("PPSA98020\nPPSA98021\nPPSA98022\nPPSA01234\nPPSA98666\n../../x\nPPSA98030\n")
run()
assert not there("PPSA98020") and not os.path.exists(root + "/user/appmeta/PPSA98020") and not os.path.exists(root + "/user/app/PPSA98020")
assert there("PPSA98021") and there("PPSA98022") and there("PPSA01234") and there("PPSA98666") and os.path.exists(root + "/user/appmeta/PPSA98022/param.json")
assert open(art + "/remove.txt").read() == "PPSA98666\n"
open(art + "/remove.txt", "w").write("PPSA98021\n"); shutil.rmtree(root + "/data/homebrew/PPSA98021"); run()
assert not there("PPSA98021") and not os.path.exists(art + "/remove.txt") and logo("PPSA98007")
# no database at all, a damaged one
con.close(); os.rename(db, db + ".x"); want(PPSA98009=a); run(); open(db, "wb").write(b"SQLite format 3\0" + b"\xff" * 5000); run()
print("tile-helper: PASS"); print(open(art + "/logos-log.txt").read(), end="")
