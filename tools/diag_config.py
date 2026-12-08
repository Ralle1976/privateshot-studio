"""Configuration directory discovery for PrivateShot diagnostic client.

100% Python standard library (0 third-party dependencies).
"""
from __future__ import annotations

import json
import os
import time
from pathlib import Path
from typing import Any, Dict, List


def candidate_config_dirs(explicit_dir: str | None) -> List[Path]:
    """Return prioritized candidate directories for diag_pipe.info and diag_session.dpapi.

    Priority order:
    1. Explicit directory from --config-dir
    2. PRIVATESHOT_HEURISTICS_PATH environment variable
    3. Portable mode directories (cwd, repo root, build) containing portable.mode or privateshot_heuristics.json
    4. Standard %APPDATA%\\PrivateShot directory
    5. Fallback local directories (cwd, repo root, build)
    """
    if explicit_dir:
        return [Path(explicit_dir).expanduser().resolve()]

    cands: List[Path] = []

    # 1. Explicit isolated heuristics path environment variable (used by tests & dev runs)
    heur_env = os.environ.get("PRIVATESHOT_HEURISTICS_PATH", "").strip()
    if heur_env:
        hp = Path(heur_env).expanduser()
        cands.append(hp if hp.is_dir() else hp.parent)

    # 2. Portable mode in cwd / project root / build dir
    repo_root = Path(__file__).resolve().parent.parent
    cwd = Path.cwd()
    portable_dirs: List[Path] = []
    fallback_local_dirs: List[Path] = []
    for d in [cwd, repo_root, repo_root / "build"]:
        if (d / "portable.mode").is_file() or (d / "privateshot_heuristics.json").is_file():
            portable_dirs.append(d)
        else:
            fallback_local_dirs.append(d)
    cands.extend(portable_dirs)

    # 3. Standard %APPDATA%\\PrivateShot directory
    appdata = os.environ.get("APPDATA", "").strip()
    if appdata:
        cands.append(Path(appdata) / "PrivateShot")

    cands.extend(fallback_local_dirs)

    # Deduplicate while preserving priority order
    seen: set[str] = set()
    unique: List[Path] = []
    for c in cands:
        try:
            key = str(c.resolve()).lower()
        except OSError:
            key = str(c).lower()
        if key not in seen:
            seen.add(key)
            unique.append(c)
    return unique


def discover_active_session(explicit_dir: str | None, wait_ms: int) -> tuple[Path, Dict[str, Any], Path]:
    """Discover an active diagnostic session by polling candidate directories.

    Args:
        explicit_dir: Optional explicit config directory.
        wait_ms: Maximum time to wait for session to appear.

    Returns:
        Tuple of (config_dir, pipe_info_dict, dpapi_path).

    Raises:
        FileNotFoundError: If no active session found within timeout.
    """
    deadline = time.monotonic() + max(0, wait_ms) / 1000.0
    while True:
        dirs = candidate_config_dirs(explicit_dir)
        for cfg_dir in dirs:
            info_file = cfg_dir / "diag_pipe.info"
            if not info_file.is_file():
                continue
            try:
                raw_txt = info_file.read_text(encoding="utf-8").strip()
                if not raw_txt:
                    continue
                if raw_txt.startswith("{"):
                    info = json.loads(raw_txt)
                else:
                    info = {"pipe": raw_txt}
            except (OSError, json.JSONDecodeError):
                continue

            dpapi_rel = info.get("dpapi_file") or "diag_session.dpapi"
            dpapi_path = Path(dpapi_rel)
            if not dpapi_path.is_absolute():
                dpapi_path = cfg_dir / dpapi_path
            if dpapi_path.is_file():
                return cfg_dir, info, dpapi_path

        if time.monotonic() >= deadline:
            checked = ", ".join(str(d) for d in dirs)
            raise FileNotFoundError(
                "Keine aktive PrivateShot Diagnose-Pipe gefunden (diag_pipe.info / diag_session.dpapi fehlt). "
                "Bitte in PrivateShot unter Datei-Waechter [F9] unten links "
                "'Lokale Diagnose-Pipe' aktivieren oder mit '--enable-diag-pipe' starten. "
                f"Gepruefte Ordner: {checked}"
            )
        time.sleep(0.15)


def unique_output_path(path: Path) -> Path:
    """Pick a free file name next to `path`.

    The app never overwrites an existing file with a diagnostic PNG, so the client
    resolves a free name itself and reports the path the app actually wrote.
    """
    if not path.exists():
        return path
    stem, suffix = path.stem, path.suffix
    for index in range(1, 1000):
        candidate = path.with_name(f"{stem}_{index}{suffix}")
        if not candidate.exists():
            return candidate
    raise FileExistsError(f"Kein freier Dateiname neben {path} gefunden.")
