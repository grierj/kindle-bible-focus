"""Pure-Python reader for CrossWire SWORD zText / zCom / zCom4 ZIP modules.

Uses canonical KJV versification (matching CrossWire Clarke, TDavid, NETfree).
"""

import html
import re
import struct
import zipfile
import zlib

# Standard SWORD KJV versification: verse counts per chapter for all 66 books.
# Books 1..39 = OT (testament 1), Books 40..66 = NT (testament 2).
# In SWORD's KJV index, each testament has:
#   index 0: module header
#   index 1: testament header
#   then for each book in the testament:
#     book header (1 slot)
#     for each chapter in book:
#       chapter header (1 slot)
#       verses 1..N (N slots)


def build_kjv_index(verse_counts_by_book_ch):
    """Build mapping (testament, book_id, chapter, verse) -> sword_verse_idx.

    verse_counts_by_book_ch: dict[(book_id, ch)] -> max_verse (from KJV).
    """
    ot_map = {}
    nt_map = {}

    for testament, book_range, target in ((1, range(1, 40), ot_map), (2, range(40, 67), nt_map)):
        idx = 2  # skip [0] module intro and [1] testament intro
        for bid in book_range:
            idx += 1  # book intro
            ch = 1
            while (bid, ch) in verse_counts_by_book_ch:
                vmax = verse_counts_by_book_ch[(bid, ch)]
                target[(bid, ch, 0)] = idx  # chapter intro
                idx += 1
                for v in range(1, vmax + 1):
                    target[(bid, ch, v)] = idx
                    idx += 1
                ch += 1
    return ot_map, nt_map


def clean_osis_text(raw: str, strip_titles: bool = False) -> str:
    """Convert SWORD OSIS/ThML/GBF XML commentary or verse markup into clean readable text."""
    if not raw:
        return ""
    s = raw
    # Remove XML/OSIS notes/strongs/morphology/editorial tags cleanly
    s = re.sub(r"<note\b[^>]*>.*?</note>", "", s, flags=re.S | re.I)
    if strip_titles:
        s = re.sub(r"<title\b[^>]*>.*?</title>", "", s, flags=re.S | re.I)
    else:
        s = re.sub(r"<title\b[^>]*>(.*?)</title>", r"\n\1\n", s, flags=re.S | re.I)
    s = re.sub(r"<(p|div|lb|l|br)\b[^>]*/?>", "\n", s, flags=re.I)
    s = re.sub(r"</(p|div|l|lg|q|blockquote|item)>", "\n", s, flags=re.I)
    # Strip all remaining tags
    s = re.sub(r"<[^>]+>", "", s)
    s = html.unescape(s)
    # Normalize whitespace while preserving paragraphs
    s = s.replace("\r\n", "\n").replace("\r", "\n")
    lines = [re.sub(r"[ \t]+", " ", ln).strip() for ln in s.split("\n")]
    out = []
    blank = False
    for ln in lines:
        if not ln:
            if out and not blank:
                out.append("")
                blank = True
        else:
            out.append(ln)
            blank = False
    return "\n".join(out).strip()


def read_sword_zip(zip_path: str, verse_counts_by_book_ch: dict, strip_titles: bool = False):
    """Yield (book_id, chapter, verse, cleaned_text) from a SWORD zText/zCom/zCom4 ZIP."""
    ot_map, nt_map = build_kjv_index(verse_counts_by_book_ch)

    with zipfile.ZipFile(zip_path, "r") as zf:
        conf_name = [n for n in zf.namelist() if n.endswith(".conf")][0]
        conf_txt = zf.read(conf_name).decode("utf-8", "ignore")
        mod_drv = ""
        for ln in conf_txt.splitlines():
            if ln.startswith("ModDrv="):
                mod_drv = ln.split("=", 1)[1].strip()
        is_4byte = mod_drv.endswith("4")  # zCom4 / zText4 uses <III (12 bytes) in .bzv

        def find_member(suffix):
            for n in zf.namelist():
                if n.lower().endswith("/" + suffix) or n.lower() == suffix:
                    return n
            return None

        for prefix, vmap in (("ot", ot_map), ("nt", nt_map)):
            bzs_name = find_member(f"{prefix}.bzs")
            bzv_name = find_member(f"{prefix}.bzv")
            bzz_name = find_member(f"{prefix}.bzz")
            if not (bzs_name and bzv_name and bzz_name):
                continue

            bzs = zf.read(bzs_name)
            bzv = zf.read(bzv_name)
            bzz = zf.read(bzz_name)

            # Parse block index (.bzs): 12 bytes per block: (offset, comp_size, uncomp_size)
            n_blocks = len(bzs) // 12
            blocks = [struct.unpack_from("<III", bzs, i * 12) for i in range(n_blocks)]
            block_cache = {}

            def get_block(bnum):
                if bnum not in block_cache:
                    if bnum >= n_blocks:
                        block_cache[bnum] = b""
                    else:
                        off, csz, usz = blocks[bnum]
                        try:
                            block_cache[bnum] = zlib.decompress(bzz[off:off + csz])
                        except Exception:
                            block_cache[bnum] = b""
                return block_cache[bnum]

            rec_size = 12 if is_4byte else 10
            rec_fmt = "<III" if is_4byte else "<IIH"
            n_recs = len(bzv) // rec_size

            # Track previously seen (bnum, voff, vsz) to avoid duplicating linked range entries
            seen_spans = set()
            for (bid, ch, v), idx in sorted(vmap.items()):
                if idx >= n_recs:
                    continue
                bnum, voff, vsz = struct.unpack_from(rec_fmt, bzv, idx * rec_size)
                if vsz == 0:
                    continue
                span_key = (bnum, voff, vsz)
                if span_key in seen_spans:
                    continue
                seen_spans.add(span_key)
                blk = get_block(bnum)
                raw_bytes = blk[voff:voff + vsz]
                txt = clean_osis_text(raw_bytes.decode("utf-8", "ignore"), strip_titles=strip_titles)
                if txt:
                    yield (bid, ch, v, txt)
