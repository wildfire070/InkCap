"""Makes a card's worth of small EPUBs, and the library index CrossPoint would
build of them, to test groups (Authors & Series) with.

  python3 tools/make_library.py <crosspoint checkout> <folder> [books]

Without a number: the hand-made books below, one for each way an EPUB states
its series. With one: that many made-up books.
"""
import os, random, subprocess, sys, tempfile, zipfile
from xml.sax.saxutils import escape, quoteattr

# path, title, author, series, number, tags, how the series is stated
BOOKS = [
    ("/Books/Sanderson/The Final Empire.epub", "The Final Empire", "Brandon Sanderson", "Mistborn", "1", ["Fantasy", "Epic"], "calibre"),
    ("/Books/Sanderson/The Well of Ascension.epub", "The Well of Ascension", "Brandon Sanderson", "Mistborn", "2.0", ["Fantasy"], "calibre"),
    ("/Books/Sanderson/The Hero of Ages.epub", "The Hero of Ages", "Brandon Sanderson", "Mistborn", "3", ["fantasy"], "epub3"),
    ("/Books/Sanderson/Secret History.epub", "Secret History", "Brandon Sanderson", "Mistborn", "3.5", ["Fantasy", "Novella"], "calibre"),
    ("/Books/Kingfisher/Paladin's Grace.epub", "Paladin\u2019s Grace", "T. Kingfisher", "The Saint of Steel", "1", ["Fantasy, Romance"], "epub3"),
    ("/Books/Kingfisher/Paladin's Strength.epub", "Paladin\u2019s Strength", "T. Kingfisher", "The Saint of Steel", "2", ["Fantasy", "Romance"], "calibre"),
    ("/Books/Kingfisher/Nettle & Bone.epub", "Nettle & Bone", "T. Kingfisher", "", "", ["Fantasy", "Fairy tales & myths"], "none"),
    ("/Books/Corey/Leviathan Wakes.epub", "Leviathan Wakes", "Daniel Abraham & Ty Franck", "The Expanse", "1", ["Science fiction"], "stored"),
    ("/Books/Corey/Caliban's War.epub", "Caliban\u2019s War", "Daniel Abraham & Ty Franck", "The Expanse", "2", ["Science fiction"], "late"),
    ("/Books/Corey/Cibola Burn.epub", "Cibola Burn", "Daniel Abraham & Ty Franck", "The Expanse", "4", ["Science fiction"], "calibre"),
    ("/Books/Corey/Abaddon's Gate.epub", "Abaddon\u2019s Gate", "Daniel Abraham & Ty Franck", "The Expanse", "10", ["Science fiction"], "calibre"),
    ("/Books/Tolkien/The Two Towers.epub", "The Two Towers", "J. R. R. Tolkien", "The Lord of the Rings", "2", ["Fantasy", "Classics"], "calibre"),
    ("/Books/Tolkien/The Fellowship of the Ring.epub", "The Fellowship of the Ring", "J. R. R. Tolkien", "The Lord of the Rings", "1", ["Fantasy", "Classics"], "calibre"),
    ("/Books/Tolkien/Tales.epub", "Tales from the Perilous Realm", "J. R. R. Tolkien", "The Lord of the Isles", "", ["Fantasy"], "calibre"),
    ("/Books/Cixin/The Three-Body Problem.epub", "The Three-Body Problem", "\u5218\u6148\u6b23", "\u4e09\u4f53", "1", ["Science fiction", "\u79d1\u5e7b"], "calibre"),
    ("/Books/Dune.epub", "Dune", "Frank Herbert", "Dune", "1", ["Science fiction", "Classics"], "epub3"),
    ("/Books/Piranesi.epub", "Piranesi", "Susanna Clarke", "", "", [], "none"),
    ("/Books/Kindred.epub", "Kindred", "Octavia E. Butler", "", "", ["Science fiction"], "none"),
    ("/Books/Broken.epub", "Broken", "Nobody", "", "", [], "broken"),
    ("/Books/Comic.xtc", "Comic", "Someone", "", "", [], "xtc"),
]


def opf(title, author, series, number, tags, how):
    about = "A long story &lt;p&gt;about &lt;b&gt;things&lt;/b&gt;. " * (700 if how == "late" else 12)
    m = [f"<dc:title>{escape(title)}</dc:title>", f"<dc:creator opf:role='aut'>{escape(author)}</dc:creator>",
         "<!-- <meta name='calibre:series' content='Not this'/> -->", f"<dc:description>{about}</dc:description>"]
    m += [f"<dc:subject>\n   {escape(t)} </dc:subject>" for t in tags]
    if series and how == "epub3":
        m += ['<meta property="belongs-to-collection" id="c0">A Boxed Set</meta>',
              '<meta refines="#c0" property="collection-type">set</meta>',
              f'<meta property="belongs-to-collection" id="c1">{escape(series)}</meta>',
              '<meta refines="#c1" property="collection-type">series</meta>',
              f'<meta refines="#c1" property="group-position">{number}</meta>']
    elif series:
        m += [f"<meta name=\"calibre:series\" content={quoteattr(series)}/>"]
        if number:
            m += [f'<meta content="{number}" name="calibre:series_index"/>']
    items = "".join(f'<item id="i{i}" href="c{i}.xhtml" media-type="application/xhtml+xml"/>' for i in range(60))
    return ('<?xml version="1.0" encoding="utf-8"?>\n<package xmlns="http://www.idpf.org/2007/opf" version="3.0">'
            '<metadata xmlns:dc="http://purl.org/dc/elements/1.1/" xmlns:opf="http://www.idpf.org/2007/opf">'
            + "\n".join(m) + f"</metadata><manifest>{items}</manifest></package>")


def write_book(file, book):
    _, title, author, series, number, tags, how = book
    os.makedirs(os.path.dirname(file), exist_ok=True)
    if how in ("broken", "xtc"):
        open(file, "wb").write(b"not a zip" * 10)
        return
    with zipfile.ZipFile(file, "w") as z:
        def add(name, data, kind=zipfile.ZIP_DEFLATED):
            z.writestr(zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0)), data, kind)
        add("mimetype", "application/epub+zip", zipfile.ZIP_STORED)
        add("META-INF/container.xml", '<container><rootfiles><rootfile full-path="OEBPS/content.opf"/></rootfiles></container>')
        add("__MACOSX/OEBPS/._content.opf", "junk")
        add("OEBPS/content.opf", opf(*book[1:]), zipfile.ZIP_STORED if how == "stored" else zipfile.ZIP_DEFLATED)
        add("OEBPS/c0.xhtml", "<html/>")
        if how == "late":
            z.comment = b"a comment " * 50


def made_up(count):
    rng = random.Random(7)
    words = "Ash Bone Crown Dust Ember Frost Glass Hollow Iron Jade Kings Lantern Moon Night Oak Pearl Queen River Salt Thorn".split()
    out = []
    for i in range(count):
        author = f"{rng.choice(words)}ley {rng.choice(words)}son {i % max(1, count // 6)}"
        series = f"The {rng.choice(words)} Cycle {i % max(1, count // 5)}" if rng.random() < 0.6 else ""
        tags = rng.sample(["Fantasy", "Science fiction", "Crime", "History", "Romance", "Essays"], rng.randrange(4))
        title = f"{rng.choice(words)} and {rng.choice(words)} {i}"
        out.append((f"/Books/{author}/{title}.epub", title, author, series, str(rng.randrange(1, 12)), tags,
                    rng.choice(["calibre", "epub3"]) if series else "none"))
    return out


def main():
    crosspoint, root = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    books = made_up(int(sys.argv[3])) if len(sys.argv) > 3 else BOOKS
    rows = []
    for i, book in enumerate(books):
        file = root + book[0]
        write_book(file, book)
        rows.append("\t".join([book[0], book[1], book[2], str(os.path.getsize(file)), str(1000 + i), book[3], book[4]]))
    os.makedirs(root + "/.crosspoint", exist_ok=True)
    lib, stubs = crosspoint + "/lib/", crosspoint + "/test/library_builder/stubs"
    with tempfile.TemporaryDirectory() as tmp:
        here = os.path.dirname(os.path.abspath(__file__))
        subprocess.run(["c++", "-std=c++20", "-O1", "-w", here + "/make_index.cpp",
                        *[lib + "LibraryIndex/" + f + ".cpp" for f in ("LibraryBuilder", "LibraryIndexFile", "LibraryFormat", "LibraryText", "LibraryMetadataCache", "LibrarySort")],
                        stubs + "/Ao3LibrarianDefs.cpp",
                        lib + "Utf8/Utf8.cpp", "-I" + stubs, "-I" + lib + "FsHelpers", "-I" + lib + "LibraryIndex",
                        "-I" + lib + "Serialization", "-I" + lib + "Utf8", "-o", tmp + "/make_index"], check=True)
        subprocess.run([tmp + "/make_index", root + "/.crosspoint/library.idx"], input="\n".join(rows) + "\n", text=True, check=True)


main()
