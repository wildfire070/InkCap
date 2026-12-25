#!/usr/bin/env python3
"""Runs the BookFusion app on the desktop against a made-up card and made-up
BookFusion answers, then checks what it sent and what it left on the card.
Usage: test_bfsync.py <runner> <app.bin> <sync.bin> <work dir> <screenshot dir>"""
import json, os, shutil, struct, subprocess, sys

RUNNER, APP, SYNC, WORK, SHOTS = map(os.path.abspath, sys.argv[1:6])
CARD, NET = WORK + "/card", WORK + "/net"
M = 0xFFFFFFFF


def std_hash(b, seed=0xC70F6907, m=0x5BD1E995):
    h, i = seed ^ len(b), 0
    while len(b) - i >= 4:
        k = struct.unpack_from("<I", b, i)[0] * m & M
        k = (k ^ k >> 24) * m & M
        h = (h * m & M) ^ k
        i += 4
    if i < len(b):
        h = (h ^ int.from_bytes(b[i:], "little")) * m & M
    h = (h ^ h >> 13) * m & M
    return h ^ h >> 15


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data if isinstance(data, bytes) else data.encode())


def s(text):
    b = text.encode()
    return struct.pack("<I", len(b)) + b


def cache(book):
    return f"{CARD}/.crosspoint/epub_{std_hash(book.encode())}"


def book_bin(sizes, titles, version=11):
    meta = s("T") + s("A") + s("en") + s("cover.jpg") + s("")
    lut = 9 + len(meta)
    spine, toc, total = [], [], 0
    for i, size in enumerate(sizes):
        total += size
        spine.append(s(f"OEBPS/ch{i}.xhtml") + struct.pack("<Ih", total, i if i < len(titles) else -1))
    for i, t in enumerate(titles):
        toc.append(s(t) + s(f"ch{i}.xhtml") + s("") + struct.pack("<Bh", 1, i))
    at, offsets = lut + 4 * (len(spine) + len(toc)), []
    for e in spine + toc:
        offsets.append(at)
        at += len(e)
    return struct.pack("<BIHH", version, lut, len(spine), len(toc)) + meta + struct.pack(f"<{len(offsets)}I", *offsets) + b"".join(spine + toc)


SIZES = [1000, 20000, 40000, 30000, 9000]
TITLES = ["Cover", "One", "Two: The Long Road to Somewhere Café", "Three"]


def add_book(path, title, number, place, remote, sizes=SIZES):
    """place: (chapter, page, pages); remote: (chapter, intra), None for none yet, or a status.
    One answer serves GET and POST here, so "none yet" is an empty 200 and not BookFusion's 404."""
    write(CARD + path, "epub")
    if number:
        write(CARD + path + ".meta.json", json.dumps({"bookfusion_id": str(number), "source": "bookfusion"}))
    if sizes:
        write(cache(path) + "/book.bin", book_bin(sizes, TITLES))
    if place:
        write(cache(path) + "/progress.bin", struct.pack("<HHHI", *place, 777))
    if number:
        base = f"{NET}/www.bookfusion.com/api/user/books/{number}/reading_position"
        if isinstance(remote, int):
            write(base, "{}")
            write(base + ".status", str(remote))
        elif remote:
            c, intra = remote
            inbook = (c + intra) / len(SIZES)
            write(base, json.dumps({"percentage": 1.5, "chapter_index": c, "page_position_in_book": inbook,
                                    "updated_at": "2026-12-19T21:49:27.000Z"}))
        else:
            write(base, "{}")
    shelf.append(f"{path}\t{title}\tAuthor\t10\n")


def highlights(entries, whole=False):
    """BookFusion's highlights, and an id for each new one. whole: it ignores pages."""
    base = f"{NET}/www.bookfusion.com/api/user/highlights"
    shutil.rmtree(base, ignore_errors=True)
    for per in (1, 2, 4, 8):
        for page in range(1, 40):
            part = entries if whole else entries[(page - 1) * per:page * per]
            write(f"{base}/search-{page}-{per}", json.dumps(part, ensure_ascii=False))
    for n in range(1, 40):
        write(f"{base}/new-{n}", json.dumps({"id": 900 + n, "quote_text": "..."}))
        write(f"{base}/{900 + n}", "{}"), write(f"{base}/{949 + n}", "{}")


MARKS = f"{NET}/www.bookfusion.com/api/user/bookmarks"


def web(*entries, deleted=(), status=None, more=()):
    """BookFusion's bookmarks: (id, title, chapter, position in book)."""
    shutil.rmtree(MARKS, ignore_errors=True)
    def page(some):
        return json.dumps([{"id": i, "title": t, "page": None, "chapter_index": c, "page_position_in_chapter": None,
                            "page_position_in_book": p, "cfi": "epubcfi(/6/18[part0008.xhtml]!/4/76/1:109)",
                            "created_at": "2026-12-20T12:14:%02d.000Z" % (i % 60),
                            "deleted_at": "2026-12-20T13:00:00.000Z" if i in deleted else None} for i, t, c, p in some], ensure_ascii=False)
    for per in (30, 15, 7, 3):
        write(f"{MARKS}/sync-{per}", page(entries[:per]))
        write(f"{MARKS}/sync-more-{per}", page(more))
        if status:
            write(f"{MARKS}/sync-{per}.status", str(status))
    for n in range(1, 70):
        write(f"{MARKS}/new-{n}", json.dumps({"id": 500 + n}))


def fresh(token=True):
    shutil.rmtree(WORK, ignore_errors=True)
    shelf.clear()
    os.makedirs(CARD + "/app")
    write(f"{NET}/www.bookfusion.com/api/user/reading/track", "{}")
    highlights([])
    web()
    if token:
        write(CARD + "/plugins/bookfusion/token.json", '{"token":"abc.def"}')


least = {}  # stack never used, by program


def run(keys, shot=None, size="480x800", now=None, app=None):
    write(CARD + "/.dessen/shelf.tsv", "".join(shelf))
    if os.path.exists(CARD + "/requests.txt"):
        os.remove(CARD + "/requests.txt")
    env = dict(os.environ, DESSEN_FS_ROOT=CARD, DESSEN_NET_ROOT=NET, DESSEN_HINTS="1", DESSEN_SCREEN=size)
    if now:
        env["DESSEN_NOW"] = str(now)
    if shot:
        os.makedirs(SHOTS, exist_ok=True)
        env["DESSEN_SNAPSHOT"] = f"{SHOTS}/{shot}.png"
    p = subprocess.run([RUNNER, app or APP], input=keys, text=True, env=env, capture_output=True, timeout=20)
    if p.returncode:
        print("runner:", p.returncode, p.stderr[-300:])
    out = p.stdout + p.stderr
    log = open(CARD + "/requests.txt").read().splitlines() if os.path.exists(CARD + "/requests.txt") else []
    if os.path.exists(CARD + "/stack.txt"):
        name = os.path.basename(app or APP)
        least[name] = min(least.get(name, 9999), int(open(CARD + "/stack.txt").read()))
        os.remove(CARD + "/stack.txt")
    return out, log


def hand(book, keys="", shot=None, size="480x800"):
    """Syncs a book as chosen in the list."""
    write(CARD + "/app/sync-book.txt", book)
    write(CARD + "/app/app.bin", "x")
    return run(keys, shot, size, app=SYNC)


def progress(path):
    b = open(cache(path) + "/progress.bin", "rb").read()
    return struct.unpack("<HHH", b[:6]), len(b)


def posted(log, part):
    return [json.loads(l.split(" ", 1)[1]) for l in log if part in l.split(" ")[0] and " " in l]


def sentMarks(log):
    return [json.loads(l.split(" ", 1)[1]) for l in log if l.split(" ")[0].endswith("/user/bookmarks")]


def check(what, ok, detail=""):
    detail = str(detail)[:700]
    global bad
    bad += not ok
    print("ok  " if ok else "FAIL", what, "" if ok else detail)


def near(a, b, by=1e-6):
    return abs(a - b) < by


shelf, bad = [], 0
A, B, C, D = "/Books/Pines - Crouch, Blake.epub", "/BookFusion/Café & Crème.epub", "/c.epub", "/d.EPUB"

# Syncing by itself, started by the firmware's events.
NOW = 1797700000
QUEUE = CARD + "/app/app-events.jsonl"


def event(name, book=A, at=NOW):
    return json.dumps({"e": name, "id": "ab-1", "ts": at, "vars": {"book": book, "percent": "40"}}) + "\n"


def auto(events, keys="", shot=None, now=NOW + 2):
    write(QUEUE, "".join(events))
    out, log = run(keys, shot, now=now, app=SYNC)
    if os.path.exists(QUEUE):
        check("the queue is taken", False)
    return log


def sync(*books, shot=None):
    """Closes each book: the requests of all."""
    return sum((auto([event("reader.exit", book)], shot=shot) for book in books), [])


# First sync: nothing there, the same place, both differ with no history, never opened.
fresh()
add_book(A, "Pines", 11, (2, 10, 40), None)
add_book(B, "Café & Crème", 12, (1, 5, 20), (1, 0.25))
add_book(C, "Undecided", 13, (1, 5, 20), (3, 0.5))
add_book(D, "Never opened", 14, None, (1, 0.2), sizes=None)
add_book("/plain.epub", "Not BookFusion", 0, (1, 1, 2), None)
out, log = run("", "list")
check("list makes no request", not log, log)
log = sync(A, B, C, D)
sent = posted(log, "/11/reading_position")
check("sent the first place", len(sent) == 1 and near(sent[0]["percentage"], (21000 + 10000) / 1000, 1e-3)
      and sent[0]["chapter_index"] == 2 and near(sent[0]["page_position_in_book"], 2.25 / 5), sent)
check("left the equal and the undecided", not posted(log, "/12/reading_position") and not posted(log, "/13/reading_position"), log)
check("no place changed", progress(A)[0] == (2, 10, 40) and progress(C)[0] == (1, 5, 20))
check("did not ask about the unopened", not any("/14/" in l for l in log), log)

# Only BookFusion moved: same chapter keeps the page count, another chapter is laid out again.
add_book(B, "Café & Crème", 12, None, (1, 0.5)); shelf.pop()
log = sync(B)
check("pulled within the chapter", progress(B) == ((1, 10, 20), 6), progress(B))
add_book(B, "Café & Crème", 12, None, (3, 0.5)); shelf.pop()
write(cache(B) + "/sections/3.bin", "old"); write(cache(B) + "/sections/1.bin", "old")
log = sync(B)
check("pulled to another chapter", progress(B) == ((3, 15, 30), 6), progress(B))
check("that chapter is laid out again", not os.path.exists(cache(B) + "/sections/3.bin") and os.path.exists(cache(B) + "/sections/1.bin"))
log = sync(B)
check("then in step", progress(B)[0] == (3, 15, 30) and not posted(log, "/12/reading_position"), log)
# Only the reader moved; then both.
write(cache(B) + "/progress.bin", struct.pack("<HHHI", 3, 20, 30, 5))
log = sync(B)
check("sent what was read here", len(posted(log, "/12/reading_position")) == 1, log)
write(cache(B) + "/progress.bin", struct.pack("<HHHI", 3, 25, 30, 5))
add_book(B, "Café & Crème", 12, None, (4, 0.1)); shelf.pop()
log = sync(B)
check("both moved: changed neither", progress(B)[0] == (3, 25, 30) and not posted(log, "/12/reading_position"), log)

# One book, by hand.
fresh()
add_book(A, "Pines", 11, (2, 10, 40), None)
add_book(B, "Café & Crème", 12, (3, 25, 30), (4, 0.1))
add_book(C, "Undecided", 13, (1, 5, 20), (3, 0.5))
add_book(D, "Never opened", 14, None, (1, 0.2), sizes=None)
out, log = hand(B, "", "conflict")
check("asking changes nothing", progress(B)[0] == (3, 25, 30) and len(log) == 2, log)
out, log = hand(B, "nc", "conflict-sent")
check("send by hand", len(posted(log, "/12/reading_position")) == 1, log)
out, log = hand(C, "", "undecided")
out, log = hand(C, "c", "undecided-used")
check("use BookFusion's by hand", progress(C)[0][0] == 3, progress(C))
out, log = hand(D, "", "unopened")

# Finished: the end screen is the last chapter, read to its end.
fresh()
add_book(A, "Pines", 11, (5, 0, 12), None)
log = sync(A)
p = posted(log, "/11/reading_position")[0]
check("finished is 100 %", near(p["percentage"], 100) and p["chapter_index"] == 4 and near(p["page_position_in_book"], 1), p)

# Every page goes there and back unchanged.
wrong = []
for page in range(0, 37, 5):
    intra = round(page / 37, 7)
    fresh()
    add_book(A, "Pines", 11, (2, 36 if page != 36 else 0, 37), (2, intra))
    hand(A, "c")
    if progress(A)[0] != (2, page, 37):
        wrong.append((page, progress(A)))
check("pages survive the trip", not wrong, wrong)

# Bookmarks: new ones once, by name or chapter; the reader's file is not touched.
fresh()
add_book(A, "Pines", 11, (2, 10, 40), None)
marks = {"bookmarks": [
    {"xpath": "/body/DocFragment[3]/body/p[2]/text().0", "percentage": 0.31, "summary": "He said \"no\" {", "si": 2, "pc": 40, "pp": 10, "vo": 99},
    {"xpath": "/body/DocFragment[2]/body/p[9]/text().0", "percentage": 0.11, "summary": "x", "name": "My \"mark\" é", "si": 1, "pc": 20, "pp": 10, "sy": True}],
    "acct": "me", "del": ["00ff00ff00ff00ff"]}
file = CARD + "/.crosspoint/bookmarks/Books_Pines - Crouch, Blake.json"
write(file, json.dumps(marks))
log = sync(A)
got = sentMarks(log)
check("both bookmarks sent", len(got) == 2, log)
if len(got) == 2:
    check("titled by chapter or name", got[0]["title"] == TITLES[2] and got[1]["title"] == 'My "mark" é', got)
    check("placed", got[0]["chapter_index"] == 2 and near(got[0]["page_position_in_chapter"], .25, 1e-5)
          and near(got[0]["page_position_in_book"], .45, 1e-5) and got[1]["chapter_index"] == 1, got)
marks["bookmarks"].append({"xpath": "/body/DocFragment[4]/body/p[1]", "percentage": 0.7, "summary": "new", "si": 3})
write(file, json.dumps(marks))
log = sync(A)
check("then only the new one", len(sentMarks(log)) == 1, log)
check("the reader's file is as it was", open(file).read() == json.dumps(marks))

# BookFusion's bookmarks: into the reader's file, once, and nothing else in it changed.
def fraction(c, intra):
    return (sum(SIZES[:c]) + intra * SIZES[c]) / sum(SIZES)
def own(c, intra, **more):
    return dict({"xpath": f"/body/DocFragment[{c + 1}]/body/p[7]/text().0", "percentage": fraction(c, intra), "summary": "s", "si": c}, **more)
def kept():
    return json.load(open(file))["bookmarks"]
fresh()
add_book(A, "Pines", 11, (2, 10, 40), None)
marks = {"bookmarks": [own(3, .402), own(2, .9, name="Mine")], "acct": "me", "del": ["00ff00ff00ff00ff"]}
write(file, json.dumps(marks))
web((70, 'Web "mark" é', 1, 1.5 / 5), (71, "Three", 3, 3.4 / 5), (72, "Ends", None, 4.5 / 5), (73, "", 2, 2 / 5), (74, "No place", None, None))
log = sync(A)
now = json.load(open(file))
got = now["bookmarks"]
check("three of BookFusion's come down", [m.get("name") for m in got] == ['Web "mark" é', "Ends", TITLES[2], None, "Mine"], got)
check("where they are there", near(got[0]["percentage"], fraction(1, .5)) and near(got[1]["percentage"], fraction(4, .5)) and got[1]["si"] == 4, got)
check("a chapter's start is inside it", fraction(2, 0) < got[2]["percentage"] < fraction(2, .001) and got[2]["si"] == 2, got)
check("without an xpath, so that nobody sends them on", all(m["xpath"] == "" for m in got[:3]), got)
check("the reader's own stay as they were", got[3:] == marks["bookmarks"] and now["acct"] == "me" and now["del"] == marks["del"], now)
check("one made on both sides is one", [p["title"] for p in sentMarks(log)] == ["Mine"], log)
check("nothing is left beside it", sorted(os.listdir(os.path.dirname(file))) == [os.path.basename(file)]
      and not [f for f in os.listdir(CARD + "/app") if f.startswith(("new-", "old-"))], os.listdir(CARD + "/app"))
text = open(file).read()
web((70, "Web", 1, 1.5 / 5), (76, "While reading", 1, 1.9 / 5))
auto([event("reader.progress")])
check("not while the book is being read", open(file).read() == text)
web((70, 'Web "mark" é', 1, 1.5 / 5), (71, "Three", 3, 3.4 / 5), (72, "Ends", None, 4.5 / 5), (73, "", 2, 2 / 5))
log = sync(A)
check("then neither side again", open(file).read() == text and not sentMarks(log), log)
now["bookmarks"] = got[1:]
write(file, json.dumps(now))
sync(A)
check("one deleted here stays deleted", kept() == got[1:], kept())
web((70, "Web", 1, 1.5 / 5), (75, "é" * 100, 0, 0.1 / 5))
sync(A)
check("a long name is cut whole", kept()[0]["name"] == "é" * 64 and len(kept()) == 5, kept()[0])

os.remove(file)
for before in (None, '{"bookmarks":[]}', '{"bookmarks":[],"acct":"me"}'):
    fresh()
    add_book(A, "Pines", 11, (2, 10, 40), None)
    write(file, before or "")
    if not before:
        os.remove(file)  # the desktop makes no folders
    web((80, "One", 1, 1.25 / 5), (81, "Two", 2, 2.25 / 5))
    sync(A)
    check(f"into {before}", [m["name"] for m in kept()] == ["One", "Two"], open(file).read())
os.rename(file, CARD + "/app/old-11.txt")
web((80, "One", 1, 1.25 / 5), (81, "Two", 2, 2.25 / 5), (82, "Three", 3, 3.25 / 5))
sync(A)
check("a run cut off half-way is made good", [m["name"] for m in kept()] == ["Three", "One", "Two"], open(file).read())
web((80, "One", 1, 1.25 / 5), (85, "Gone", 2, 2.6 / 5), deleted=(85,))
sync(A)
check("one deleted there is not added", len(kept()) == 3, kept())
fresh()
add_book(A, "Pines", 11, (2, 10, 40), None)
write(file, '{"bookmarks":[]}')
many = [(100 + i, f"Mark {i}", 2, (2 + i / 50) / 5) for i in range(45)]
web(*many[:30], more=many[30:])
log = sync(A)
check("more than a page", len(kept()) == 45, len(kept()))
check("the next asked for from where the first ended", [p.get("since") for p in posted(log, "/bookmarks/sync")] == [None, "2026-12-20T12:14:09.000Z"], posted(log, "/bookmarks/sync"))
write(file, '{"bookmarks":[]}')
os.remove(CARD + "/app/got-11.txt")
web(*[(i, n + " of a name that goes on and on and on " * 6, c, p) for i, n, c, p in many[:15]], *many[15:30])
sync(A)
check("long ones in smaller pages", len(kept()) == 15, len(kept()))
write(file, json.dumps({"bookmarks": [own(3, .5)]}))
text = open(file).read()
web(status=500)
out, log = hand(A, "c", "marks-refused")
check("refused, the rest goes on", posted(log, "/highlights/search") and open(file).read() == text and os.path.exists(CARD + "/plugins/bookfusion/token.json"), log)
web(status=401)
sync(A)
check("and the reader stays signed in", posted(sync(A), "/highlights/search"))
web()
os.path.exists(CARD + "/app/got-11.txt") and os.remove(CARD + "/app/got-11.txt")
write(file, json.dumps({"bookmarks": [own(3, i / 127) for i in range(127)]}))
web((90, "A", 1, 1.25 / 5), (91, "B", 1, 1.5 / 5))
sync(A)
check("no more than the reader takes", len(kept()) == 128, len(kept()))
write(file, "not json")
sync(A)
check("a file that is not one is left alone", open(file).read() == "not json")

# Reading time: from the first sync on, once, BookFusion books only.
def session(path, start, secs):
    return json.dumps({"doc": "0" * 32, "start": start, "secs": secs, "tz": 0, "from": 1, "to": 2, "title": "T \"x\" é", "path": path}) + "\n"
fresh()
add_book(A, "Pines", 11, (2, 10, 40), (2, .25))
write(CARD + "/plain.epub", "x")
logfile = CARD + "/.crosspoint/reading_sessions.jsonl"
text = session(A, 1700000000, 600)
write(logfile, text)
log = sync(A)
check("earlier reading is not sent", not posted(log, "/track"), log)
text += session("/plain.epub", 1797681600, 60) + session(A, 1797681600, 90) + '{"cut short": "\n' + session(A, 1797685200, 3600)
write(logfile, text)
log = sync(A)
got = posted(log, "/track")
check("sessions sent", len(got) == 1 and got[0]["records"] == [
    {"book_id": 11, "duration": 90, "logged_at": "2026-12-19T12:01:30Z", "online": True, "foreground": True},
    {"book_id": 11, "duration": 3600, "logged_at": "2026-12-19T14:00:00Z", "online": True, "foreground": True}], got)
log = sync(A)
check("sent once", not posted(log, "/track"), log)
text += "".join(session(A, 1797700000 + i * 100, 50) for i in range(19))
write(logfile, text)
log = sync(A)
check("many go in batches", [len(p["records"]) for p in posted(log, "/track")] == [8, 8, 3], log)
text += session(A, 1797800000, 50)
write(logfile, text)
write(f"{NET}/www.bookfusion.com/api/user/reading/track.status", "503")
sync(A)
os.remove(f"{NET}/www.bookfusion.com/api/user/reading/track.status")
log = sync(A)
check("a failed send is tried again", len(posted(log, "/track")) == 1, log)
write(logfile, session(A, 1797900000, 70))
log = sync(A)
check("a deleted log starts over", len(posted(log, "/track")) == 1, log)

# Signing in, and a token BookFusion refuses.
fresh(token=False)
add_book(A, "Pines", 11, (2, 10, 40), None)
auth = f"{NET}/www.bookfusion.com/api/user/auth"
write(auth + "/device", json.dumps({"device_code": "dev\"1", "user_code": "ABCD-1234", "verification_uri": "https://www.bookfusion.com/device"}))
write(auth + "/token", '{"error":"authorization_pending"}'); write(auth + "/token.status", "400")
out, log = run("cc", "sign-in")
check("waits for approval", not os.path.exists(CARD + "/app/token.json"), log)
write(auth + "/token", '{"access_token":"tok.1"}'); os.remove(auth + "/token.status")
write(CARD + "/app/sync.bin", "x")
out, log = run("ccc")
check("signs in, then syncs", json.load(open(CARD + "/app/token.json"))["token"] == "tok.1" and "sync.bin]" in out
      and open(CARD + "/app/sync-book.txt").read() == A, (out, log))
write(f"{NET}/www.bookfusion.com/api/user/books/11/reading_position.status", "401")
out, log = hand(A, "", "signed-out")
check("a refused token is dropped", not os.path.exists(CARD + "/app/token.json"))

def synced():
    """Pines in step at (2, 10, 40), as both sides agree."""
    fresh()
    add_book(A, "Pines", 11, (2, 10, 40), (2, .25))
    auto([event("reader.exit")])


def read_to(c, page, pages):
    write(cache(A) + "/progress.bin", struct.pack("<HHHI", c, page, pages, 777))


def phone_at(c, intra):
    write(f"{NET}/www.bookfusion.com/api/user/books/11/reading_position",
          json.dumps({"chapter_index": c, "page_position_in_book": (c + intra) / len(SIZES), "updated_at": "2026-12-19T21:49:27.000Z"}))


PLACE = "/11/reading_position"
fresh()
add_book(A, "Pines", 11, (2, 10, 40), None)
def events():
    return json.load(open(CARD + "/app/device.json"))["events"]


out, log = run("")
check("the reader's Sync Progress is ours from the start", set(events()) == {"reader.sync"}, events())
out, log = run("pccncnc", "automatic")
check("all three on", set(events()) == {"reader.exit", "sleep.enter", "reader.opening", "reader.sync"}
      and all(h == {"app": "sync.bin", "mode": "launch" if e in ("sleep.enter", "reader.sync") else "background",
                    "require_meta": "bookfusion_id"} for e, h in events().items()), events())
handlers = events()
for h in handlers.values(): h["mode"] = "launch"
write(CARD + "/app/device.json", json.dumps({"events": handlers}))
kept = json.load(open(CARD + "/app/settings.json")); kept["triggers"] = 1
write(CARD + "/app/settings.json", json.dumps(kept))
out, log = run("")
check("what 0.3.0 wrote goes to the background", len(events()) == 4 and events()["reader.exit"]["mode"] == "background"
      and events()["sleep.enter"]["mode"] == "launch", events())
out, log = run("pccc")
check("the first went off and on from what was saved", len(events()) == 4, events())
every = []
for i in range(3):
    out, log = run("pcnnnc", "while-reading")
    every.append(events().get("reader.progress", {}).get("every"))
check("while reading: by chapter, 5 % or 10 %", every == ["chapter", 5, 10], every)
out, log = run("pcnnnc")
check("then off", "reader.progress" not in events(), events())
out, log = run("pc" + "nc" + "nc")
check("two off leaves two", set(events()) == {"reader.exit", "reader.sync"}, events())
out, log = run("pc" + "c" + "pc")
check("none left deletes the file", not os.path.exists(CARD + "/app/device.json"))
out, log = run("")
check("and it stays off", not os.path.exists(CARD + "/app/device.json"))

for trigger in ("reader.exit", "sleep.enter"):
    synced()
    read_to(2, 20, 40)
    log = auto([event(trigger)])
    check(trigger + " sends the place", len(posted(log, PLACE)) == 1, log)
    synced()
    phone_at(3, .5)
    log = auto([event(trigger)])
    check(trigger + " takes a newer place", progress(A)[0][0] == 3 and not posted(log, PLACE), (progress(A), log))
    synced()
    log = auto([event(trigger)])
    check(trigger + " with nothing new sends nothing", not posted(log, PLACE) and progress(A)[0] == (2, 10, 40), log)

synced()
check("then the app ends by itself", len(auto([event("reader.exit")], "cc")) == 3)
synced(); read_to(2, 20, 40); phone_at(3, .5)
log = auto([event("sleep.enter"), event("reader.exit", at=NOW + 1)])
check("asleep, two new places are left alone", not posted(log, PLACE) and progress(A)[0] == (2, 20, 40), log)
log = auto([event("reader.exit")], "", "auto-conflict")
check("closing asks, and Back leaves both", not posted(log, PLACE) and progress(A)[0] == (2, 20, 40), log)
log = auto([event("reader.exit")], "nc")
check("closing can send this place", len(posted(log, PLACE)) == 1, log)
synced(); read_to(2, 20, 40); phone_at(3, .5)
auto([event("reader.exit")], "c")
check("closing can take BookFusion's", progress(A)[0][0] == 3, progress(A))

synced(); phone_at(3, .5)
log = auto([event("reader.opening")], "c", "auto-open")
check("opening can jump there", progress(A)[0][0] == 3 and not posted(log, PLACE), log)
synced(); phone_at(3, .5)
auto([event("reader.opening")], "nc")
check("opening can stay", progress(A)[0] == (2, 10, 40), progress(A))
log = auto([event("reader.opening")], "c")
check("and is not asked twice", progress(A)[0] == (2, 10, 40) and not posted(log, PLACE), log)
read_to(2, 20, 40)
log = auto([event("reader.exit")])
check("then reading on is sent", len(posted(log, PLACE)) == 1, log)
synced(); read_to(2, 20, 40)
log = auto([event("reader.opening")], "c")
check("opening does not ask about an older place", progress(A)[0] == (2, 20, 40) and not posted(log, PLACE), log)
fresh(); add_book(A, "Pines", 11, (2, 10, 40), (1, .5))
auto([event("reader.opening")], "c")
check("nor on a first sync", progress(A)[0] == (2, 10, 40), progress(A))
fresh(); add_book(A, "Pines", 11, (2, 10, 40), (3, .5))
auto([event("reader.opening")], "c")
check("but does when BookFusion is ahead", progress(A)[0][0] == 3, progress(A))

synced(); read_to(2, 20, 40)
log = auto([event("sleep.enter", at=NOW - 9000), event("reader.opening")], "c")
check("an opening after a missed sleep is an opening", not posted(log, PLACE), log)
log = auto([event("reader.exit", at=NOW - 9000)])
check("an old closing does not start a sync", not log, log)
log = auto([event("reader.exit", book="/gone.epub")])
check("nor a book that is not BookFusion's", not log, log)
fresh(token=False); add_book(A, "Pines", 11, (2, 10, 40), (2, .5))
log = auto([event("reader.exit")], "cccc")
check("nor signed out", not log, log)
synced(); read_to(2, 20, 40)
write(CARD + "/no-wifi", "")
log = auto([event("reader.exit")])
os.remove(CARD + "/no-wifi")
check("no Wi-Fi sends nothing", not log, log)
log = auto([event("reader.exit")])
check("and is not tried again at once", not log, log)
log = auto([event("sleep.enter")])
check("but is at sleep", len(posted(log, PLACE)) == 1, log)
read_to(2, 30, 40)
log = auto([event("reader.exit", at=NOW + 1000)], now=NOW + 1001)
check("and later", len(posted(log, PLACE)) == 1, log)

# While reading: sends, never moves the page, and looks at no highlight of BookFusion's.
synced(); read_to(2, 20, 40)
log = auto([event("reader.progress")])
check("while reading the place is sent", len(posted(log, PLACE)) == 1 and not posted(log, "/highlights/search"), log)
synced(); phone_at(3, .5)
log = auto([event("reader.progress")], "c")
check("and one from BookFusion is not taken", progress(A)[0] == (2, 10, 40) and not posted(log, PLACE), log)
# Sync Progress in the reader's menu is the sync screen.
synced(); phone_at(3, .5)
log = auto([event("reader.sync")], "c", "from-the-menu")
check("the menu's sync asks, and takes it", progress(A)[0][0] == 3, (progress(A), log))
# Read to its end there, begun again here.
synced(); read_to(1, 2, 40); phone_at(4, 1)
log = auto([event("reader.opening")], "c")
check("a finished book begun again is not asked about", progress(A)[0] == (1, 2, 40), progress(A))
log = auto([event("reader.exit")], "c")
check("nor thrown to its end", progress(A)[0] == (1, 2, 40) and len(posted(log, PLACE)) == 1, log)

# ---- highlights ----
CLIPS = f"{CARD}/.crosspoint/clippings/epub_{std_hash(A.encode())}.bin"
NONE = 0xFFFFFFFF
LIGHT = f"{NET}/www.bookfusion.com/api/user/highlights"
# Not shown: a script, and the line breaks' \r. "😀" is one character and two units.
BODY = "<p>It was 😀 a dark &amp; stormy<script>xyz</script> night;</p>\r\n<p>the rain fell in torrents.</p>"
CHAPTER = "<html><head><title>No</title></head><body class=\"a>b\">" + BODY + "</body></html>"
SEEN = "It was 😀 a dark & stormy night;\nthe rain fell in torrents."
UNITS = "It was 😀 a dark & stormyxyz night;\nthe rain fell in torrents."


def span(quote, text, wide):
    i = text.index(quote)
    size = lambda x: len(x.encode("utf-16-le")) // 2 if wide else len(x)
    return size(text[:i]), size(text[:i]) + size(quote)


def clip(quote, stamp, spine=2, page=10, pages=40, at=None, title="Two"):
    at = at or (NONE, NONE)
    head = struct.pack("<8HIIII", spine, page, page, pages, 0, 5, 6, 3, stamp, 99, *at) + struct.pack("<QB", 0, 1)
    b = quote.encode()
    return head + b"\0" * 65 + title.encode().ljust(48, b"\0") + struct.pack("<H", len(b)) + b


def clip_file(*clips):
    write(CLIPS, struct.pack("<BH", 4, len(clips)) + s("Pines") + s("Author") + s(A) + b"".join(clips))


def read_clips():
    """What the reader would read: its file must be exactly as long as its records."""
    b = open(CLIPS, "rb").read()
    version, count = struct.unpack_from("<BH", b)
    at, found = 3, []
    for _ in range(3):
        at += 4 + struct.unpack_from("<I", b, at)[0]
    for _ in range(count):
        f = struct.unpack_from("<8HIIII", b, at)
        n = struct.unpack_from("<H", b, at + 154)[0]
        found.append({"spine": f[0], "page": f[1], "pages": f[3], "stamp": f[8], "at": (f[10], f[11]),
                      "title": b[at + 106:at + 154].rstrip(b"\0").decode(), "text": b[at + 156:at + 156 + n].decode(), "raw": b[at:at + 156 + n]})
        at += 156 + n
    assert version == 4 and at == len(b), (version, at, len(b))
    return found


def theirs(number, quote, chapter=2, at=None, percent=31, when="2026-12-18T10:20:30.000Z"):
    return {"id": number, "quote_text": quote, "chapter_index": chapter, "position_percentage": percent, "added_at": when,
            "start_offset": at and at[0], "end_offset": at and at[1], "note": "n {", "chapter": {"id": 4}}


def sent(log):
    return [json.loads(l.split(" ", 1)[1]) for l in log if l.split(" ")[0].endswith("/user/highlights")]


def deleted(log):
    return [l.split("/")[-1].rstrip("<") for a, l in zip(log, log[1:]) if a.startswith("DELETE")]


def opened(html=True):
    synced()
    os.makedirs(os.path.dirname(CLIPS))  # the desktop makes no folders
    if html:
        write(cache(A) + "/html/2.html", CHAPTER)


opened()
q1, q2 = "😀 a dark & stormy", "rain fell"
clip_file(clip(q1, 1797600000, at=span(q1, SEEN, False)), clip('He said "no"', 1797600100, spine=1, page=0))
before = open(CLIPS, "rb").read()
log = auto([event("reader.exit")])
got = sent(log)
check("new highlights are sent", len(got) == 2, log)
if len(got) == 2:
    a, b = got if got[0]["chapter_index"] == 2 else got[::-1]
    check("with their place in BookFusion's count", (a["start_offset"], a["end_offset"]) == span(q1, UNITS, True), (a, span(q1, UNITS, True)))
    check("and what else it wants", a["book_id"] == 11 and a["quote_text"] == q1 and a["chapter_title"] == "Two" and a["chapter_path"] == ["Two"]
          and near(a["position_percentage"], 31, 1e-3) and a["color"] == "#f7ce46", a)
    check("one without a place goes without", "start_offset" not in b and b["quote_text"] == 'He said "no"', b)
check("the reader's file is as it was", open(CLIPS, "rb").read() == before)
mine = [theirs(901, q1, at=span(q1, UNITS, True)), theirs(902, 'He said "no"', 1)]
highlights(mine)
log = auto([event("reader.exit")])
check("they are sent once", not sent(log) and not deleted(log) and open(CLIPS, "rb").read() == before, log)

# One more there: it comes here, in the reader's count.
highlights(mine + [theirs(950, q2, at=span(q2, UNITS, True)), theirs(951, "Far off é", 3, (5, 14), 70)])
log = auto([event("reader.exit")])
got = read_clips()
check("new ones there come here", [c["text"] for c in got] == [q1, 'He said "no"', q2, "Far off é"], got)
check("those of ours stay to the byte", b"".join(c["raw"] for c in got[:2]) == before[-sum(len(c["raw"]) for c in got[:2]):])
if len(got) == 4:
    check("placed in the reader's count", got[2]["at"] == span(q2, SEEN, False), (got[2], span(q2, SEEN, False)))
    check("with a chapter, a time and about a page", got[2]["spine"] == 2 and got[2]["stamp"] == 1797589230 and got[2]["title"] == TITLES[2]
          and got[2]["pages"] == 100 and 24 <= got[2]["page"] <= 25, got[2])
    check("a chapter not opened yet waits", got[3]["at"] == (NONE, NONE), got[3])
write(cache(A) + "/html/3.html", "<body>1234567890123456789</body>")
log = auto([event("reader.exit")])
check("until it is", read_clips()[3]["at"] == (5, 14) and len(read_clips()) == 4, read_clips())
kept = open(CLIPS, "rb").read()
log = auto([event("reader.exit")])
check("then nothing more changes", open(CLIPS, "rb").read() == kept and not sent(log) and not deleted(log), log)
check("no file is left over", not [f for f in os.listdir(os.path.dirname(CLIPS)) if not f.endswith(".bin")] and not os.path.exists(CARD + "/app/taken.txt"),
      os.listdir(os.path.dirname(CLIPS)))

# Deleted there, then deleted here.
all4 = mine + [theirs(950, q2, at=span(q2, UNITS, True)), theirs(951, "Far off é", 3, (5, 14), 70)]
highlights([h for h in all4 if h["id"] != 902])
log = auto([event("reader.exit")])
check("deleted there goes here", [c["text"] for c in read_clips()] == [q1, q2, "Far off é"] and not sent(log) and not deleted(log), log)
clips = read_clips()
clip_file(clips[0]["raw"], clips[2]["raw"])
highlights([h for h in all4 if h["id"] in (901, 951)])
log = auto([event("reader.exit")])
check("deleted here goes there", deleted(log) == ["950"] and len(read_clips()) == 2 and not sent(log), log)

# Doubts delete nothing.
highlights([])
log = auto([event("reader.exit")])
check("an empty list deletes nothing", len(read_clips()) == 2 and not deleted(log), log)
highlights([h for h in all4 if h["id"] in (901, 951)])
write(LIGHT + "/search-1-8.status", "500")
log = auto([event("reader.exit")])
check("nor does a failed one", len(read_clips()) == 2 and not deleted(log), log)
os.remove(LIGHT + "/search-1-8.status")
os.rename(CLIPS, CLIPS + ".bak")
log = auto([event("reader.exit")])
check("a write the reader was cut off in is made whole", len(read_clips()) == 2 and not deleted(log), log)
clip_file()
gone = auto([event("reader.exit")])
check("all deleted here, all deleted there", deleted(gone) == ["951", "901"], gone)
os.remove(CLIPS)
log = auto([event("reader.exit")])
check("a lost file brings them back", len(read_clips()) == 2 and not deleted(log), log)
write(CLIPS, b"\x09\0\0")
log = auto([event("reader.exit")])
check("one of another version is left alone", open(CLIPS, "rb").read() == b"\x09\0\0" and not deleted(log) and not sent(log), log)

# Many, long, and a server without pages.
for whole in (False, True):
    opened()
    highlights([theirs(1000 + i, f"Number {i} " + "word " * (3 if whole else 150), at=(3 + i, 9 + i)) for i in range(30)], whole)
    log = auto([event("reader.exit")])
    check(f"thirty arrive, {'all at once' if whole else 'by pages'}", len(read_clips()) == 30 and len({c["text"] for c in read_clips()}) == 30, log)
    log = auto([event("reader.exit")])
    check("once", len(read_clips()) == 30 and not sent(log) and not deleted(log), log)
opened()
clip_file(*[clip(f"Mine {i} " + "long " * (i * 40), 1797600000 + i) for i in range(21)])
log = auto([event("reader.exit")])
check("many are sent", len(sent(log)) == 21 and max(len(h["quote_text"]) for h in sent(log)) <= 1200, len(sent(log)))
for n in range(1, 40):
    write(f"{LIGHT}/new-{n}.status", "422")
clip_file(clip("Refused", 5))
opened(); clip_file(clip("Refused", 5))
for n in range(1, 40):
    write(f"{LIGHT}/new-{n}.status", "422")
log = auto([event("reader.exit")])
log2 = auto([event("reader.exit")])
check("a refused one is not sent again", len(sent(log)) == 1 and not sent(log2) and len(read_clips()) == 1, (log, log2))

# An older reader's file.
opened()
text = "From version one".encode()
write(CLIPS, struct.pack("<BH", 1, 1) + s("Pines") + s("Author") + s(A) + struct.pack("<8HI", 2, 10, 10, 40, 0, 1, 2, 3, 1797600000) + b"Two".ljust(48, b"\0")
      + struct.pack("<I", len(text)) + text)
highlights([theirs(950, q2, at=span(q2, UNITS, True))])
log = auto([event("reader.exit")])
check("is read, and written as version four", [c["text"] for c in read_clips()] == ["From version one", q2] and len(sent(log)) == 1, log)

# By hand, and switched off.
opened()
clip_file(clip(q1, 1797600000, at=span(q1, SEEN, False)))
web((5, "A", 1, 1.5 / 5), (6, "B", 2, 2.5 / 5))
out, log = hand(A, "c", "highlights-only")
check("highlights only", len(sent(log)) == 1 and not posted(log, PLACE), log)
out, log = run("ppcc", "settings")
check("a setting is kept", json.load(open(CARD + "/app/settings.json"))["highlights"] == 0)
opened(); os.remove(CARD + "/app/time.txt"); write(CARD + "/app/settings.json", '{"highlights":0,"time":0,"folder":3,"author":1,"triggers":1}')
clip_file(clip(q1, 1797600000))
write(CARD + "/.crosspoint/reading_sessions.jsonl", "")
log = auto([event("reader.exit")])
check("off is off", not posted(log, "/highlights") and not os.path.exists(CARD + "/app/time.txt"), log)
out, log = hand(A, "c")
check("but by hand it still can", len(sent(log)) == 1, log)
out, log = run("ppc" + "nnnnc" + "c", "unlinked")
check("unlinking signs out for good", json.load(open(CARD + "/app/token.json")) == {"token": ""}, out[-200:])
log = auto([event("reader.exit")])
check("and nothing syncs then", not log, log)

# The library. The list starts at "Sync now", one below it; an empty card starts on it.
API = f"{NET}/www.bookfusion.com/api/user"
EPUB = b"PK\3\4" + b"x" * 3000 + b"PK\5\6" + b"\0" * 18
LINK = "https://files.test/book.epub?policy=" + "Ab9-" * 600 + "&key=END"  # over 2,000 characters, as they are
LINKED = NET + "/files.test/book.epub"


def answers(url, entries, limit=99):
    """The answer to every page of every size."""
    for per in (1, 2, 4, 8):
        for page in range(1, len(entries) // per + 2):
            write(f"{API}/{url}/search-{page}-{per}", json.dumps(entries[(page - 1) * per:page * per], ensure_ascii=False))


def remote_book(number, title, by="Somebody", fmt="EPUB", extra=""):
    return {"id": number, "description": extra, "title": title, "authors": [{"id": 9, "name": by}] if by else [], "format": fmt,
            "cover": {"url": "https://x/y.jpg", "id": 7}, "series": [{"id": 3, "title": "Not this"}]}


def offer(number, data=EPUB, link=LINK):
    write(f"{API}/books/{number}/download", json.dumps({"url": link}).replace("&", "\\u0026"))
    write(LINKED, data)


def asked(log):
    return [json.loads(l.split(" ", 1)[1]) for l in log if "/search " in l]


def library_card():
    fresh()
    books = [remote_book(21, "Dune: Part / One", "Frank Herbert"), remote_book(22, "Café & Crème", "Zoé"),
             remote_book(23, "A Paper", fmt="PDF"), remote_book(24, 'The "Quoted" One {', None)]
    books += [remote_book(30 + i, f"Book number {i} with quite a long title that will not fit in one line") for i in range(16)]
    answers("books", books)
    answers("bookshelves", [{"id": 5, "name": "Space opera", "books": {"id": 99}}, {"id": 6, "name": "Cosy"}])
    offer(21)


DUNE = CARD + "/BookFusion/Dune_ Part _ One.epub"
library_card()
out, log = run("", "empty-signed-in")
out, log = run("c", "library")
check("the library menu asks nothing", not log, log)
out, log = run("cnc", "books")
check("all books, newest first", asked(log) == [{"page": 1, "per_page": 8, "sort": "added_at-desc"}], log)
out, log = run("cnc" + "p" + "n" * 8 + "c", "books-page-2")
check("the next page", [a["page"] for a in asked(log)] == [1, 2], log)
out, log = run("cnc" + ">" + ">" + ">", "books-swiped")
out, log = run("cnc<<<", "books-last")
check("swipes to the last page, no further", [a["page"] for a in asked(log)] == [1, 2, 3], log)
out, log = run("cnnc")
check("currently reading", asked(log)[0] == {"page": 1, "per_page": 8, "sort": "last_read_at-desc", "list": "currently_reading"}, log)
got = [asked(run("c" + "n" * i + "c")[1])[0].get("list") for i in (3, 4, 5)]
check("the other lists", got == ["favorites", "planned_to_read", "completed"], got)
out, log = run("cpc", "shelves")
out, log = run("cpcc", "shelf")
check("a shelf of one's own", asked(log)[-1].get("bookshelf_id") == 5, log)
out, log = run("cpccbnc")
check("and back to the shelves", asked(log)[-1].get("bookshelf_id") == 6, log)
out, log = run('ccdune "x"\n', "search")
check("search", asked(log) == [{"page": 1, "per_page": 8, "sort": "added_at-desc", "query": 'dune "x"'}], log)

# Downloading.
os.makedirs(CARD + "/BookFusion")
out, log = run("cnccc", "downloaded")
check("the whole signed link is asked for", any(l.endswith("&key=END") and int(l.split(" ")[0]) == len(LINK) + 4 for l in log), [l[:99] for l in log])
check("the book arrived", os.path.exists(DUNE) and open(DUNE, "rb").read() == EPUB, log)
check("with its id", os.path.exists(DUNE + ".meta.json") and json.load(open(DUNE + ".meta.json")) == {"bookfusion_id": "21", "source": "bookfusion"})
out, log = run("cnccc")
check("marked as here, opens", "[launch reader /BookFusion/Dune_ Part _ One.epub]" in out and not any("fetch" in l for l in log), (out[-200:], log))
out, log = run("cncc", "book-here")
shelf.append("/BookFusion/Dune_ Part _ One.epub\tDune\tFrank Herbert\t0\n")
out, log = run("", "after-download")
out, log = run("pppcnccnnc")
check("downloads again", sum("fetch" in l for l in log) == 1, log)
library_card(); os.makedirs(CARD + "/BookFusion")
write(DUNE, "mine")
out, log = run("cnccc")
check("a book of that name is left alone", open(DUNE).read() == "mine" and os.path.exists(DUNE.replace(".epub", " (21).epub")), os.listdir(CARD + "/BookFusion"))
out, log = run("cnccc")
check("and the other is found again", "(21).epub]" in out, out[-200:])
library_card()
out, log = run("cnccc")
check("no folder: the top of the card", os.path.exists(CARD + "/Dune_ Part _ One.epub.meta.json") or os.path.exists(DUNE + ".meta.json"), log)

for name, prepare, shot in (("cut short", lambda: write(LINKED, EPUB[:2000]), "cut-short"),
                            ("refused", lambda: write(f"{API}/books/21/download.status", "403"), "refused"),
                            ("link expired", lambda: write(LINKED + ".status", "403"), "expired"),
                            ("no answer", lambda: os.remove(LINKED), "no-answer")):
    library_card(); os.makedirs(CARD + "/BookFusion")
    prepare()
    out, log = run("cnccc", shot)
    check(f"{name}: nothing kept", not os.listdir(CARD + "/BookFusion"), os.listdir(CARD + "/BookFusion"))
    out, log = run("cncccc" + "b")
    check(f"{name}: then goes on", "FAULT" not in out, out[-200:])
library_card(); os.makedirs(CARD + "/BookFusion")
write(LINKED + ".stall", "")
out, log = run("cnccc", "downloading")
out, log = run("cncccb", "stopped")
check("Back stops it, nothing kept", not os.listdir(CARD + "/BookFusion") and sum("fetch" in l for l in log) == 1, log)
out, log = run("cncnnc", "not-epub")
check("a PDF is not fetched", not any("fetch" in l for l in log), log)
write(f"{API}/books/search-1-8.status", "401")
out, log = run("cnc", "library-signed-out")
check("signed out is said and kept", not os.path.exists(CARD + "/app/token.json"))

# Where downloads go.
for folder, author, want in ((0, 0, "/Dune_ Part _ One.epub"), (1, 0, "/Frank Herbert/Dune_ Part _ One.epub"),
                             (3, 1, "/BookFusion/Frank Herbert/Dune_ Part _ One - Frank Herbert.epub")):
    library_card(); os.makedirs(os.path.dirname(CARD + want), exist_ok=True)
    write(CARD + "/app/settings.json", json.dumps({"folder": folder, "author": author}))
    out, log = run("cnccc")
    check("downloads to " + want, os.path.exists(CARD + want), log)
    write(CARD + "/app/settings.json", "{}")
    out, log = run("cnccc")
    check("and is found after a change", f"[launch reader {want}]" in out, out[-200:])
# A large one asks.
library_card(); os.makedirs(CARD + "/BookFusion")
answers("books", [dict(remote_book(21, "Dune: Part / One", "Frank Herbert"), download_size=25 << 20)])
out, log = run("cncc", "with-size")
out, log = run("cnccc", "large")
check("a large book asks first", not any("fetch" in l for l in log), log)
out, log = run("cncccnc")
check("and can be left", not any("fetch" in l for l in log), log)
out, log = run("cncccc")
check("or taken", os.path.exists(DUNE), log)
# The new copy takes the old one's place only when whole.
for data, kept in ((EPUB + b"2", EPUB + b"2"), (EPUB[:999], EPUB)):
    library_card(); offer(21, EPUB if False else data)
    write(DUNE, EPUB); write(DUNE + ".meta.json", '{"bookfusion_id":21}')
    out, log = run("cncc" + "nnc")
    # A ZIP ends with its record, so a byte after it still reads as whole.
    check("downloading again", open(DUNE, "rb").read() == kept and len(os.listdir(CARD + "/BookFusion")) == 2, os.listdir(CARD + "/BookFusion"))

# Linking a book that was there before, and unlinking it.
library_card()
shelf.append("/Mine/dune.epub\tMy Dune\tFrank Herbert\t10\n"); shelf.append(f"{C}\tOther\tX\t10\n")
write(CARD + "/Mine/dune.epub", EPUB); write(CARD + C, EPUB)
write(CARD + "/Mine/dune.epub.meta.json", '{ "other_id": "7", "n": {"bookfusion_id": 1} }')
out, log = run("cnc" + "c" + "nc", "link")
out, log = run("cnc" + "c" + "nc" + "c", "linked")
side = json.load(open(CARD + "/Mine/dune.epub.meta.json"))
check("linked, with what others keep there", side == {"bookfusion_id": "21", "other_id": "7", "n": {"bookfusion_id": 1}}, side)
out, log = run("pppcnc" + "c" + "c")
check("it is the copy then", "[launch reader /Mine/dune.epub]" in out, out[-200:])
out, log = run("pppcnc" + "c" + "nnnc", "unlinked-book")
side = json.load(open(CARD + "/Mine/dune.epub.meta.json"))
check("unlinked", side == {"bookfusion_id": "", "other_id": "7", "n": {"bookfusion_id": 1}} and not os.path.exists(CARD + "/app/book-21.txt"), side)

# The cover.
library_card()
write(DUNE, EPUB); write(DUNE + ".meta.json", '{"bookfusion_id":"21"}')
there = cache("/BookFusion/Dune_ Part _ One.epub")
out, log = run("cncc" + "nc", "no-thumbnails")
write(there + "/thumb_240.bmp", "old"); write(there + "/thumb_100x160.bmp", "old"); write(there + "/cover.bmp", "old")
import zlib
def png(w, h):
    part = lambda k, d: struct.pack(">I", len(d)) + k + d + struct.pack(">I", zlib.crc32(k + d))
    return b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 0, 0, 0, 0)) + part(b"IDAT", zlib.compress((b"\0" + b"\x40" * w) * h)) + part(b"IEND", b"")
write(NET + "/x/y.jpg", png(60, 90))
out, log = run("cncc" + "nc", "cover")
check("the cover is replaced in the reader's size", open(there + "/thumb_240.bmp", "rb").read()[:2] == b"BM", (log, out[-200:]))
check("and nothing else", open(there + "/cover.bmp").read() == "old" and not [f for f in os.listdir(CARD + "/app") if f.startswith("cover")])

# Long descriptions: fewer at a time; one that never fits does not hide the rest.
library_card()
answers("books", [remote_book(40 + i, f"Long {i}", extra="y" * (30000 if i == 2 else 1900)) for i in range(8)])
out, log = run("cnc", "long")
sizes = [a["per_page"] for a in asked(log)]
check("asks for fewer at a time", sizes[:2] == [8, 4] and sizes.count(1) >= 1, sizes)
check("and has them all", "FAULT" not in out, out[-200:])

# The other plugin's sign-in is kept as our own.
library_card()
run("cnc")
check("sign-in taken over", json.load(open(CARD + "/app/token.json"))["token"] == "abc.def")
shutil.rmtree(CARD + "/plugins")
out, log = run("cnc")
check("and that plugin can go", len(asked(log)) == 1, log)
out, log = run("cnc", "books-landscape", "800x480")
check("landscape asks for what it shows", asked(log)[0]["per_page"] in (2, 4), log)
out, log = run("cnc", "books-x3", "528x792")

fresh(); out, log = run("", "empty")
fresh()
for i in range(14):
    add_book(f"/many/{i}.epub", f"Book number {i} with quite a long title that will not fit", 100 + i, (1, i, 20), (1, i / 20))
out, log = run("nnnnnnnnnn", "many")
out, log = run("nnnn", "many-x3", "528x792")
out, log = run("", "landscape", "800x480")
out, log = hand("/many/0.epub", "", "landscape-book", "800x480")
fresh()
add_book(A, "Pines", 11, (2, 10, 40), (3, .25))
out, log = hand(A, "", "landscape-choice", "800x480")
print("stack never used:", least)
check("the stack has room", min(least.values()) > 600, least)
print("FAILED" if bad else "all passed", bad or "")
sys.exit(bad > 0)
