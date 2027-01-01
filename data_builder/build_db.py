#!/usr/bin/env python3
"""Master desktop builder for Kindle Bible Focus -> data/broadsheet.db."""

import glob
import json
import os
import re
import sqlite3
import sys
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from bible_books import BOOKS, BOOK_BY_CODE, resolve_book, parse_reference, parse_reference_alts
from sword_reader import read_sword_zip
from reading_plans import build_plans, format_chapter_list
from lectionary import load_sunday_xml, parse_vanderbilt_daily

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CACHE = os.path.join(ROOT, ".cache")
OUT_DB = os.path.join(ROOT, "data", "broadsheet.db")


SCHEMA = """
PRAGMA page_size = 4096;
PRAGMA journal_mode = OFF;
PRAGMA synchronous = OFF;

CREATE TABLE books (
    id INTEGER PRIMARY KEY,
    name TEXT NOT NULL,
    code TEXT NOT NULL,
    ew_slug TEXT NOT NULL,
    testament TEXT NOT NULL,
    chapters INTEGER NOT NULL
);

CREATE TABLE translations (
    code TEXT PRIMARY KEY,
    name TEXT NOT NULL,
    license TEXT NOT NULL,
    sort_order INTEGER NOT NULL
);

CREATE TABLE verses (
    translation TEXT NOT NULL,
    book_id INTEGER NOT NULL,
    chapter INTEGER NOT NULL,
    verse INTEGER NOT NULL,
    text TEXT NOT NULL,
    PRIMARY KEY (translation, book_id, chapter, verse)
) WITHOUT ROWID;

CREATE TABLE lectionary_slots (
    lit_year TEXT NOT NULL,
    slot_key TEXT NOT NULL,
    season TEXT NOT NULL,
    title TEXT NOT NULL,
    readings_json TEXT NOT NULL,
    PRIMARY KEY (lit_year, slot_key)
);

CREATE TABLE lectionary_readings (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    lit_year TEXT NOT NULL,
    slot_key TEXT NOT NULL,
    seq INTEGER NOT NULL,
    citation TEXT NOT NULL,
    book_id INTEGER NOT NULL,
    ch_start INTEGER NOT NULL,
    v_start INTEGER NOT NULL,
    ch_end INTEGER NOT NULL,
    v_end INTEGER NOT NULL,
    alt_idx INTEGER NOT NULL DEFAULT 0
);
CREATE INDEX idx_lect_slot ON lectionary_readings(lit_year, slot_key, seq);

CREATE TABLE reading_plans (
    plan_id TEXT NOT NULL,
    day_num INTEGER NOT NULL,
    label TEXT NOT NULL,
    chapters_json TEXT NOT NULL,
    PRIMARY KEY (plan_id, day_num)
);

CREATE TABLE sermons (
    id INTEGER PRIMARY KEY,
    author TEXT NOT NULL,
    title TEXT NOT NULL,
    scripture TEXT NOT NULL,
    delivered TEXT NOT NULL,
    series TEXT NOT NULL,
    body TEXT NOT NULL
);

CREATE TABLE sermon_scriptures (
    sermon_id INTEGER NOT NULL,
    book_id INTEGER NOT NULL,
    chapter INTEGER NOT NULL,
    verse_start INTEGER NOT NULL,
    verse_end INTEGER NOT NULL
);
CREATE INDEX idx_sermon_ref ON sermon_scriptures(book_id, chapter, verse_start);

CREATE TABLE commentaries (
    source TEXT NOT NULL,
    book_id INTEGER NOT NULL,
    chapter INTEGER NOT NULL,
    verse INTEGER NOT NULL,
    body TEXT NOT NULL,
    PRIMARY KEY (source, book_id, chapter, verse)
) WITHOUT ROWID;
"""


def load_scrollmapper_db(conn, db_path, code, name, license_str, sort_order):
    src = sqlite3.connect(db_path)
    cur = src.cursor()
    # Find verses table name
    tables = [r[0] for r in cur.execute("SELECT name FROM sqlite_master WHERE type='table'")]
    vtable = [t for t in tables if t.endswith("_verses")][0]
    btable = [t for t in tables if t.endswith("_books")][0]
    bmap = {}
    for bid_src, bname in cur.execute(f"SELECT id, name FROM {btable}"):
        cbid = resolve_book(bname)
        if cbid:
            bmap[bid_src] = cbid

    rows = []
    for bid_src, ch, v, txt in cur.execute(f"SELECT book_id, chapter, verse, text FROM {vtable}"):
        cbid = bmap.get(bid_src)
        if cbid and txt:
            rows.append((code, cbid, int(ch), int(v), txt.strip()))
    src.close()

    conn.execute("INSERT INTO translations VALUES (?, ?, ?, ?)", (code, name, license_str, sort_order))
    conn.executemany("INSERT OR REPLACE INTO verses VALUES (?, ?, ?, ?, ?)", rows)
    print(f"  [{code}] {len(rows):,} verses loaded from {os.path.basename(db_path)}")
    return rows


def load_bsb_txt(conn, path, sort_order):
    rows = []
    with open(path, encoding="utf-8-sig") as f:
        for line in f:
            if "\t" not in line:
                continue
            ref, txt = line.rstrip("\r\n").split("\t", 1)
            m = re.match(r"^(.+?)\s+(\d+):(\d+)$", ref.strip())
            if not m:
                continue
            bid = resolve_book(m.group(1))
            if not bid:
                continue
            rows.append(("BSB", bid, int(m.group(2)), int(m.group(3)), txt.strip()))
    conn.execute(
        "INSERT INTO translations VALUES (?, ?, ?, ?)",
        ("BSB", "Berean Standard Bible", "Public Domain (CC0)", sort_order),
    )
    conn.executemany("INSERT OR REPLACE INTO verses VALUES (?, ?, ?, ?, ?)", rows)
    print(f"  [BSB] {len(rows):,} verses loaded from bsb.txt")


def load_web_vpl(conn, zip_path, sort_order):
    rows = []
    with zipfile.ZipFile(zip_path) as zf:
        txt_name = [n for n in zf.namelist() if n.endswith("_vpl.txt")][0]
        for line in zf.read(txt_name).decode("utf-8", "ignore").splitlines():
            m = re.match(r"^([1-3]?[A-Z]{2,3})\s+(\d+):(\d+)\s+(.+)$", line.strip())
            if not m:
                continue
            code, ch, v, body = m.group(1), int(m.group(2)), int(m.group(3)), m.group(4).strip()
            bid = BOOK_BY_CODE.get(code) or resolve_book(code)
            if not bid:
                continue
            rows.append(("WEB", bid, ch, v, body))
    conn.execute(
        "INSERT INTO translations VALUES (?, ?, ?, ?)",
        ("WEB", "World English Bible", "Public Domain", sort_order),
    )
    conn.executemany("INSERT OR REPLACE INTO verses VALUES (?, ?, ?, ?, ?)", rows)
    print(f"  [WEB] {len(rows):,} verses loaded from engwebp_vpl.zip")


def load_netfree_sword(conn, zip_path, kjv_counts, sort_order):
    rows = []
    for bid, ch, v, txt in read_sword_zip(zip_path, kjv_counts, strip_titles=True):
        if v == 0:
            continue
        rows.append(("NET", bid, ch, v, " ".join(txt.split())))
    conn.execute(
        "INSERT INTO translations VALUES (?, ?, ?, ?)",
        ("NET", "New English Translation (Free)", "Biblical Studies Press (Free Personal Edition)", sort_order),
    )
    conn.executemany("INSERT OR REPLACE INTO verses VALUES (?, ?, ?, ?, ?)", rows)
    print(f"  [NET] {len(rows):,} verses loaded from NETfree.zip")


def load_sword_commentary(conn, zip_path, source_key, kjv_counts):
    rows = []
    for bid, ch, v, txt in read_sword_zip(zip_path, kjv_counts):
        if not txt or len(txt) < 3:
            continue
        rows.append((source_key, bid, ch, v, txt))
    conn.executemany("INSERT OR REPLACE INTO commentaries VALUES (?, ?, ?, ?, ?)", rows)
    print(f"  [commentary:{source_key}] {len(rows):,} entries loaded from {os.path.basename(zip_path)}")


def load_spurgeon_sermons(conn, repo_dir):
    files = sorted(
        glob.glob(os.path.join(repo_dir, "new-park-street-pulpit", "*.json"))
        + glob.glob(os.path.join(repo_dir, "metropolitan-tabernacle-pulpit", "*.json"))
    )
    sermon_rows = []
    ref_rows = []
    seen_ids = set()

    for fp in files:
        with open(fp, encoding="utf-8") as f:
            vol = json.load(f)
        series = vol.get("series", "Spurgeon Sermons")
        for s in vol.get("sermons", []):
            sid = s.get("sermon_number")
            if sid is None or sid in seen_ids:
                continue
            body = (s.get("text") or "").strip()
            if not body:
                continue
            seen_ids.add(sid)
            title = (s.get("title") or f"Sermon #{sid}").strip()
            scripture = (s.get("scripture") or "").strip()
            deliv = s.get("delivered") or {}
            deliv_str = (deliv.get("date_as_printed") or deliv.get("date_iso") or "").strip()
            if deliv.get("venue"):
                deliv_str = f"{deliv_str} · {deliv['venue']}" if deliv_str else deliv["venue"]

            sermon_rows.append((int(sid), "C. H. Spurgeon", title, scripture, deliv_str, series, body))

            # Index all scripture references from texts_taken
            indexed_any = False
            for t in s.get("texts_taken") or []:
                bid = BOOK_BY_CODE.get((t.get("book_id") or "").upper()) or resolve_book(t.get("book") or "")
                ch = t.get("chapter")
                if bid and ch:
                    vs = int(t.get("verse_start") or 0)
                    ve = int(t.get("verse_end") or vs)
                    ref_rows.append((int(sid), bid, int(ch), vs, ve))
                    indexed_any = True
            # Fallback: parse the scripture display string if texts_taken was empty
            if not indexed_any and scripture:
                for bid, c1, v1, c2, v2 in parse_reference(scripture):
                    ref_rows.append((int(sid), bid, c1, v1, v2 if c1 == c2 else 999))

    conn.executemany("INSERT OR REPLACE INTO sermons VALUES (?, ?, ?, ?, ?, ?, ?)", sermon_rows)
    conn.executemany("INSERT INTO sermon_scriptures VALUES (?, ?, ?, ?, ?)", ref_rows)
    print(f"  [Spurgeon] {len(sermon_rows):,} sermons and {len(ref_rows):,} scripture links loaded from {len(files)} volumes")


def load_lectionary(conn, rcl_dir):
    sunday_map = load_sunday_xml(os.path.join(rcl_dir, "rcl_lect.xml"))
    slot_seen = {}
    reading_rows = []
    missing_sundays = []

    for yr in ("A", "B", "C"):
        fp = os.path.join(rcl_dir, f"daily_{yr}.html")
        entries = parse_vanderbilt_daily(fp, yr, sunday_map)
        for e in entries:
            key = (e["lit_year"], e["slot_key"])
            if not e["readings"]:
                missing_sundays.append((e["iso_date"], e["lit_year"], e["slot_key"], e["title"]))
                continue
            # Prefer entries with more readings if a slot collides
            if key in slot_seen and len(slot_seen[key]["readings"]) >= len(e["readings"]):
                continue
            slot_seen[key] = e

    for (lit_yr, slot_key), e in sorted(slot_seen.items()):
        conn.execute(
            "INSERT OR REPLACE INTO lectionary_slots VALUES (?, ?, ?, ?, ?)",
            (lit_yr, slot_key, e["season"], e["title"], json.dumps(e["readings"])),
        )
        seq = 0
        for cit in e["readings"]:
            segs = parse_reference_alts(cit)
            for alt_idx, bid, c1, v1, c2, v2 in segs:
                reading_rows.append((lit_yr, slot_key, seq, cit, bid, c1, v1, c2, v2, alt_idx))
                seq += 1

    conn.executemany(
        "INSERT INTO lectionary_readings (lit_year, slot_key, seq, citation, book_id, ch_start, v_start, ch_end, v_end, alt_idx) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
        reading_rows,
    )
    print(f"  [Lectionary] {len(slot_seen):,} liturgical slots and {len(reading_rows):,} parsed passage ranges loaded")
    if missing_sundays:
        print(f"  [Lectionary] Note: {len(missing_sundays)} entries had no readings matched: {missing_sundays[:8]}")


def main():
    os.makedirs(os.path.dirname(OUT_DB), exist_ok=True)
    if os.path.exists(OUT_DB):
        os.remove(OUT_DB)

    conn = sqlite3.connect(OUT_DB)
    conn.executescript(SCHEMA)

    # 1. Canonical 66 books
    conn.executemany("INSERT INTO books VALUES (?, ?, ?, ?, ?, ?)", BOOKS)

    # 2. Public-domain & free Bible translations
    print("Loading Bible translations...")
    load_bsb_txt(conn, os.path.join(CACHE, "bsb.txt"), 1)
    load_web_vpl(conn, os.path.join(CACHE, "engwebp_vpl.zip"), 2)
    kjv_rows = load_scrollmapper_db(conn, os.path.join(CACHE, "KJV.db"), "KJV", "King James Version", "Public Domain", 3)
    load_scrollmapper_db(conn, os.path.join(CACHE, "ASV.db"), "ASV", "American Standard Version (1901)", "Public Domain", 4)
    load_scrollmapper_db(conn, os.path.join(CACHE, "YLT.db"), "YLT", "Young's Literal Translation", "Public Domain", 5)

    # Compute exact KJV verse counts per (book_id, chapter) for SWORD indexing & balanced reading plans
    kjv_counts = {}
    for _, bid, ch, v, _ in kjv_rows:
        prev = kjv_counts.get((bid, ch), 0)
        if v > prev:
            kjv_counts[(bid, ch)] = v

    # Load NET Free from CrossWire SWORD
    net_zip = os.path.join(CACHE, "NETfree.zip")
    if os.path.exists(net_zip):
        load_netfree_sword(conn, net_zip, kjv_counts, 2)
        # Re-order nicely: BSB(1), NET(2), WEB(3), KJV(4), ASV(5), YLT(6)
        for idx, code in enumerate(["BSB", "NET", "WEB", "KJV", "ASV", "YLT"], 1):
            conn.execute("UPDATE translations SET sort_order=? WHERE code=?", (idx, code))

    # 3. Reading plans (Genesis->Rev & Chronological)
    print("Building 365-day reading plans...")
    plans = build_plans(kjv_counts)
    for plan_id, days in plans.items():
        rows = [(plan_id, day, format_chapter_list(chs), json.dumps(chs)) for day, chs in days]
        conn.executemany("INSERT INTO reading_plans VALUES (?, ?, ?, ?)", rows)
        print(f"  [Plan:{plan_id}] {len(rows)} days (Day 1: {rows[0][2]} ... Day 365: {rows[-1][2]})")

    # 4. 3-Year RCL Daily Lectionary
    print("Loading 3-year RCL Daily Lectionary...")
    load_lectionary(conn, os.path.join(CACHE, "rcl"))

    # 5. Spurgeon Sermons
    print("Loading Spurgeon sermons...")
    load_spurgeon_sermons(conn, os.path.join(CACHE, "spurgeon-json"))

    # 6. Public-domain Commentaries: Adam Clarke + Matthew Henry + Spurgeon's Treasury of David
    print("Loading commentaries...")
    load_sword_commentary(conn, os.path.join(CACHE, "Clarke.zip"), "clarke", kjv_counts)
    mhc_zip = os.path.join(CACHE, "MHC.zip")
    if os.path.exists(mhc_zip):
        load_sword_commentary(conn, mhc_zip, "mhc", kjv_counts)
    load_sword_commentary(conn, os.path.join(CACHE, "TDavid.zip"), "tdavid", kjv_counts)

    print("Optimizing SQLite database (ANALYZE + VACUUM)...")
    conn.commit()
    conn.execute("ANALYZE")
    conn.execute("VACUUM")
    conn.close()

    sz_mb = os.path.getsize(OUT_DB) / (1024 * 1024)
    print(f"\nDone! Built {OUT_DB} ({sz_mb:.1f} MB)")


if __name__ == "__main__":
    main()
