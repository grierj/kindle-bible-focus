# Kindle Bible Focus

A calm, offline-first standalone daily Bible reading appliance for a jailbroken 7th-generation Kindle Paperwhite (PW3, `1072×1448`, 300 ppi).

## Features
- **Daily Broadsheet Front Page:** Automatically computes the liturgical date and 3-year Revised Common Lectionary (Year A/B/C) slot using an offline Computus calendar.
- **Six Local Bible Translations:** BSB (Berean Standard Bible, default), NET (Free Personal Edition), WEB, KJV, ASV, and YLT — instant 1-tap switching preserving your exact verse.
- **Context Expansion & Full Bible Browser:** Expand any lectionary excerpt into its full chapter with one tap, navigate chapter-to-chapter, or jump to any of the 66 books.
- **Two 365-Day Reading Plans:** Genesis-to-Revelation and Chronological (balanced by verse count, no OT/NT/Psalm mixing), advancing at your own pace via *Done · Next*.
- **Optional Daily Psalm:** Cycles Psalms 1–150 with direct access to Spurgeon's *Treasury of David*.
- **Matched Historical Sermons:** All 3,550 public-domain C. H. Spurgeon sermons indexed by scripture reference, matched daily to your readings with repeat avoidance.
- **Local + Incremental Commentaries:**
  - **Adam Clarke's Commentary** (full Bible, preloaded offline)
  - **Matthew Henry's Complete Commentary** (full Bible, preloaded offline)
  - **Spurgeon's *Treasury of David*** (all 150 Psalms, preloaded offline)
  - **Enduring Word** (fetched politely on demand / daily sync over Wi-Fi, cached permanently in `state.db` with ETag + FNV-1a delta checks)
- **Broadsheet Sleep Screen:** Displays a framed daily front page cover with today's readings and a scripture quote when put to sleep.

## Architecture
- `data_builder/` — Desktop Python pipeline that builds `data/broadsheet.db` (~202 MB, read-only library).
- `app/` — Self-contained C application compiled statically for `arm-linux-musleabi` (`bible-focus-arm`, ~1.6 MB) using FreeType + SQLite3 + direct Kindle `mxcfb` EPDC framebuffer & `evdev` touch input.
- `state.db` (on Kindle) — Stored separately from `broadsheet.db` so rebuilding/expanding your static library never overwrites settings, progress, or your growing Enduring Word cache.

## Quick Commands
```bash
# Build both desktop preview binary and static ARM Kindle binary
make all

# Generate 1072x1448 PNG previews of all screens on desktop
make preview

# Deploy to Kindle over Wi-Fi SSH (default 192.168.6.35:2222)
./deploy/deploy.sh [kindle_ip] [port]
```
