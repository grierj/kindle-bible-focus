"""Canonical 66-book Bible metadata, aliases, and scripture reference parser."""

import re

# (book_id, name, code, ew_slug, testament, chapters)
BOOKS = [
    (1,  "Genesis",         "GEN", "genesis",         "OT", 50),
    (2,  "Exodus",          "EXO", "exodus",          "OT", 40),
    (3,  "Leviticus",       "LEV", "leviticus",       "OT", 27),
    (4,  "Numbers",         "NUM", "numbers",         "OT", 36),
    (5,  "Deuteronomy",     "DEU", "deuteronomy",     "OT", 34),
    (6,  "Joshua",          "JOS", "joshua",          "OT", 24),
    (7,  "Judges",          "JDG", "judges",          "OT", 21),
    (8,  "Ruth",            "RUT", "ruth",            "OT", 4),
    (9,  "1 Samuel",        "1SA", "1-samuel",        "OT", 31),
    (10, "2 Samuel",        "2SA", "2-samuel",        "OT", 24),
    (11, "1 Kings",         "1KI", "1-kings",         "OT", 22),
    (12, "2 Kings",         "2KI", "2-kings",         "OT", 25),
    (13, "1 Chronicles",    "1CH", "1-chronicles",    "OT", 29),
    (14, "2 Chronicles",    "2CH", "2-chronicles",    "OT", 36),
    (15, "Ezra",            "EZR", "ezra",            "OT", 10),
    (16, "Nehemiah",        "NEH", "nehemiah",        "OT", 13),
    (17, "Esther",          "EST", "esther",          "OT", 10),
    (18, "Job",             "JOB", "job",             "OT", 42),
    (19, "Psalms",          "PSA", "psalm",           "OT", 150),
    (20, "Proverbs",        "PRO", "proverbs",        "OT", 31),
    (21, "Ecclesiastes",    "ECC", "ecclesiastes",    "OT", 12),
    (22, "Song of Solomon", "SNG", "song-of-solomon", "OT", 8),
    (23, "Isaiah",          "ISA", "isaiah",          "OT", 66),
    (24, "Jeremiah",        "JER", "jeremiah",        "OT", 52),
    (25, "Lamentations",    "LAM", "lamentations",    "OT", 5),
    (26, "Ezekiel",         "EZK", "ezekiel",         "OT", 48),
    (27, "Daniel",          "DAN", "daniel",          "OT", 12),
    (28, "Hosea",           "HOS", "hosea",           "OT", 14),
    (29, "Joel",            "JOL", "joel",            "OT", 3),
    (30, "Amos",            "AMO", "amos",            "OT", 9),
    (31, "Obadiah",         "OBA", "obadiah",         "OT", 1),
    (32, "Jonah",           "JON", "jonah",           "OT", 4),
    (33, "Micah",           "MIC", "micah",           "OT", 7),
    (34, "Nahum",           "NAM", "nahum",           "OT", 3),
    (35, "Habakkuk",        "HAB", "habakkuk",        "OT", 3),
    (36, "Zephaniah",       "ZEP", "zephaniah",       "OT", 3),
    (37, "Haggai",          "HAG", "haggai",          "OT", 2),
    (38, "Zechariah",       "ZEC", "zechariah",       "OT", 14),
    (39, "Malachi",         "MAL", "malachi",         "OT", 4),
    (40, "Matthew",         "MAT", "matthew",         "NT", 28),
    (41, "Mark",            "MRK", "mark",            "NT", 16),
    (42, "Luke",            "LUK", "luke",            "NT", 24),
    (43, "John",            "JHN", "john",            "NT", 21),
    (44, "Acts",            "ACT", "acts",            "NT", 28),
    (45, "Romans",          "ROM", "romans",          "NT", 16),
    (46, "1 Corinthians",   "1CO", "1-corinthians",   "NT", 16),
    (47, "2 Corinthians",   "2CO", "2-corinthians",   "NT", 13),
    (48, "Galatians",       "GAL", "galatians",       "NT", 6),
    (49, "Ephesians",       "EPH", "ephesians",       "NT", 6),
    (50, "Philippians",     "PHP", "philippians",     "NT", 4),
    (51, "Colossians",      "COL", "colossians",      "NT", 4),
    (52, "1 Thessalonians", "1TH", "1-thessalonians", "NT", 5),
    (53, "2 Thessalonians", "2TH", "2-thessalonians", "NT", 3),
    (54, "1 Timothy",       "1TI", "1-timothy",       "NT", 6),
    (55, "2 Timothy",       "2TI", "2-timothy",       "NT", 4),
    (56, "Titus",           "TIT", "titus",           "NT", 3),
    (57, "Philemon",        "PHM", "philemon",        "NT", 1),
    (58, "Hebrews",         "HEB", "hebrews",         "NT", 13),
    (59, "James",           "JAS", "james",           "NT", 5),
    (60, "1 Peter",         "1PE", "1-peter",         "NT", 5),
    (61, "2 Peter",         "2PE", "2-peter",         "NT", 3),
    (62, "1 John",          "1JN", "1-john",          "NT", 5),
    (63, "2 John",          "2JN", "2-john",          "NT", 1),
    (64, "3 John",          "3JN", "3-john",          "NT", 1),
    (65, "Jude",            "JUD", "jude",            "NT", 1),
    (66, "Revelation",      "REV", "revelation",      "NT", 22),
]

BOOK_BY_ID = {b[0]: b for b in BOOKS}
BOOK_BY_CODE = {b[2]: b[0] for b in BOOKS}
SINGLE_CHAPTER_BOOKS = {b[0] for b in BOOKS if b[5] == 1}

ALIASES = {}
for bid, name, code, slug, _, _ in BOOKS:
    for key in (name, code, slug.replace("-", " ")):
        ALIASES[key.lower()] = bid

EXTRA_ALIASES = {
    "gen": 1, "ge": 1, "gn": 1,
    "ex": 2, "exod": 2,
    "lev": 3, "le": 3, "lv": 3,
    "num": 4, "nu": 4, "nm": 4, "nb": 4,
    "deut": 5, "dt": 5, "deu": 5,
    "josh": 6, "jos": 6,
    "judg": 7, "jdg": 7, "jg": 7,
    "ru": 8, "rth": 8,
    "1 sam": 9, "1sam": 9, "1 sa": 9, "i sam": 9, "i samuel": 9, "1st samuel": 9,
    "2 sam": 10, "2sam": 10, "2 sa": 10, "ii sam": 10, "ii samuel": 10, "2nd samuel": 10,
    "1 kgs": 11, "1kgs": 11, "1 ki": 11, "1ki": 11, "i kings": 11, "i kgs": 11, "1st kings": 11,
    "2 kgs": 12, "2kgs": 12, "2 ki": 12, "2ki": 12, "ii kings": 12, "ii kgs": 12, "2nd kings": 12,
    "1 chr": 13, "1chr": 13, "1 chron": 13, "1 ch": 13, "i chronicles": 13, "i chr": 13,
    "2 chr": 14, "2chr": 14, "2 chron": 14, "2 ch": 14, "ii chronicles": 14, "ii chr": 14,
    "ezr": 15,
    "neh": 16, "ne": 16,
    "esth": 17, "est": 17,
    "jb": 18,
    "ps": 19, "psa": 19, "psalm": 19, "psalms": 19, "pss": 19,
    "prov": 20, "pr": 20, "prv": 20,
    "eccl": 21, "ecc": 21, "eccles": 21, "qoh": 21,
    "song": 22, "song of songs": 22, "songs": 22, "sos": 22, "cant": 22, "canticles": 22, "sol": 22, "sg": 22, "sng": 22,
    "isa": 23, "is": 23,
    "jer": 24, "je": 24,
    "lam": 25, "la": 25,
    "ezek": 26, "eze": 26, "ezk": 26,
    "dan": 27, "da": 27, "dn": 27,
    "hos": 28, "ho": 28,
    "jl": 29, "jol": 29, "joe": 29,
    "am": 30, "amo": 30,
    "obad": 31, "ob": 31, "oba": 31,
    "jon": 32, "jnh": 32,
    "mic": 33, "mi": 33,
    "nah": 34, "na": 34, "nam": 34,
    "hab": 35,
    "zeph": 36, "zep": 36,
    "hag": 37, "hg": 37,
    "zech": 38, "zec": 38,
    "mal": 39,
    "matt": 40, "mt": 40, "mat": 40,
    "mk": 41, "mrk": 41, "mr": 41, "mar": 41,
    "lk": 42, "luk": 42, "lu": 42,
    "jn": 43, "jhn": 43, "joh": 43,
    "ac": 44, "act": 44, "acts of the apostles": 44,
    "rom": 45, "ro": 45, "rm": 45,
    "1 cor": 46, "1cor": 46, "1 co": 46, "i cor": 46, "i corinthians": 46,
    "2 cor": 47, "2cor": 47, "2 co": 47, "ii cor": 47, "ii corinthians": 47,
    "gal": 48, "ga": 48,
    "eph": 49,
    "phil": 50, "php": 50, "pp": 50, "phi": 50,
    "col": 51,
    "1 thess": 52, "1thess": 52, "1 th": 52, "i thess": 52, "i thessalonians": 52,
    "2 thess": 53, "2thess": 53, "2 th": 53, "ii thess": 53, "ii thessalonians": 53,
    "1 tim": 54, "1tim": 54, "1 ti": 54, "i tim": 54, "i timothy": 54,
    "2 tim": 55, "2tim": 55, "2 ti": 55, "ii tim": 55, "ii timothy": 55,
    "tit": 56, "ti": 56,
    "phlm": 57, "phm": 57, "philem": 57,
    "heb": 58,
    "jas": 59, "jm": 59, "jam": 59,
    "1 pet": 60, "1pet": 60, "1 pe": 60, "1 pt": 60, "i pet": 60, "i peter": 60,
    "2 pet": 61, "2pet": 61, "2 pe": 61, "2 pt": 61, "ii pet": 61, "ii peter": 61,
    "1 jn": 62, "1jn": 62, "1 john": 62, "1john": 62, "i john": 62, "i jn": 62, "1jo": 62,
    "2 jn": 63, "2jn": 63, "2 john": 63, "2john": 63, "ii john": 63, "ii jn": 63, "2jo": 63,
    "3 jn": 64, "3jn": 64, "3 john": 64, "3john": 64, "iii john": 64, "iii jn": 64, "3jo": 64,
    "jud": 65, "jde": 65,
    "rev": 66, "re": 66, "rv": 66, "apoc": 66, "revelation of john": 66,
}
ALIASES.update(EXTRA_ALIASES)


def resolve_book(name: str):
    if not name:
        return None
    s = re.sub(r"[.\s]+", " ", name.strip()).lower()
    if s in ALIASES:
        return ALIASES[s]
    s2 = s.replace(" ", "")
    for k, v in ALIASES.items():
        if k.replace(" ", "") == s2:
            return v
    return None


def _parse_single_alternative(alt_str: str):
    """Parse a single scripture reference alternative into [(book_id, ch1, v1, ch2, v2), ...]."""
    if not alt_str:
        return []
    # Normalize dashes and whitespace
    s = alt_str.replace("–", "-").replace("—", "-").replace("\u00a0", " ")
    # Convert optional bracketed/parenthesized verse groups into comma-separated segments:
    # e.g. "Matthew 15:[10-20] 21-28" -> "Matthew 15:10-20, 21-28"
    #      "Luke 2:1-14 [15-20]"      -> "Luke 2:1-14, 15-20"
    #      "Exodus 12:1-4 [5-10] 11-14" -> "Exodus 12:1-4, 5-10, 11-14"
    s = re.sub(r":\s*[\(\[]\s*", ":", s)
    s = re.sub(r"[\(\[]", ", ", s)
    s = re.sub(r"[\)\]]", ", ", s)
    # Handle "Psalm 42 and 43" -> "Psalm 42, 43"
    s = re.sub(r"(?<=\d)\s+and\s+(?=\d)", ", ", s, flags=re.I)
    s = re.sub(r"\s+", " ", s).strip().rstrip(".;,")

    # Split top-level book prefix from reference body (tolerates "Isaiah35:1-10", "1John 2:1-6", "Proverbs: 19:24-29")
    m = re.match(r"^((?:[123]|I{1,3})\s*)?([A-Za-z][A-Za-z\s.]+?):?\s*(\d.*)$", s)
    if not m:
        # Whole single-chapter book like "Obadiah" or "Jude"
        bid = resolve_book(s)
        if bid:
            return [(bid, 1, 0, BOOK_BY_ID[bid][5], 0)]
        return []

    book_part = ((m.group(1) or "") + m.group(2)).strip()
    rest = m.group(3).strip()
    bid = resolve_book(book_part)
    if not bid:
        return []

    # Strip verse sub-letters like 9a, 14b
    rest = re.sub(r"(\d+)[a-zA-Z]+\b", r"\1", rest)

    # Separate concatenated passages missing a delimiter (e.g. "65:1-8, 9-13 Isaiah 48:6-11")
    # Only insert ';' after a completed chapter:verse or range so numbered book prefixes
    # like "; 2 Kings 17:24-41" are never split between "2" and "Kings".
    rest = re.sub(r"(\d+:\d+(?:-\d+)?|\d+-\d+)\s+(?=(?:(?:[123]|I{1,3})\s*)?[A-Za-z])", r"\1; ", rest)

    results = []
    cur_ch = 1 if bid in SINGLE_CHAPTER_BOOKS else None

    # Split by semicolon or comma
    parts = re.split(r"[;,]+", rest)
    for part in parts:
        part = part.strip()
        if not part:
            continue
        # Check if part itself starts with a new book name
        mb = re.match(r"^((?:[123]|I{1,3})\s*)?([A-Za-z][A-Za-z\s.]+?):?\s+(\d.*)$", part)
        if mb:
            nbid = resolve_book(((mb.group(1) or "") + mb.group(2)).strip())
            if nbid:
                bid = nbid
                part = mb.group(3).strip()
                cur_ch = 1 if bid in SINGLE_CHAPTER_BOOKS else None

        # Pattern 1: ch1:v1-ch2:v2
        m1 = re.match(r"^(\d+)\s*:\s*(\d+)\s*-\s*(\d+)\s*:\s*(\d+)$", part)
        if m1:
            c1, v1, c2, v2 = map(int, m1.groups())
            cur_ch = c2
            results.append((bid, c1, v1, c2, v2))
            continue

        # Pattern 2: ch:v1-v2
        m2 = re.match(r"^(\d+)\s*:\s*(\d+)\s*-\s*(\d+)$", part)
        if m2:
            c1, v1, v2 = map(int, m2.groups())
            cur_ch = c1
            results.append((bid, c1, v1, c1, v2))
            continue

        # Pattern 3: ch:v
        m3 = re.match(r"^(\d+)\s*:\s*(\d+)$", part)
        if m3:
            c1, v1 = map(int, m3.groups())
            cur_ch = c1
            results.append((bid, c1, v1, c1, v1))
            continue

        # Pattern 4: n1-n2 (either v1-v2 in cur_ch, or ch1-ch2 if cur_ch is None)
        m4 = re.match(r"^(\d+)\s*-\s*(\d+)$", part)
        if m4:
            a, b = map(int, m4.groups())
            if cur_ch is not None:
                results.append((bid, cur_ch, a, cur_ch, b))
            else:
                results.append((bid, a, 0, b, 0))
            continue

        # Pattern 5: single number (either verse in cur_ch or whole chapter)
        m5 = re.match(r"^(\d+)$", part)
        if m5:
            a = int(m5.group(1))
            if cur_ch is not None:
                results.append((bid, cur_ch, a, cur_ch, a))
            else:
                results.append((bid, a, 0, a, 0))
            continue

    # Merge overlapping or immediately adjacent verse ranges in the same (book, chapter),
    # e.g. "Isaiah 58:1-9a [9b-12]" -> 58:1-12, "Exodus 12:1-4 [5-10] 11-14" -> 12:1-14.
    merged = []
    for seg in results:
        if merged:
            pb, pc1, pv1, pc2, pv2 = merged[-1]
            sb, sc1, sv1, sc2, sv2 = seg
            if pb == sb and pc1 == pc2 == sc1 == sc2 and pv1 > 0 and sv1 > 0 and sv1 <= pv2 + 1:
                merged[-1] = (pb, pc1, min(pv1, sv1), pc2, max(pv2, sv2))
                continue
        merged.append(seg)
    return merged


def parse_reference_alts(ref_str: str):
    """Parse a scripture reference (including 'A or B' alternatives) into
    [(alt_idx, book_id, ch1, v1, ch2, v2), ...].

    Each 'or'-separated branch keeps its own alt_idx (0, 1, ...) so the reader
    can display every canonical alternative with its own heading and divider.
    """
    if not ref_str:
        return []
    alts = re.split(r"\s+or\s+", ref_str, flags=re.I)
    out = []
    for alt_idx, alt in enumerate(alts):
        for seg in _parse_single_alternative(alt.strip()):
            out.append((alt_idx, *seg))
    return out


def parse_reference(ref_str: str):
    """Parse a scripture reference string into a list of (book_id, ch1, v1, ch2, v2).

    v1=0, v2=0 means entire chapter(s). Handles complex RCL citations like:
      - 'Isaiah 58:1-9a (9b-12)'
      - 'Genesis 2:15-17; 3:1-7'
      - 'Psalm 105:1-6, 37-45'
      - 'Psalm 146:5-10 or Luke 1:46b-55'
      - 'Psalm 23'
      - 'Jude 17-25'
      - 'Genesis 18:1-15, (21:1-7)'
    """
    return [(bid, c1, v1, c2, v2) for (_, bid, c1, v1, c2, v2) in parse_reference_alts(ref_str)]
