#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later

import json
from pathlib import Path
import re
import sys
from urllib.request import urlopen


def main():
    root = Path(__file__).resolve().parent
    pinned_version = (root / "chromium.version").read_text().strip()
    pinned_commit = (root / "chromium.commit").read_text().strip()
    url = "https://chromiumdash.appspot.com/fetch_releases?channel=Stable&platform=Linux&num=2"
    with urlopen(url, timeout=20) as response:
        releases = json.load(response)
    release = releases[0]
    version, commit = release["version"], release["hashes"]["chromium"]
    if (release["platform"] != "Linux" or release["channel"] != "Stable"
            or not re.fullmatch(r"\d+(\.\d+){3}", version)
            or not re.fullmatch(r"[0-9a-f]{40}", commit)):
        raise ValueError("Unexpected Chromium release metadata.")
    print(f"Pinned Chromium {pinned_version} ({pinned_commit})")
    print(f"Current Linux stable {version} ({commit})")
    if (pinned_version, pinned_commit) != (version, commit):
        print("The pin differs from Linux stable. Test an engine update before releasing.", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
