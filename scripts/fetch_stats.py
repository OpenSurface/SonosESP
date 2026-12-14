#!/usr/bin/env python3
"""Pull anonymous panel stats from GoatCounter into docs/public/stats.json.

Run by .github/workflows/deploy-pages.yml (daily, and on every site deploy)
with GC_KEY held as a repo secret, so the API token never reaches the published site — only the aggregate numbers do.

The firmware pings /boot/<version>/<4|7>in once per startup, so a path hit is a
panel boot and the country comes from GoatCounter's server-side IP lookup. No
identifier is involved at any point; see PRIVACY.md. A panel whose update rolled
back also sends one /rolledback/<version>/<4|7>in hit. The boot total and the
version breakdown below match /boot/ paths only, so it never counts as a boot,
and it comes from a panel that pinged /boot/ moments earlier on the same boot.

Writes a file shaped for StatsPanel.vue:

    {
      "panels":   1234,
      "updated":  "2026-09-25T04:17:00Z",
      "countries": [{"code": "CA", "name": "Canada", "count": 42}, ...],
      "versions":  [{"version": "2.1.2", "count": 900}, ...]
    }

Fails loudly on a broken response rather than writing a zeroed file: a bad
number on the homepage is worse than yesterday's number.
"""

import json
import os
import re
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from datetime import datetime, timezone, timedelta
from pathlib import Path

SITE = os.environ.get("GC_SITE", "pizza")
KEY = os.environ.get("GC_KEY")
BASE = f"https://{SITE}.goatcounter.com/api/v0"
OUT = Path(__file__).resolve().parent.parent / "docs" / "public" / "stats.json"

# 30 days: "panels seen in the last month" is the honest reading of an
# at-boot ping. A device unplugged for six weeks is not a running panel.
WINDOW_DAYS = 30


# GoatCounter 404s intermittently on endpoints that exist.
#
# Observed twice: 2026-09-25 and 2026-09-28, both `GET /api/v0/stats/hits`
# returning 404 {"error":"not found"} on a window that had data. It is not the
# URL and it is not the token - two manual runs 82 SECONDS apart on 2026-09-25
# disagreed, one 404 and one clean, and GoatCounter's own docs say auth
# problems are 401 (missing/incorrect key) and 403 (insufficient permission),
# never 404. So the route is right and the failure is on their side.
#
# 401/403 are NOT retried: those mean the secret is actually wrong, and hiding
# that behind three retries would turn a five-minute fix into a mystery.
RETRY_ON = {404, 429, 500, 502, 503, 504}
RETRIES = 4
RETRY_WAIT_S = 6


def api(path, params=None):
    url = f"{BASE}{path}"
    if params:
        # doseq so a list value repeats the key, which is how include_paths is
        # passed rather than as one comma-joined string.
        url += "?" + urllib.parse.urlencode(params, doseq=True)
    req = urllib.request.Request(
        url,
        headers={
            "Authorization": f"Bearer {KEY}",
            "Content-Type": "application/json",
            "User-Agent": "SonosESP-stats/1.0 (+https://github.com/OpenSurface/SonosESP)",
        },
    )
    for attempt in range(1, RETRIES + 1):
        try:
            with urllib.request.urlopen(req, timeout=30) as r:
                if attempt > 1:
                    print(f"  recovered on attempt {attempt}", file=sys.stderr)
                return json.loads(r.read().decode())
        except urllib.error.HTTPError as e:
            # Print the URL and GoatCounter's own message. The first version
            # reported only the status code, which for a 404 says nothing about
            # whether the path, the parameters or the token were at fault.
            body = ""
            try:
                body = e.read().decode()[:500]
            except Exception:  # noqa: BLE001
                pass
            print(f"  request : GET {url}", file=sys.stderr)
            print(f"  response: {e.code} {e.reason}  (attempt {attempt}/{RETRIES})",
                  file=sys.stderr)
            if body:
                print(f"  body    : {body}", file=sys.stderr)
            if e.code not in RETRY_ON or attempt == RETRIES:
                raise
        except urllib.error.URLError as e:
            print(f"  request : GET {url}", file=sys.stderr)
            print(f"  network : {e.reason}  (attempt {attempt}/{RETRIES})", file=sys.stderr)
            if attempt == RETRIES:
                raise
        time.sleep(RETRY_WAIT_S)


def _vtuple(v):
    return tuple(int(x) for x in v.split("."))


def released_versions():
    """Every x.y.z this repo has published, or None if GitHub can't be asked.

    The counter takes a ping from anything that sends one, and forks that kept
    our analytics report their own numbering: on 2026-12-12 the homepage listed
    v2.10.11, v2.10.8, v2.10.4, v2.8.5 and v2.5.1 as "firmware in the wild"
    when the newest SonosESP release was 2.4.1.
    """
    tags = set()
    try:
        for page in range(1, 6):
            req = urllib.request.Request(
                "https://api.github.com/repos/OpenSurface/SonosESP/releases"
                f"?per_page=100&page={page}",
                headers={"User-Agent": "SonosESP-stats/1.0",
                         "Accept": "application/vnd.github+json"},
            )
            with urllib.request.urlopen(req, timeout=20) as r:
                rows = json.loads(r.read().decode())
            for row in rows:
                m = re.match(r"^v?([0-9]+\.[0-9]+\.[0-9]+)$", row.get("tag_name", ""))
                if m:
                    tags.add(m.group(1))
            if len(rows) < 100:
                break
    except Exception as e:  # noqa: BLE001 - the ceiling rule below still applies
        print(f"  GitHub releases unavailable ({e}); using the version ceiling only.",
              file=sys.stderr)
        return None
    return tags or None


def version_ceiling():
    """The newest release, from version.json in the checkout. No panel can be
    running a SonosESP version newer than this, so anything above it is not ours."""
    try:
        v = json.loads((OUT.parent.parent.parent / "version.json").read_text())["version"]
        return _vtuple(re.match(r"^[0-9]+\.[0-9]+\.[0-9]+", v).group(0))
    except Exception as e:  # noqa: BLE001
        print(f"  version.json unreadable ({e}); not filtering by version.", file=sys.stderr)
        return None


def main():
    if not KEY:
        print("GC_KEY not set", file=sys.stderr)
        return 1

    # RFC3339 date-times rounded to the hour, per the API spec: start and end are
    # declared format=date-time and documented as "should be rounded to the
    # hour". The first version sent plain YYYY-MM-DD dates.
    end = datetime.now(timezone.utc).replace(minute=0, second=0, microsecond=0)
    start = end - timedelta(days=WINDOW_DAYS)
    fmt = "%Y-%m-%dT%H:%M:%SZ"
    window = {
        "start": start.strftime(fmt),
        "end": end.strftime(fmt),
    }

    try:
        hits = api("/stats/hits", window)

        boot_paths = [
            row.get("path", "")
            for row in hits.get("hits", [])
            if re.match(r"^/boot/v?[0-9]+\.[0-9]+\.[0-9]+/(4|7)in/?$", row.get("path", ""))
        ]

        # Locations are fetched UNFILTERED, on purpose.
        #
        # This previously passed include_paths + path_by_name to restrict the
        # breakdown to boot pings, which sounded strictly more correct. Measured
        # against reality it was worse: the filtered call dropped Canada entirely
        # from a window in which a Canadian panel had demonstrably pinged, and
        # returned 1 per country where the unfiltered call returned real counts.
        # GoatCounter appears to report locations per session rather than per
        # hit, and combining that with a path filter produces something that does
        # not answer "where are the panels".
        #
        # Unfiltered is not perfectly clean either — it counts any request to the
        # site, not only boots — but this site receives essentially nothing else,
        # and a list that includes every country with a panel beats a tidier one
        # that silently omits them. The counts are not published (see the docs
        # component), only the names, so the residual noise costs nothing.
        countries_raw = api("/stats/locations", window)

        # Raw responses to the job log, never to the published file.
        #
        # These numbers have been wrong twice in ways that only showed up after
        # publishing -- boots counted as panels, then a country breakdown that
        # included non-panel traffic. Both took a guess-and-redeploy cycle to
        # spot. Printing what the API actually returned turns the next surprise
        # into something readable in the log instead of another round trip.
        print(f"  boot paths in window : {boot_paths}", file=sys.stderr)
        print(f"  locations raw        : {json.dumps(countries_raw)[:600]}", file=sys.stderr)
        print(f"  hits raw (truncated) : {json.dumps(hits.get('hits', []))[:600]}", file=sys.stderr)
    except urllib.error.HTTPError as e:
        print(f"GoatCounter API returned {e.code}: {e.reason}", file=sys.stderr)
        return 1
    except Exception as e:  # noqa: BLE001 - any failure must not write a bad file
        print(f"GoatCounter API call failed: {e}", file=sys.stderr)
        return 1

    # Version and panel size live in the path: /boot/<version>/<4|7>in
    # Only versions SonosESP actually released count, in the boot total too:
    # a fork's boots are not SonosESP startups.
    known = released_versions()
    ceiling = version_ceiling()
    versions = {}
    dropped = {}
    total_hits = 0
    for row in hits.get("hits", []):
        path = row.get("path", "")
        count = int(row.get("count", 0))
        m = re.match(r"^/boot/v?([0-9]+\.[0-9]+\.[0-9]+)/(4|7)in/?$", path)
        if not m:
            continue
        v = m.group(1)
        if (known is not None and v not in known) or (ceiling and _vtuple(v) > ceiling):
            dropped[v] = dropped.get(v, 0) + count
            continue
        total_hits += count
        versions[v] = versions.get(v, 0) + count
    if dropped:
        print(f"  not SonosESP releases, left out: {dropped}", file=sys.stderr)

    if total_hits == 0:
        print("No /boot/* hits in the window — refusing to publish a zero.",
              file=sys.stderr)
        return 1

    # The headline figure comes from the public counter, NOT from summing hits.
    #
    # /api/v0/stats/hits returns raw hits per path and the response carries no
    # per-path unique count (goatcounter.HitList has 'count' and nothing else),
    # so summing it counts BOOTS, not panels: a device that reboots three times
    # appears as three. For a number labelled "panels running SonosESP" that is
    # simply wrong, and it is why this read 8 while the README badge read 5.
    #
    # /counter/TOTAL.json gives GoatCounter's own unique-visitor count, which is
    # the closest thing to a device count available here — this site receives
    # nothing but boot pings, so a visitor is a panel. It is also exactly what
    # the README badge reads, so the badge and the page can no longer disagree.
    #
    # Still an approximation: sessions expire, so a panel seen across many weeks
    # can count more than once. The hit totals remain useful as *proportions*,
    # which is all the version and country breakdowns need them for.
    panels = total_hits   # fallback if the public counter is disabled
    try:
        req = urllib.request.Request(
            f"https://{SITE}.goatcounter.com/counter/TOTAL.json",
            headers={"User-Agent": "SonosESP-stats/1.0"},
        )
        with urllib.request.urlopen(req, timeout=20) as r:
            payload = json.loads(r.read().decode())
        # The counter returns formatted strings, e.g. {"count_unique": "1,234"}
        raw = str(payload.get("count_unique") or payload.get("count") or "")
        cleaned = re.sub(r"[^0-9]", "", raw)
        if cleaned:
            panels = int(cleaned)
    except Exception as e:  # noqa: BLE001 - falling back is correct, not fatal
        print(f"Public counter unavailable ({e}); falling back to hit total.",
              file=sys.stderr)

    countries = [
        {
            "code": (c.get("id") or "").upper(),
            "name": c.get("name") or c.get("id") or "Unknown",
            "count": int(c.get("count", 0)),
        }
        for c in countries_raw.get("stats", [])
        if int(c.get("count", 0)) > 0
    ]
    countries.sort(key=lambda c: -c["count"])

    out = {
        "panels": panels,
        "boots": total_hits,
        "updated": end.replace(microsecond=0).isoformat().replace("+00:00", "Z"),
        "windowDays": WINDOW_DAYS,
        "countries": countries,
        "versions": sorted(
            ({"version": v, "count": n} for v, n in versions.items()),
            key=lambda x: -x["count"],
        ),
    }

    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(json.dumps(out, indent=2) + "\n", encoding="utf-8")
    print(f"Wrote {OUT} — {panels} panels ({total_hits} boots) "
          f"across {len(countries)} countries")
    return 0


if __name__ == "__main__":
    sys.exit(main())
