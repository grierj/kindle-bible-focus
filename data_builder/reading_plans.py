"""365-day Bible reading plans: Genesis-to-Revelation and Chronological.

Both plans cover all 1,189 chapters of the 66-book Bible without mixing OT, NT,
and Psalms on the same day. Chapters are balanced across 365 days by verse count
so reading length stays comfortable (~80-95 verses/day) rather than lumping
huge chapters like Psalm 119 together.
"""

from bible_books import BOOKS, BOOK_BY_ID

# Standard chronological sequence of (book_id, ch_start, ch_end) blocks covering all 1,189 chapters
CHRONOLOGICAL_BLOCKS = [
    # Creation & Patriarchs (with Job placed in patriarchal era)
    (1, 1, 11),      # Genesis 1-11
    (18, 1, 42),     # Job 1-42
    (1, 12, 50),     # Genesis 12-50
    # Exodus & Wilderness
    (2, 1, 40),      # Exodus 1-40
    (3, 1, 27),      # Leviticus 1-27
    (4, 1, 36),      # Numbers 1-36
    (5, 1, 34),      # Deuteronomy 1-34
    (19, 90, 90),    # Psalm 90 (Moses)
    # Conquest & Judges
    (6, 1, 24),      # Joshua 1-24
    (7, 1, 21),      # Judges 1-21
    (8, 1, 4),       # Ruth 1-4
    # United Monarchy: Samuel, Saul, David & Davidic Psalms
    (9, 1, 31),      # 1 Samuel 1-31
    (10, 1, 24),     # 2 Samuel 1-24
    (13, 1, 29),     # 1 Chronicles 1-29
    (19, 1, 89),     # Psalms 1-89 (Books I-III)
    # Solomon & Wisdom Literature
    (11, 1, 11),     # 1 Kings 1-11
    (14, 1, 9),      # 2 Chronicles 1-9
    (22, 1, 8),      # Song of Solomon 1-8
    (20, 1, 31),     # Proverbs 1-31
    (21, 1, 12),     # Ecclesiastes 1-12
    # Divided Kingdom & Early Prophets
    (11, 12, 22),    # 1 Kings 12-22
    (12, 1, 17),     # 2 Kings 1-17
    (14, 10, 28),    # 2 Chronicles 10-28
    (31, 1, 1),      # Obadiah
    (29, 1, 3),      # Joel
    (32, 1, 4),      # Jonah
    (30, 1, 9),      # Amos
    (28, 1, 14),     # Hosea
    (33, 1, 7),      # Micah
    (23, 1, 66),     # Isaiah 1-66
    # Late Kingdom of Judah & Prophets before Exile
    (12, 18, 25),    # 2 Kings 18-25
    (14, 29, 36),    # 2 Chronicles 29-36
    (34, 1, 3),      # Nahum
    (36, 1, 3),      # Zephaniah
    (35, 1, 3),      # Habakkuk
    (24, 1, 52),     # Jeremiah 1-52
    (25, 1, 5),      # Lamentations 1-5
    # Babylonian Exile
    (26, 1, 48),     # Ezekiel 1-48
    (27, 1, 12),     # Daniel 1-12
    # Post-Exilic Return, Restoration & Remaining Psalms
    (15, 1, 6),      # Ezra 1-6
    (37, 1, 2),      # Haggai 1-2
    (38, 1, 14),     # Zechariah 1-14
    (17, 1, 10),     # Esther 1-10
    (15, 7, 10),     # Ezra 7-10
    (16, 1, 13),     # Nehemiah 1-13
    (39, 1, 4),      # Malachi 1-4
    (19, 91, 150),   # Psalms 91-150 (Books IV-V)
    # Gospels (clean complete books in narrative/chronological feel)
    (42, 1, 24),     # Luke
    (40, 1, 28),     # Matthew
    (41, 1, 16),     # Mark
    (43, 1, 21),     # John
    # Early Church & Epistles (approximate historical order)
    (44, 1, 14),     # Acts 1-14
    (59, 1, 5),      # James
    (48, 1, 6),      # Galatians
    (44, 15, 18),    # Acts 15-18
    (52, 1, 5),      # 1 Thessalonians
    (53, 1, 3),      # 2 Thessalonians
    (44, 19, 20),    # Acts 19-20
    (46, 1, 16),     # 1 Corinthians
    (47, 1, 13),     # 2 Corinthians
    (45, 1, 16),     # Romans
    (44, 21, 28),    # Acts 21-28
    (49, 1, 6),      # Ephesians
    (50, 1, 4),      # Philippians
    (51, 1, 4),      # Colossians
    (57, 1, 1),      # Philemon
    (54, 1, 6),      # 1 Timothy
    (56, 1, 3),      # Titus
    (60, 1, 5),      # 1 Peter
    (58, 1, 13),     # Hebrews
    (55, 1, 4),      # 2 Timothy
    (61, 1, 3),      # 2 Peter
    (65, 1, 1),      # Jude
    (62, 1, 5),      # 1 John
    (63, 1, 1),      # 2 John
    (64, 1, 1),      # 3 John
    (66, 1, 22),     # Revelation
]


def _expand_blocks(blocks):
    chapters = []
    for bid, c1, c2 in blocks:
        for ch in range(c1, c2 + 1):
            chapters.append((bid, ch))
    return chapters


def _partition_into_days(chapters, verse_counts, num_days=365):
    """Balanced sequential partition of chapters into exactly num_days days."""
    weights = [verse_counts.get((b, c), 25) for (b, c) in chapters]
    total = sum(weights)
    days = []
    idx = 0
    n = len(chapters)
    cum = 0
    for day in range(1, num_days + 1):
        target = (total * day) / num_days
        rem_days = num_days - day
        start = idx
        # Take at least 1 chapter
        cum += weights[idx]
        idx += 1
        while idx < n - rem_days:
            # Check if adding next chapter gets closer to target
            if abs((cum + weights[idx]) - target) <= abs(cum - target):
                cum += weights[idx]
                idx += 1
            else:
                break
        if day == num_days:
            idx = n
        days.append((day, chapters[start:idx]))
    return days


def format_chapter_list(ch_list):
    """Format [(book_id, ch), ...] into a readable label like 'Genesis 1-3' or 'Ruth 3-4; 1 Samuel 1'."""
    if not ch_list:
        return ""
    groups = []
    cur_b, cur_s, cur_e = ch_list[0][0], ch_list[0][1], ch_list[0][1]
    for b, c in ch_list[1:]:
        if b == cur_b and c == cur_e + 1:
            cur_e = c
        else:
            groups.append((cur_b, cur_s, cur_e))
            cur_b, cur_s, cur_e = b, c, c
    groups.append((cur_b, cur_s, cur_e))
    parts = []
    for b, s, e in groups:
        name = BOOK_BY_ID[b][1]
        if BOOK_BY_ID[b][5] == 1:
            parts.append(name)
        elif s == e:
            parts.append(f"{name} {s}")
        else:
            parts.append(f"{name} {s}-{e}")
    return "; ".join(parts)


def build_plans(verse_counts):
    gen_rev_chapters = [(b[0], ch) for b in BOOKS for ch in range(1, b[5] + 1)]
    chrono_chapters = _expand_blocks(CHRONOLOGICAL_BLOCKS)

    # Sanity check: chronological plan covers every chapter exactly once
    assert len(gen_rev_chapters) == 1189, f"Expected 1189, got {len(gen_rev_chapters)}"
    assert len(chrono_chapters) == 1189, f"Expected 1189 chrono, got {len(chrono_chapters)}"
    assert set(chrono_chapters) == set(gen_rev_chapters), "Chronological plan chapter mismatch!"

    return {
        "gen_rev": _partition_into_days(gen_rev_chapters, verse_counts, 365),
        "chronological": _partition_into_days(chrono_chapters, verse_counts, 365),
    }
