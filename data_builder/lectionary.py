"""3-Year Revised Common Lectionary (RCL) Daily + Sunday parser & liturgical slot engine.

Maps every calendar date to a deterministic (lit_year, slot_key) so the offline
Kindle app computes the exact RCL Daily Lectionary for any date forever.
"""

import datetime
import re
import xml.etree.ElementTree as ET
from bs4 import BeautifulSoup


def easter_sunday(year: int) -> datetime.date:
    """Anonymous Gregorian algorithm (Computus) for Western Easter Sunday."""
    a = year % 19
    b = year // 100
    c = year % 100
    d = b // 4
    e = b % 4
    f = (b + 8) // 25
    g = (b - f + 1) // 3
    h = (19 * a + b - d - g + 15) % 30
    i = c // 4
    k = c % 4
    l = (32 + 2 * e + 2 * i - h - k) % 7
    m = (a + 11 * h + 22 * l) // 451
    month = (h + l - 7 * m + 114) // 31
    day = ((h + l - 7 * m + 114) % 31) + 1
    return datetime.date(year, month, day)


def advent1_sunday(year: int) -> datetime.date:
    """First Sunday of Advent: the Sunday closest to Nov 30 (Nov 27 .. Dec 3)."""
    nov30 = datetime.date(year, 11, 30)
    # Python weekday(): Mon=0 .. Sun=6
    # Distance to nearest Sunday:
    dow = (nov30.weekday() + 1) % 7  # Sun=0, Mon=1, ..., Sat=6
    if dow <= 3:
        return nov30 - datetime.timedelta(days=dow)
    return nov30 + datetime.timedelta(days=(7 - dow))


def baptism_sunday(year: int) -> datetime.date:
    """Baptism of the Lord: First Sunday after Epiphany (Jan 6)."""
    jan6 = datetime.date(year, 1, 6)
    dow = (jan6.weekday() + 1) % 7  # Sun=0..Sat=6
    days_ahead = 7 - dow if dow != 0 else 7
    return jan6 + datetime.timedelta(days=days_ahead)


def liturgical_slot(dt: datetime.date):
    """Return (lit_year, slot_key, season_name, day_label) for any Gregorian date.

    Note: The RCL Daily Readings Thu-Sat prepare for the upcoming Sunday, while
    Mon-Wed reflect on the preceding Sunday. We mirror this exact rule in C!
    """
    # Determine which liturgical year this date belongs to.
    # Remember: Thu/Fri/Sat immediately before Advent 1 already belong to the new RCL year!
    adv_this = advent1_sunday(dt.year)
    if dt >= adv_this - datetime.timedelta(days=3):
        lit_year_num = dt.year + 1
        adv_start = adv_this
        next_adv = advent1_sunday(dt.year + 1)
    else:
        lit_year_num = dt.year
        adv_start = advent1_sunday(dt.year - 1)
        next_adv = adv_this

    lit_year = {1: "A", 2: "B", 0: "C"}[lit_year_num % 3]
    easter = easter_sunday(lit_year_num)
    dow = (dt.weekday() + 1) % 7  # 0=Sun, 1=Mon, 2=Tue, 3=Wed, 4=Thu, 5=Fri, 6=Sat
    dow_names = ["Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"]
    dow_s = dow_names[dow]

    # Fixed Christmas/Epiphany dates
    if dt.month == 12 and dt.day == 24:
        return (lit_year, "FIXED:12-24", "Christmas", "Christmas Eve")
    if dt.month == 12 and dt.day == 25:
        return (lit_year, "FIXED:12-25", "Christmas", "Nativity of the Lord")
    if dt.month == 1 and dt.day == 1:
        return (lit_year, "FIXED:01-01", "Christmas", "New Year's Day / Holy Name")
    if dt.month == 1 and dt.day == 6:
        return (lit_year, "FIXED:01-06", "Epiphany", "Epiphany of the Lord")

    # Advent (from Thu before Advent 1 through Dec 23)
    days_from_adv = (dt - adv_start).days
    if -3 <= days_from_adv <= 27 and dt < datetime.date(adv_start.year, 12, 24):
        # Associate Thu-Sat with the upcoming Sunday, Sun-Wed with current Sunday
        week = (days_from_adv + 3) // 7 + 1  # 1..4
        if week <= 4:
            ordinal = ["First", "Second", "Third", "Fourth"][week - 1]
            lbl = f"{ordinal} Sunday of Advent" if dow == 0 else f"{dow_s} · Advent Week {week}"
            return (lit_year, f"ADV:{week}:{dow_s}", "Advent", lbl)

    # Christmas season (Dec 26 .. Jan 5)
    if (dt.month == 12 and dt.day >= 26) or (dt.month == 1 and dt.day <= 5):
        if dow == 0:
            which = 1 if (dt.month == 12) else 2
            lbl = "First Sunday after Christmas" if which == 1 else "Second Sunday after Christmas"
            return (lit_year, f"XMAS:SUN{which}", "Christmas", lbl)
        return (lit_year, f"FIXED:{dt.month:02d}-{dt.day:02d}", "Christmas", f"Christmas · {dt.strftime('%b %d')}")

    # Easter-anchored window: from Transfiguration Thu (Easter - 52) through Trinity Wed (Easter + 59)
    rel_easter = (dt - easter).days
    if -52 <= rel_easter <= 59:
        if -52 <= rel_easter <= -47:
            lbl = "Transfiguration Sunday" if rel_easter == -49 else f"{dow_s} · Transfiguration"
            return (lit_year, f"EASTER:{rel_easter}", "Epiphany", lbl)
        if rel_easter == -46:
            return (lit_year, "EASTER:-46", "Lent", "Ash Wednesday")
        if -45 <= rel_easter <= -8:
            # Lent 1..5
            sun_idx = (rel_easter + 45) // 7 + 1  # 1..5
            ord_s = ["First", "Second", "Third", "Fourth", "Fifth"][min(max(sun_idx - 1, 0), 4)]
            lbl = f"{ord_s} Sunday in Lent" if dow == 0 else f"{dow_s} · Lent Week {sun_idx}"
            return (lit_year, f"EASTER:{rel_easter}", "Lent", lbl)
        if rel_easter == -7:
            return (lit_year, "EASTER:-7", "Holy Week", "Palm / Passion Sunday")
        if -6 <= rel_easter <= -1:
            hw = {-6: "Monday of Holy Week", -5: "Tuesday of Holy Week", -4: "Wednesday of Holy Week",
                  -3: "Maundy Thursday", -2: "Good Friday", -1: "Holy Saturday"}[rel_easter]
            return (lit_year, f"EASTER:{rel_easter}", "Holy Week", hw)
        if rel_easter == 0:
            return (lit_year, "EASTER:0", "Easter", "Resurrection of the Lord")
        if 1 <= rel_easter <= 48:
            if rel_easter == 39:
                return (lit_year, "EASTER:39", "Easter", "Ascension of the Lord")
            wk = (rel_easter + 3) // 7 + 1
            ord_s = ["", "Second", "Third", "Fourth", "Fifth", "Sixth", "Seventh", "Eighth"][min(wk, 7)]
            lbl = f"{ord_s} Sunday of Easter" if dow == 0 else f"{dow_s} · Easter Week {wk}"
            return (lit_year, f"EASTER:{rel_easter}", "Easter", lbl)
        if rel_easter == 49:
            return (lit_year, "EASTER:49", "Pentecost", "Day of Pentecost")
        if 50 <= rel_easter <= 52:
            return (lit_year, f"EASTER:{rel_easter}", "Pentecost", f"{dow_s} after Pentecost")
        if 53 <= rel_easter <= 59:
            lbl = "Trinity Sunday" if rel_easter == 56 else f"{dow_s} · Trinity"
            return (lit_year, f"EASTER:{rel_easter}", "Pentecost", lbl)

    # Epiphany season (Jan 7 .. Transfiguration Thu-1)
    if dt < easter - datetime.timedelta(days=52):
        bap = baptism_sunday(lit_year_num)
        days_from_bap = (dt - bap).days
        if days_from_bap < -3:
            return (lit_year, f"FIXED:{dt.month:02d}-{dt.day:02d}", "Epiphany", f"After Epiphany · {dt.strftime('%b %d')}")
        wk = (days_from_bap + 3) // 7 + 1  # 1 = Baptism, 2..9 = Epiphany 2..9
        if wk == 1:
            lbl = "Baptism of the Lord" if dow == 0 else f"{dow_s} · Baptism of the Lord"
        else:
            ords = {2: "Second", 3: "Third", 4: "Fourth", 5: "Fifth", 6: "Sixth", 7: "Seventh", 8: "Eighth", 9: "Ninth"}
            lbl = f"{ords.get(wk, str(wk))} Sunday after Epiphany" if dow == 0 else f"{dow_s} · Epiphany Week {wk}"
        return (lit_year, f"EPIPH:{wk}:{dow_s}", "Epiphany", lbl)

    # Ordinary Time (Time after Pentecost): anchored backward from next Advent 1!
    # Proper 29 (Reign of Christ) = Sunday 7 days before next_adv.
    reign_of_christ = next_adv - datetime.timedelta(days=7)
    # Associate Thu-Sat with upcoming Sunday, Sun-Wed with current Sunday
    nearest_sun = dt + datetime.timedelta(days=(7 - dow if dow >= 4 else -dow))
    weeks_before_reign = (reign_of_christ - nearest_sun).days // 7
    proper_num = 29 - weeks_before_reign
    if proper_num == 29:
        lbl = "Reign of Christ (Proper 29)" if dow == 0 else f"{dow_s} · Proper 29"
    else:
        lbl = f"Proper {proper_num}" if dow == 0 else f"{dow_s} · Proper {proper_num}"
    return (lit_year, f"PROPER:{proper_num}:{dow_s}", "Ordinary Time", lbl)


def _norm_title(t: str) -> str:
    s = t.lower().strip()
    s = s.replace("presentaiton", "presentation")
    s = re.sub(r"[^a-z0-9]+", " ", s).strip()
    return s


def load_sunday_xml(xml_path: str):
    """Load Sunday & holiday lessons from rcl_lect.xml -> dict[(year, norm_name)] = (name, [refs])."""
    tree = ET.parse(xml_path)
    root = tree.getroot()
    out = {}
    for y_el in root.findall("year"):
        yr = y_el.attrib.get("name", "").strip()
        proper_idx = 3  # First "Sunday between May 24..." is Proper 3 through Proper 28
        for d_el in y_el.findall("day"):
            name = d_el.attrib.get("name", "").strip()
            lessons = []
            for l_el in sorted(d_el.findall("lesson"), key=lambda x: int(x.attrib.get("order", "0"))):
                txt = (l_el.text or "").strip()
                if txt:
                    lessons.append(txt)
            if lessons:
                out[(yr, _norm_title(name))] = (name, lessons)
                if name.lower().startswith("sunday between "):
                    out[(yr, f"proper {proper_idx}")] = (f"Proper {proper_idx}", lessons)
                    proper_idx += 1
    return out


def _match_sunday_lessons(sunday_map, yr, title_text):
    nt = _norm_title(title_text)
    # Direct match
    for ykey in (yr, "holidays"):
        if (ykey, nt) in sunday_map:
            return sunday_map[(ykey, nt)][1]
    # Proper number match (e.g. "Proper 14 (19)" -> "proper 14")
    m = re.search(r"proper\s+(\d+)", nt)
    if m:
        p = f"proper {m.group(1)}"
        if (yr, p) in sunday_map:
            return sunday_map[(yr, p)][1]
    # Common alias mappings between Vanderbilt titles and rcl_lect.xml titles
    alias_map = {
        "nativity of the lord proper i": "christmas proper i",
        "nativity of the lord proper ii": "christmas proper ii",
        "nativity of the lord proper iii": "christmas proper iii",
        "christmas eve": "christmas proper i",
        "christmas day": "christmas proper iii",
        "first sunday after christmas day": "first sunday after christmas day",
        "second sunday after christmas day": "second sunday after christmas day",
        "epiphany of the lord": "epiphany of the lord",
        "baptism of the lord": "baptism of the lord",
        "transfiguration sunday": "last sunday after the epiphany",
        "maundy thursday": "holy thursday",
        "liturgy of the palms": "liturgy of the palms",
        "liturgy of the passion": "liturgy of the passion",
        "palm passion sunday": "liturgy of the palms",
        "resurrection of the lord": "easter day",
        "easter vigil": "easter vigil",
        "ascension of the lord": "ascension of the lord",
        "day of pentecost": "day of pentecost",
        "trinity sunday": "trinity sunday",
        "reign of christ": "christ the king",
        "all saints day": "all saints",
        "thanksgiving day": "thanksgiving",
        "holy name of jesus": "holy name of jesus",
        "new year s day": "holy name of jesus",
        "presentation of the lord": "presentation of the lord",
    }
    for prefix, target in alias_map.items():
        if prefix in nt:
            for (yk, k), (_, lessons) in sunday_map.items():
                if yk in (yr, "holidays") and target in k:
                    return lessons
    # Fallback for Thanksgiving Day (classic RCL Thanksgiving readings)
    if "thanksgiving" in nt:
        return ["Deuteronomy 26:1-11", "Psalm 100", "Philippians 4:4-9", "John 6:25-35"]
    return []


def parse_vanderbilt_daily(html_path: str, expected_year: str, sunday_map: dict):
    """Parse Vanderbilt daily_X.html into list of lectionary records."""
    soup = BeautifulSoup(open(html_path, encoding="utf-8", errors="ignore").read(), "lxml")
    entries = []
    for li in soup.select("li.reading"):
        rid = li.get("id", "").strip()
        if not re.match(r"^\d{8}$", rid):
            continue
        mm, dd, yyyy = int(rid[0:2]), int(rid[2:4]), int(rid[4:8])
        try:
            dt = datetime.date(yyyy, mm, dd)
        except ValueError:
            continue

        lit_yr, slot_key, season, default_label = liturgical_slot(dt)

        # Extract scripture readings or liturgical day title
        a_tags = li.find_all("a")
        refs = []
        title = default_label

        # Check if this entry has semi-continuous + complementary tracks; prefer complementary (or first track)
        full_txt = li.get_text(" ", strip=True)
        # Remove leading date prefix
        date_span = li.find("span", class_="date")
        date_txt = date_span.get_text(" ", strip=True) if date_span else ""
        body_txt = full_txt[len(date_txt):].strip() if date_txt and full_txt.startswith(date_txt) else full_txt

        # Check for BibleGateway hrefs (weekdays!)
        bg_hrefs = [a.get("href", "") for a in a_tags if "biblegateway.com" in a.get("href", "")]
        if bg_hrefs:
            # Prefer Complementary track if multiple links exist, else first link
            chosen_href = bg_hrefs[-1] if ("Complementary" in body_txt and len(bg_hrefs) > 1) else bg_hrefs[0]
            m = re.search(r"search=([^&]+)", chosen_href)
            if m:
                raw_q = m.group(1).strip()
                # Split by semicolons into individual passages, keeping chapter-only
                # continuations (e.g. "Exodus 14:10-31; 15:20-21") attached to their book.
                for part in raw_q.split(";"):
                    part = part.strip()
                    if not part:
                        continue
                    if refs and re.match(r"^\d+\s*:\s*\d+", part):
                        refs[-1] = f"{refs[-1]}; {part}"
                    else:
                        refs.append(part)
        else:
            # Sunday or Feast Day linking to Vanderbilt texts/
            day_span = li.find("span", class_="liturgical-day")
            if day_span:
                title = day_span.get_text(" ", strip=True)
            else:
                title = body_txt or default_label
            refs = _match_sunday_lessons(sunday_map, lit_yr, title)

        entries.append({
            "iso_date": dt.isoformat(),
            "lit_year": lit_yr,
            "slot_key": slot_key,
            "season": season,
            "title": title,
            "readings": refs,
        })
    return entries
