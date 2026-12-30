# Kindle Bible Focus

A focused, offline-first daily Bible reading broadsheet for a jailbroken Kindle (built and tested for the 7th-generation Kindle Paperwhite / PW3, `1072×1448`, 300 ppi).

It turns a Kindle into a calm, distraction-free daily scripture appliance: open it to a newspaper-style front page showing today's liturgical date, Revised Common Lectionary readings, your reading plan progress, a daily Psalm, and a matched historical sermon—all rendered directly to the e-ink framebuffer with no menus, store prompts, or notifications.

## What It Does
- **Daily Broadsheet Front Page:** Automatically computes the liturgical date and 3-year Revised Common Lectionary (Year A/B/C) readings offline via a built-in Computus calendar.
- **Six Offline Bible Translations:** BSB (Berean Standard Bible, default), NET (Free Personal Edition), WEB, KJV, ASV, and YLT, with instant one-tap switching that keeps your exact verse.
- **Full Chapter Expansion & Bible Browser:** Expand any lectionary excerpt into its full chapter with one tap, page through chapters, or jump to any of the 66 books.
- **Two 365-Day Reading Plans:** Genesis-to-Revelation and Chronological (balanced by verse count), advancing at your own pace with *Done · Next*.
- **Daily Psalm:** Cycles through Psalms 1–150 with direct links to Spurgeon's *Treasury of David*.
- **Matched Historical Sermons:** Indexes 3,550 public-domain C. H. Spurgeon sermons by scripture reference and matches one to your daily readings while avoiding repeats.
- **Offline + Optional Wi-Fi Commentaries:**
  - **Adam Clarke's Commentary** (full Bible, offline)
  - **Matthew Henry's Complete Commentary** (full Bible, offline)
  - **Spurgeon's *Treasury of David*** (all 150 Psalms, offline)
  - **Enduring Word** (optional on-demand / daily Wi-Fi sync, cached permanently in `state.db`)
- **Broadsheet Sleep Screen:** Displays a framed daily cover with today's readings and a scripture quote when the Kindle sleeps.

## Installation

### 1. Jailbreak Your Kindle
Kindle Bible Focus runs as a native ARM Linux binary directly on the Kindle's e-ink display, so your Kindle must be jailbroken first (with KUAL / scriptlet support and optionally SSH/USBNetwork for easy wireless deployment).

Good up-to-date resources for jailbreaking and setting up homebrew on a Kindle:
- **[Kindle Modding Wiki](https://kindlemodding.org/)** & **[Kindle Jailbreaking Guide](https://kindlemodding.org/jailbreaking/)** — Clear, modern step-by-step jailbreak instructions (including WinterBreak and LanguageBreak), post-jailbreak hotfix setup, and KUAL/MRPI installation.
- **[MobileRead — Kindle Developer's Corner](https://www.mobileread.com/forums/forumdisplay.php?f=150)** — The primary community forum for Kindle jailbreaks, firmware notes, and native apps.
- **[MobileRead — Kindle Hacks Information Wiki](https://wiki.mobileread.com/wiki/Kindle_Hacks_Information)** — Reference index of Kindle models, jailbreak methods, and extensions.
- **[NiLuJe's Hack Snapshots (MobileRead)](https://www.mobileread.com/forums/showthread.php?t=225030)** — Packages for **KUAL**, **MRPI** (MobileRead Package Installer), and **USBNetwork** (enables SSH over USB or Wi-Fi).
- **[KOReader Kindle Installation Guide](https://github.com/koreader/koreader/wiki/Installation-on-Kindle-devices)** — Another concise walkthrough covering jailbreak prerequisites, KUAL, and launching native apps.

> **Tip:** Check your Kindle's exact model and firmware version before starting, and enable Airplane Mode while jailbreaking so Amazon doesn't push an automatic firmware update.

### 2. Build the Offline Library (`data/broadsheet.db`)
On your computer (Linux/macOS with Python 3), place the public-domain/free source files in `.cache/` (see `data_builder/build_db.py` for the expected filenames: BSB, WEB, KJV, ASV, YLT, NET Free, RCL daily lectionary, Spurgeon sermons, and SWORD commentaries) and build the read-only SQLite library:

```bash
python3 data_builder/build_db.py
```

This creates `data/broadsheet.db` (~200 MB).

### 3. Build the Kindle Binary
The app is a self-contained C program (`app/`) statically linked against `musl`, `FreeType`, and `SQLite3` for `arm-linux-musleabi` (expected under `.toolchain/` — see `Makefile`).

```bash
# Build the static ARM binary for Kindle (bible-focus-arm)
make arm

# Optional: build desktop preview binary and render 1072x1448 PNG previews
make desktop
make preview
```

### 4. Copy to Your Kindle
**Option A — Deploy over SSH (USBNetwork / Wi-Fi SSH):**
```bash
./deploy/deploy.sh <kindle_ip> [ssh_port]
# Default: 192.168.6.35 port 2222
```

**Option B — Copy manually over USB storage:**
Mount your Kindle over USB and copy the files to its user storage (`/mnt/us/`):
- `bible-focus-arm` → `/mnt/us/bible-focus/bible-focus`
- `data/broadsheet.db` → `/mnt/us/bible-focus/broadsheet.db`
- `deploy/BibleFocus.sh` → `/mnt/us/documents/BibleFocus.sh` (and optionally `/mnt/us/bible-focus/launch.sh`)

### 5. Launch
Open **Bible Focus** (`BibleFocus.sh`) from your Kindle's library (via scriptlet support) or launch `/mnt/us/bible-focus/launch.sh` from KUAL or SSH. On exit, the launcher cleanly restores the standard Kindle UI.

## Project Layout
- `app/` — Standalone C application using FreeType, SQLite3, Kindle `mxcfb` framebuffer, and `evdev` touch input.
- `data_builder/` — Python pipeline that compiles texts, lectionary, reading plans, sermons, and commentaries into `data/broadsheet.db`.
- `deploy/` — Kindle launcher scriptlet (`BibleFocus.sh`) and SSH deployment helper (`deploy.sh`).
- `state.db` (created on Kindle in `/mnt/us/bible-focus/`) — Keeps your settings, reading progress, and cached Enduring Word commentaries separate from `broadsheet.db` so rebuilding the library never wipes your state.

