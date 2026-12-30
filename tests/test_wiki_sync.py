"""Page parity of the GitHub Wiki: `docs/wiki/` is the source the public wiki is synced from.

Wave 23 compared the wiki at page level only: three public pages have no file here, and
no test read the page list. These tests keep the list honest and keep the pages free of
links back into the code repository's markdown - a relative `*.md` link resolves to a
wiki page that does not exist, and a `blob/main/*.md` link renders as source, not as text.
"""

from __future__ import annotations

import re
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
WIKI = ROOT / "docs" / "wiki"

PAGES = (
    "Anleitung-Deutsch",
    "Architecture-and-Code-Map",
    "Einstellungen-und-Schutzebenen",
    "Erklaervideos-und-Handbuch",
    "Home",
    "Optional-LFM3-and-Knowledge-Hub",
    "Oberflaeche-und-Werkzeuge",
    "Release-und-Pruefgates",
    "Security-and-GDPR-Verification",
)
SIDEBAR = "_Sidebar"
# Public wiki pages without a file here. Taking them over is a write action on the public
# wiki (owner); once a file exists here, its name leaves this tuple.
WIKI_ONLY = ("Contributing", "Overview-and-Features", "Release-Checklist")

CODE_REPO = "github.com/Ralle1976/privateshot-studio/"
LINK_TARGET = re.compile(r"\]\(([^)\s]+)")


def test_page_list_matches_the_public_wiki() -> None:
    files = sorted(path.stem for path in WIKI.glob("*.md"))
    assert files == sorted((*PAGES, SIDEBAR))


def test_every_page_is_reachable_from_the_sidebar() -> None:
    sidebar = (WIKI / f"{SIDEBAR}.md").read_text(encoding="utf-8")
    for page in PAGES:
        assert f"]({page}.md)" in sidebar, f"{page} is not in the sidebar"


def test_wiki_only_pages_have_no_file_yet() -> None:
    for name in WIKI_ONLY:
        assert not (WIKI / f"{name}.md").exists(), f"{name}.md exists: remove the name from WIKI_ONLY"


@pytest.mark.parametrize("page", sorted(WIKI.glob("*.md")), ids=lambda path: path.name)
def test_pages_link_to_wiki_pages_only(page: Path) -> None:
    wiki_files = {f"{name}.md" for name in (*PAGES, SIDEBAR)}
    for target in LINK_TARGET.findall(page.read_text(encoding="utf-8")):
        path = target.split("#", 1)[0]
        if CODE_REPO in path and "/wiki/" not in path:
            assert not path.endswith(".md"), f"{page.name} links back into the code repository: {target}"
        elif "://" not in path:
            assert path in wiki_files, f"{page.name} links to a page that is not in docs/wiki: {target}"
