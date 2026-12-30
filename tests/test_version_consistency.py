"""Release-identity regression tests: one product version across every shipped artifact.

The Windows shell reads the PE version resource, not the About dialog: a stale
`FILEVERSION` makes Explorer, the UAC prompt and the task manager show a different
version than the program and the installer register. `test_package_metadata_is_consistent`
only compared README/CHANGELOG against `package_portable.APP_VERSION`, so the `.rc`
files could drift unnoticed - that is how `PrivateShot.exe` shipped as 2.0.0 while
the product was 3.0.0. These tests close that hole.
"""

from __future__ import annotations

import re
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
NATIVE = ROOT / "src" / "native"


@pytest.fixture(scope="module")
def app_version() -> str:
    import package_portable

    return package_portable.APP_VERSION


def _rc_version_fields(path: Path) -> dict[str, str]:
    """Extract the numeric and string version fields of a VS_VERSION_INFO block."""
    text = path.read_text(encoding="utf-8")
    fields: dict[str, str] = {}

    numeric = re.search(r"FILEVERSION\s+([\d,\s]+)", text)
    if numeric:
        parts = [p.strip() for p in numeric.group(1).split(",") if p.strip()]
        fields["fileversion_numeric"] = ".".join(parts)
    product = re.search(r"PRODUCTVERSION\s+([\d,\s]+)", text)
    if product:
        parts = [p.strip() for p in product.group(1).split(",") if p.strip()]
        fields["productversion_numeric"] = ".".join(parts)
    for name in ("FileVersion", "ProductVersion"):
        found = re.search(rf'VALUE\s+"{name}",\s*"([^"]+)"', text)
        if found:
            fields[name.lower() + "_string"] = found.group(1)
    return fields


def test_pe_version_resources_match_app_version(app_version: str):
    """Both PE version resources must report the product version, not an older one."""
    major, minor, patch = app_version.split(".")
    expected_numeric = f"{major}.{minor}.{patch}.0"

    for name in ("resources.rc", "installer.rc"):
        fields = _rc_version_fields(NATIVE / name)
        assert fields, f"{name} carries no version resource"
        assert fields["fileversion_numeric"] == expected_numeric, f"{name} FILEVERSION is stale"
        assert fields["productversion_numeric"] == expected_numeric, f"{name} PRODUCTVERSION is stale"
        assert fields["fileversion_numeric"] == fields["productversion_numeric"], f"{name} file/product version differ"
        assert fields["fileversion_string"] == expected_numeric, f"{name} FileVersion string is stale"
        assert fields["productversion_string"] == app_version, f"{name} ProductVersion string is stale"


def test_native_version_strings_match_app_version(app_version: str):
    """The About dialog, the installer and the diagnose pipe must name the same version."""
    installer = (NATIVE / "installer_main.cpp").read_text(encoding="utf-8")
    assert f'kAppVersion = L"{app_version}"' in installer

    diag = (NATIVE / "diag_pipe.cpp").read_text(encoding="utf-8")
    found = re.search(r'kDiagVersion\s*=\s*"([^"]+)"', diag)
    assert found, "diag_pipe.cpp has no kDiagVersion"
    assert found.group(1) == app_version, "the diagnose pipe reports a stale version"

    # The pipe's self-test pins the version literally - it has to move with it.
    assert f'\\"version\\":\\"{app_version}\\"' in diag

    # The installer's notice and title and the pipe's proof picture print it as a literal too.
    for name in ("installer_main.cpp", "diag_pipe.cpp"):
        text = (NATIVE / name).read_text(encoding="utf-8")
        stale = sorted(set(re.findall(r"v\d+\.\d+\.\d+", text)) - {f"v{app_version}"})
        assert not stale, f"{name} still names {stale}"


def test_build_script_carries_no_hardcoded_version(app_version: str):
    """build_native.py must derive its deploy messages from APP_VERSION, not a literal."""
    build = (ROOT / "build_native.py").read_text(encoding="utf-8")
    assert "from package_portable import APP_VERSION" in build
    assert not re.search(r"v2\.0\.0", build), "build_native.py still mentions the old version"
    assert not re.search(r'"PrivateShot_v2\.0\.0\.exe"', build)


def test_version_is_not_duplicated_as_a_literal_in_rc_files(app_version: str):
    """A version literal that differs from APP_VERSION anywhere in the .rc files is drift."""
    major, minor, patch = app_version.split(".")
    for path in sorted(NATIVE.glob("*.rc")):
        text = path.read_text(encoding="utf-8")
        for match in re.finditer(r'VALUE\s+"ProductVersion",\s*"([^"]+)"', text):
            assert match.group(1) == app_version, f"{path.name} declares {match.group(1)}"
        for match in re.finditer(r"FILEVERSION\s+([\d,]+)", text):
            parts = match.group(1).split(",")
            assert ".".join(parts[:3]) == f"{major}.{minor}.{patch}", f"{path.name} FILEVERSION is stale"


def test_app_version_header_and_ui_labels_stay_in_sync(app_version: str):
    """Window title, empty-state headline, About dialog and README alt texts must not lag."""
    hdr = (NATIVE / "app_version.h").read_text(encoding="utf-8")
    assert f'#define PRIVATESHOT_VERSION_STR  "{app_version}"' in hdr
    assert f'#define PRIVATESHOT_VERSION_WSTR L"{app_version}"' in hdr

    for name in ("win32_app_state.h", "win32_main_window_paint.h", "dialogs_ui.cpp"):
        text = (NATIVE / name).read_text(encoding="utf-8")
        assert "PRIVATESHOT_VERSION_WSTR" in text, f"{name} must use PRIVATESHOT_VERSION_WSTR"
        assert "v3.0" not in text, f"{name} still carries stale v3.0 label"

    readme = (ROOT / "README.md").read_text(encoding="utf-8")
    assert "![PrivateShot v3.0" not in readme, "README.md screenshot alt texts still carry v3.0"
