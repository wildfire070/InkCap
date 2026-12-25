#!/usr/bin/env python3
"""Makes the pictures in docs/screenshots from invented books and answers.

  make build/test-bfsync.bin build/test-sync.bin all && python3 tools/docs_shots.py <crosspoint checkout> [dessen checkout]"""
import json, os, shutil, struct, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CROSSPOINT = sys.argv[1]
RUN = os.path.join(sys.argv[2] if len(sys.argv) > 2 else ROOT + "/../dessen", "build/dessen")
OUT = ROOT + "/docs/screenshots"
sys.argv = ["", RUN + "-rvc", ROOT + "/build/test-bfsync.bin", ROOT + "/build/test-sync.bin", ROOT + "/build/docs", OUT]
test = open(ROOT + "/tests/test_bfsync.py").read()
exec(test.split("# First sync:")[0])  # the made-up card and answers
exec("API = " + test.split("\nAPI = ")[1].split("\nDUNE = ")[0])

BOOKS = [("The Lantern Coast", "Mara Ellery"), ("Salt and Cedar", "Jonah Pryce"), ("A Short History of Fog", "Ines Calder"),
         ("The Clockmaker's Orchard", "Wren Halloway"), ("Night Ferry to Ostrava", "Tomas Reka"), ("Small Gods of the Railway", "Ada Finch"),
         ("The Winter Cartographer", "Mara Ellery"), ("Letters from Low Tide", "Priya Anand"), ("Nine Doors Down", "Cal Whitlock"),
         ("The Quiet Engine", "Ines Calder"), ("Harbour Lights", "Jonah Pryce"), ("An Atlas of Rain", "Wren Halloway")]


SERIES = {0: ("Lantern Coast", 1), 6: ("Lantern Coast", 2), 2: ("Weather Reports", 1), 9: ("Weather Reports", 2),
          1: ("The Pryce Boats", 1), 10: ("The Pryce Boats", 2), 3: ("Halloway's Gardens", 1)}
TAGS = ["Sea stories", "Sea stories", "Essays", "Fantasy", "For the train", "For the train", "Fantasy"]


def path(i):
    return f"/BookFusion/{BOOKS[i][0]}.epub"


def card():
    fresh()
    add_book(path(0), BOOKS[0][0], 21, (3, 12, 40), (4, 0.2))
    for i, place in ((1, (1, 5, 20)), (2, (2, 30, 40)), (3, (3, 4, 30))):
        add_book(path(i), BOOKS[i][0], 21 + i, place, (place[0], place[1] / place[2]))
    shelf[:] = [f"{path(i)}\t{BOOKS[i][0]}\t{BOOKS[i][1]}\t{p}\n" for i, p in enumerate((62, 14, 48, 71))]
    answers("books", [remote_book(21 + i, *b) for i, b in enumerate(BOOKS)])
    answers("bookshelves", [{"id": 5, "name": "Sea stories"}, {"id": 6, "name": "For the train"}])
    offer(27)


card()
run("", "sync-list")
run("pcccncn", "automatic-sync")
web((70, "Harbour wall", 1, 1.5 / 5), (71, "The storm", 3, 3.4 / 5), (72, "", 4, 4.1 / 5))
hand(path(0), "", "sync-book")
card()
run("pppc", "library")
run("pppcnc", "books")
run("pppcnc" + "nnnnnn" + "c", "book")
run("pppcnc" + "nnnnnn" + "cc", "downloaded")
fresh(token=False)
add_book(path(0), BOOKS[0][0], 21, (3, 12, 40), None)
auth = f"{NET}/www.bookfusion.com/api/user/auth"
write(auth + "/device", json.dumps({"device_code": "dev", "user_code": "ABCD-1234", "verification_uri": "https://www.bookfusion.com/device"}))
write(auth + "/token", '{"error":"authorization_pending"}'); write(auth + "/token.status", "400")
run("cc", "sign-in")


def home(app, shot, keys="", lines=True, series=False):
    card = ROOT + "/build/docs-card"
    shutil.rmtree(card + "/plugins", ignore_errors=True), shutil.rmtree(card + "/app", ignore_errors=True)
    write(card + "/.dessen/shelf.tsv", "".join(f"{path(i)}\t{t}\t{a}\t{p}\n" for i, ((t, a), p) in
                                              enumerate(zip(BOOKS, (62, 14, 48, 71) + (0,) * 8))))
    if lines:
        write(card + "/plugins/groups/app.bin", "x")
        write(card + "/plugins/groups/lines.txt", "Lantern Coast, Weather Reports\nSea stories, For the train, Fantasy\n")
    if series:
        write(card + "/app/open.txt", "s")
    subprocess.run([RUN, f"{ROOT}/build/{app}.bin"], input=keys + "\n", text=True, capture_output=True, check=True,
                   env=dict(os.environ, DESSEN_FS_ROOT=card, DESSEN_HINTS="1", DESSEN_SCREEN="480x800", DESSEN_SNAPSHOT=f"{OUT}/{shot}.png"))


# The index CrossPoint would have of these books.
maker = ROOT + "/tools/make_library.py"
books = [(path(i), t, a, *map(str, SERIES.get(i, ("", ""))), [TAGS[i % 7]], "calibre" if i in SERIES else "none") for i, (t, a) in enumerate(BOOKS)]
sys.argv = [maker, CROSSPOINT, ROOT + "/build/docs-card"]
exec(open(maker).read().replace("\nmain()", "\nBOOKS = books\nmain()"), dict(globals(), __file__=maker, books=books))

home("readingnow", "reading-now")
home("groups", "authors")
home("groups", "series", "", series=True)
home("groups", "series-open", "nnc", series=True)
