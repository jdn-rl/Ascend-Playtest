"""Download ranked replays and metadata from Ballchasing and decode them with rrrocket.

    python fetch_ranked_replays.py ranked-duels <out dir> <rrrocket.exe> [matches per rank]

Every player in a kept match has to be in the same named rank. Each match keeps <id>.json (metadata),
<id>.replay and <id>.replay.json. Finished matches are skipped, so it can be stopped and restarted.
The token comes from BALLCHASING_TOKEN, also when only the Windows user environment has it.
"""
import json
from datetime import datetime, timedelta, timezone
import os
from pathlib import Path
import subprocess
import sys
import time
from urllib.error import HTTPError, URLError
from urllib.parse import urlencode
from urllib.request import Request, urlopen

API = "https://ballchasing.com/api/replays"
RANKS = ("bronze", "silver", "gold", "platinum", "diamond", "champion", "grand-champion", "supersonic-legend")


def token():
    value = os.environ.get("BALLCHASING_TOKEN")
    if not value:
        import winreg
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, "Environment") as key:
            value = winreg.QueryValueEx(key, "BALLCHASING_TOKEN")[0]
    return value.strip()


TOKEN = token()
MAX_RETRY_WAIT = 600


def get(url):
    if not url.startswith(API):
        raise ValueError("Unexpected address")  # The token only ever goes to Ballchasing.
    wait = 5
    while True:
        try:
            request = Request(url, headers={"User-Agent": "replay-fetch"})
            request.add_unredirected_header("Authorization", TOKEN)  # Never passed on if the site redirects.
            with urlopen(request, timeout=90) as r:
                data = r.read()
            time.sleep(1.1)
            return data
        except HTTPError as error:
            if error.code in (401, 403):
                sys.exit(f"Ballchasing refused the token ({error.code})")
            if error.code == 404:
                return None
            if error.code == 429:
                retry_after = error.headers.get("Retry-After", "")
                if retry_after.isdecimal():
                    retry_seconds = int(retry_after)
                    if retry_seconds > MAX_RETRY_WAIT:
                        retry_at = datetime.now(timezone.utc) + timedelta(seconds=retry_seconds)
                        print(f"Ballchasing download quota reached. Resume after {retry_at:%Y-%m-%d %H:%M:%S UTC}.", flush=True)
                        sys.exit(75)
                    wait = max(wait, retry_seconds)
            print(f"  HTTP {error.code}, waiting {wait} s", flush=True)
        except (URLError, TimeoutError, ConnectionError) as error:
            print(f"  {type(error).__name__}, waiting {wait} s", flush=True)
        time.sleep(wait)
        wait = min(wait * 2, MAX_RETRY_WAIT)


def band(rank_id):
    return rank_id.rsplit("-", 1)[0] if rank_id[-1:] in "123" else rank_id


def suitable(match, rank, players):
    cars = match.get("blue", {}).get("players", []) + match.get("orange", {}).get("players", [])
    return (len(cars) == players and match.get("duration", 0) >= 200 and match.get("rocket_league_id")
            and all(band((p.get("rank") or {}).get("id", "")) == rank for p in cars))


def candidates(playlist, rank, players, seen):
    """Matching replays, newest first, at most three from one uploader."""
    low, high = (rank, rank) if rank == "supersonic-legend" else (rank + "-1", rank + "-3")
    url = API + "?" + urlencode({"playlist": playlist, "min-rank": low, "max-rank": high, "count": 200,
                                 "sort-by": "replay-date", "sort-dir": "desc"})
    uploads = {}
    while url:
        page = json.loads(get(url) or b"{}")
        for match in page.get("list", []):
            owner = (match.get("uploader") or {}).get("steam_id")
            if match.get("rocket_league_id") in seen or uploads.get(owner, 0) >= 3 or not suitable(match, rank, players):
                continue
            seen.add(match["rocket_league_id"])
            uploads[owner] = uploads.get(owner, 0) + 1
            yield match
        url = page.get("next")


def fetch(playlist, out, decoder, wanted=25, ranks=RANKS, known=()):
    """Fill `out` up to `wanted` matches for each of `ranks`. Matches in the `known` folders are not fetched again."""
    decoder = str(Path(decoder).resolve())
    players = {"ranked-duels": 2, "ranked-doubles": 4}[playlist]
    out.mkdir(parents=True, exist_ok=True)
    seen, have = set(), dict.fromkeys(RANKS, 0)
    for folder in known:
        for file in Path(folder).glob("*.json"):
            if not file.name.endswith(".replay.json"):
                seen.add(json.loads(file.read_text(encoding="utf-8")).get("rocket_league_id"))
    for file in out.glob("*.json"):
        if file.name.endswith(".replay.json") or not (out / (file.stem + ".replay.json")).exists():
            continue
        match = json.loads(file.read_text(encoding="utf-8"))
        if match["playlist_id"] == playlist:
            seen.add(match["rocket_league_id"])
            have[band(match["min_rank"]["id"])] += 1
    streams = {rank: candidates(playlist, rank, players, seen) for rank in ranks}
    # One rank after the other, so a partial download already covers all of them.
    while streams:
        for rank in list(streams):
            match = next(streams[rank], None) if have[rank] < wanted else None
            if match is None:
                del streams[rank]
                continue
            file = out / (match["id"] + ".replay")
            data = get(f"{API}/{match['id']}/file")
            if not data:
                continue
            file.write_bytes(data)
            done = subprocess.run([decoder, "-n", "-m", str(file)], capture_output=True, text=True)
            if done.returncode or not Path(str(file) + ".json").exists():
                print(f"  not decoded: {match['id']} {done.stderr.strip()[:160]}", flush=True)
                file.unlink()
                continue
            (out / (match["id"] + ".json")).write_text(json.dumps(match), encoding="utf-8")
            have[rank] += 1
            print(f"{rank} {have[rank]}/{wanted} {match['id']}", flush=True)
    print("Done:", have)
    return have


def main():
    fetch(sys.argv[1], Path(sys.argv[2]), sys.argv[3], int(sys.argv[4]) if len(sys.argv) > 4 else 25)


if __name__ == "__main__":
    main()
