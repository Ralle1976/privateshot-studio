"""Release readiness gate for PrivateShot - the Go/No-Go before a public tag.

The public repository publishes a binary that users download and trust with
their screenshots. A release can therefore be wrong in two very different
ways: mechanically (the build is broken, the version lies, secrets leaked
into the history) and semantically (the build that is about to be published
does not contain the privacy fixes the product has since shipped).

The second kind is the dangerous one, and no gate caught it so far: the public
tag v3.0.0 points at the initial release commit, which predates the export
doubt gate, the ink growth fix and the opt-in IP protection layer. Everyone
who downloads that tag today gets a build that copies unredacted open doubts
to the clipboard while reporting "DSGVO-geschwärzt".

The gate separates the two questions that were previously mixed up:

* the commit that is about to be tagged must carry every privacy fix - that
  blocks the release,
* the tags that are already published but still ship the old behaviour are
  reported - they cannot be un-published, so the release notes have to name
  them.

This script runs every precondition mechanically and prints one compact
checklist with a GO / NO-GO verdict:

  python scripts/release_readiness.py
  python scripts/release_readiness.py --json
  python scripts/release_readiness.py --skip-slow     # skip the native gates

Exit code 0 means GO, 1 means NO-GO (at least one precondition failed).

The checks live in scripts/release_checks.py. Only stdlib is required;
pefile is used when present (PE import table).
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from release_checks import STATUS_FAIL, STATUS_WARN, collect

from package_portable import APP_VERSION


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--root", default=str(Path(__file__).resolve().parent.parent))
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--skip-slow", action="store_true", help="skip the native self-test gates")
    args = parser.parse_args(argv)

    root = Path(args.root).resolve()
    checks = collect(root, skip_slow=args.skip_slow)

    failures = [c for c in checks if c.status == STATUS_FAIL]
    warnings = [c for c in checks if c.status == STATUS_WARN]
    go = not failures

    if args.json:
        print(json.dumps({
            "version": APP_VERSION,
            "go": go,
            "checks": [{"name": c.name, "status": c.status, "detail": c.detail} for c in checks],
        }, indent=2))
        return 0 if go else 1

    print(f"PrivateShot v{APP_VERSION} - release readiness")
    print("=" * 78)
    for check in checks:
        print(f"  [{check.status:4}] {check.name:32} {check.detail}")
    print("=" * 78)
    if go:
        print("GO - every checked precondition holds.")
        if warnings:
            print("     Open warnings: " + "; ".join(f"{c.name}: {c.detail}" for c in warnings))
        print("     Human steps (not automated here): merge the reviewed branch into main,")
        print("     tag the merged commit, publish the release with the private build assets.")
    else:
        print("NO-GO - these must be fixed before a public tag:")
        for check in failures:
            print(f"     - {check.name}: {check.detail}")
    return 0 if go else 1


if __name__ == "__main__":
    sys.exit(main())
