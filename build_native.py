"""Build script for PrivateShot native C++ static library, desktop app, and installer."""

from __future__ import annotations

import os
import shutil
from pathlib import Path

import onnxruntime as ort
import pefile

from build_native_toolchain import (
    _redact_cmd,
    ensure_sha256_code_signing,
    find_toolchain,
    has_valid_sha256_signature,
    run_tool,
    sign_pe_sha256,
)
from package_portable import APP_VERSION

__all__ = [
    "_redact_cmd",
    "ensure_sha256_code_signing",
    "find_toolchain",
    "has_valid_sha256_signature",
    "run_tool",
    "sign_pe_sha256",
]


def build_all(root: Path) -> dict:
    models_dir = root / "models"
    missing_models = [
        name
        for name in (
            "gliner25_pii_layout.onnx",
            "ocr_patch_recognizer.onnx",
            "ocr_patch_weights.bin",
            "model_manifest.json",
            "ner_mbert_p0.bin",
            "ner_mbert_p1.bin",
            "ner_vocab.txt",
            "privateshot_seed_knowledge.json",
        )
        if not (models_dir / name).is_file()
    ]
    if missing_models:
        raise RuntimeError(
            f"Missing required model files in models/: {missing_models}. "
            "Run `python scripts/fetch_models.py` before building."
        )

    tc = find_toolchain()
    build_dir = root / "build"
    build_dir.mkdir(parents=True, exist_ok=True)
    native_dir = root / "src" / "native"

    ort_dll_src = Path(ort.__file__).parent / "capi" / "onnxruntime.dll"
    ort_dll_dst = build_dir / "onnxruntime.dll"
    shutil.copy2(ort_dll_src, ort_dll_dst)

    env = os.environ.copy()
    env["PATH"] = f"{tc['vc_bin']};{tc['sdk_bin']};{env.get('PATH', '')}"
    env["INCLUDE"] = ";".join([
        str(tc["vc_inc"]),
        str(tc["sdk_inc"] / "ucrt"),
        str(tc["sdk_inc"] / "um"),
        str(tc["sdk_inc"] / "shared"),
        str(tc["sdk_inc"] / "winrt"),
        str(tc["sdk_inc"] / "cppwinrt"),
    ])
    env["LIB"] = ";".join([
        str(tc["vc_lib"]),
        str(tc["sdk_lib"] / "ucrt" / "x64"),
        str(tc["sdk_lib"] / "um" / "x64"),
    ])

    cl = str(tc["vc_bin"] / "cl.exe")
    lib_exe = str(tc["vc_bin"] / "lib.exe")
    link = str(tc["vc_bin"] / "link.exe")
    rc = str(tc["sdk_bin"] / "rc.exe")
    signtool = str(tc["sdk_bin"] / "signtool.exe")
    cert_mode, cert_val = ensure_sha256_code_signing(build_dir)

    if has_valid_sha256_signature(signtool, ort_dll_dst, env, root):
        print("[PASS] onnxruntime.dll already carries valid commercial SHA-256 signature (Microsoft Corporation).")
    else:
        sign_pe_sha256(signtool, ort_dll_dst, cert_mode, cert_val, env, root)

    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'privateshot_inference.obj'}",
            str(native_dir / "privateshot_inference.cpp"),
        ],
        env,
        root,
    )
    # Name list splitter: a pure function in its own file so ClassifyTokens does not grow any further
    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'name_list.obj'}",
            str(native_dir / "name_list.cpp"),
        ],
        env,
        root,
    )
    # Name inside a file name: the rule and the pixel geometry, pure functions in their own file
    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'name_in_filename.obj'}",
            str(native_dir / "name_in_filename.cpp"),
        ],
        env,
        root,
    )
    # Second reading of the segment boxes: the fallback path's better reading,
    # pure C++ so the selftest also builds with g++ on a node (tests/test_segment_reread.py)
    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'segment_reread.obj'}",
            str(native_dir / "segment_reread.cpp"),
        ],
        env,
        root,
    )
    # API-key rescue: garbled key bodies get redacted (prefix anchor + digit rule)
    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'key_rescue.obj'}",
            str(native_dir / "key_rescue.cpp"),
        ],
        env,
        root,
    )
    # Credential label: a label that names a secret, so a word the OCR could not
    # read behind it is still redacted (pure string logic, no network DLLs)
    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'credential_label.obj'}",
            str(native_dir / "credential_label.cpp"),
        ],
        env,
        root,
    )
    # Card glued to its label: the card rule starts inside the word (pure string
    # logic, no network DLLs)
    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'card_glue.obj'}",
            str(native_dir / "card_glue.cpp"),
        ],
        env,
        root,
    )
    # Any label glued to its value (phone, IBAN, date of birth, mail, ...): the rules start
    # inside the word (pure string logic, no network DLLs)
    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'label_glue.obj'}",
            str(native_dir / "label_glue.cpp"),
        ],
        env,
        root,
    )
    # A printed secret behind the label that names it (pure string logic, no network DLLs)
    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'label_value.obj'}",
            str(native_dir / "label_value.cpp"),
        ],
        env,
        root,
    )
    # A damaged piece of a name next to the mailbox that carries it (fragment anchor)
    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'fragment_anchor.obj'}",
            str(native_dir / "fragment_anchor.cpp"),
        ],
        env,
        root,
    )
    # IP literal recogniser (opt-in protection layer): pure string logic, no network DLLs
    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'ip_detect.obj'}",
            str(native_dir / "ip_detect.cpp"),
        ],
        env,
        root,
    )
    # Export privacy policy: which regions may reach the exported pixels (pure, no Win32)
    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'export_policy.obj'}",
            str(native_dir / "export_policy.cpp"),
        ],
        env,
        root,
    )
    run_tool(
        [
            lib_exe, "/nologo",
            f"/OUT:{build_dir / 'privateshot_inference.lib'}",
            str(build_dir / "privateshot_inference.obj"),
            str(build_dir / "name_list.obj"),
            str(build_dir / "name_in_filename.obj"),
            str(build_dir / "segment_reread.obj"),
            str(build_dir / "key_rescue.obj"),
            str(build_dir / "credential_label.obj"),
            str(build_dir / "card_glue.obj"),
            str(build_dir / "label_glue.obj"),
            str(build_dir / "label_value.obj"),
            str(build_dir / "fragment_anchor.obj"),
            str(build_dir / "ip_detect.obj"),
            str(build_dir / "export_policy.obj"),
        ],
        env,
        root,
    )

    run_tool(
        [
            rc, "/nologo",
            f"/fo{build_dir / 'resources.res'}",
            str(native_dir / "resources.rc"),
        ],
        env,
        root,
    )

    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'file_guard_engine.obj'}",
            str(native_dir / "file_guard_engine.cpp"),
        ],
        env,
        root,
    )
    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'file_guard_ui.obj'}",
            str(native_dir / "file_guard_ui.cpp"),
        ],
        env,
        root,
    )
    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'diag_pipe.obj'}",
            str(native_dir / "diag_pipe.cpp"),
        ],
        env,
        root,
    )
    # v2/v3 Pro & Studio workflow modules: redaction/annotation/geometry/export logic
    # plus the Win32 clipboard/PNG hand-off and offline self-tests.
    v2_objs = []
    for stem in ("redaction_ops_pixel_ops", "redaction_ops_verify", "redaction_ops_box", "redaction_ops_smartfill", "redaction_ops_style", "redaction_ops_history", "redaction_ops_utils", "export_policy_selftest", "file_guard_multipicture_selftest", "file_guard_multipicture_selftest_count", "ip_detect_selftest", "ink_growth_selftest", "blur_scale_selftest", "annotation_ops", "studio_ui", "session_tray", "session_tray_selftest", "ui_text", "ui_strings", "ui_strings_selftest", "dialogs_ui", "monitor_geometry", "quick_export", "v2_ui", "v2_selftest", "image_decode", "image_decode_count", "image_file_io", "image_file_io_selftest", "image_file_io_selftest_webp", "image_orientation", "window_capture", "window_capture_selftest", "ui_shapes", "snip_overlay", "snip_overlay_target", "snip_overlay_paint", "snip_overlay_selftest", "snip_overlay_selftest_keys", "snip_overlay_selftest_proof", "snip_overlay_selftest_session", "scroll_stitch", "scroll_stitch_read", "scroll_stitch_rows", "scroll_stitch_selftest", "scroll_stitch_selftest_rest", "scroll_stitch_selftest_noise", "scroll_stitch_selftest_bars", "scroll_stitch_selftest_pages", "scroll_capture", "scroll_capture_pill", "scroll_capture_window", "scroll_capture_selftest", "capture_scene", "capture_proof", "capture_proof_scroll"):
        obj = build_dir / f"{stem}.obj"
        run_tool(
            [
                cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
                f"/I{native_dir}",
                f"/Fo{obj}",
                str(native_dir / f"{stem}.cpp"),
            ],
            env,
            root,
        )
        v2_objs.append(str(obj))
    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'main_win32.obj'}",
            str(native_dir / "main_win32.cpp"),
        ],
        env,
        root,
    )
    exe_path = build_dir / "PrivateShot.exe"
    run_tool(
        [
            link, "/nologo", "/SUBSYSTEM:WINDOWS", "/ENTRY:wmainCRTStartup",
            f"/OUT:{exe_path}",
            str(build_dir / "main_win32.obj"),
            str(build_dir / "file_guard_engine.obj"),
            str(build_dir / "file_guard_ui.obj"),
            str(build_dir / "diag_pipe.obj"),
            *v2_objs,
            str(build_dir / "privateshot_inference.lib"),
            str(build_dir / "resources.res"),
            "kernel32.lib", "user32.lib", "gdi32.lib", "comdlg32.lib",
            "ole32.lib", "oleaut32.lib", "uuid.lib", "shell32.lib",
            "shlwapi.lib", "windowscodecs.lib", "advapi32.lib",
            "bcrypt.lib", "crypt32.lib", "gdiplus.lib", "windowsapp.lib",
            # The capture overlay listens to the session (lock, logoff, a cut RDP line), block N.
            "wtsapi32.lib",
        ],
        env,
        root,
    )
    # Sign PrivateShot.exe with SHA-256 BEFORE embedding it into PrivateShot-Setup.exe!
    sign_pe_sha256(signtool, exe_path, cert_mode, cert_val, env, root)

    run_tool(
        [
            rc, "/nologo",
            f"/fo{build_dir / 'installer.res'}",
            str(native_dir / "installer.rc"),
        ],
        env,
        root,
    )
    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'installer_main.obj'}",
            str(native_dir / "installer_main.cpp"),
        ],
        env,
        root,
    )
    setup_path = build_dir / "PrivateShot-Setup.exe"
    run_tool(
        [
            link, "/nologo", "/SUBSYSTEM:WINDOWS", "/ENTRY:wmainCRTStartup",
            f"/OUT:{setup_path}",
            str(build_dir / "installer_main.obj"),
            str(build_dir / "installer.res"),
            "kernel32.lib", "user32.lib", "gdi32.lib", "gdiplus.lib", "shell32.lib", "ole32.lib", "advapi32.lib",
        ],
        env,
        root,
    )
    sign_pe_sha256(signtool, setup_path, cert_mode, cert_val, env, root)

    # Sign only PrivateShot's own benchmark helpers; never sign unrelated leftovers in build/.
    signed = {exe_path.resolve(), setup_path.resolve()}
    helpers = sorted(build_dir.glob("bench_*.exe")) + sorted((build_dir / "bench").glob("*.exe"))
    for extra_pe in helpers:
        if extra_pe.resolve() not in signed:
            sign_pe_sha256(signtool, extra_pe, cert_mode, cert_val, env, root)

    pe = pefile.PE(str(exe_path))
    imported_dlls = [entry.dll.decode().lower() for entry in pe.DIRECTORY_ENTRY_IMPORT]
    pe.close()
    forbidden = {"ws2_32.dll", "wininet.dll", "winhttp.dll", "mswsock.dll"}
    found_net = forbidden.intersection(imported_dlls)
    if found_net:
        raise RuntimeError(f"Forbidden network DLLs in PrivateShot.exe IAT: {found_net}")
    print(f"[PASS] PE IAT verified clean (0 network DLLs). Imported: {imported_dlls}")

    run_tool([str(exe_path), "--inspect-resources"], env, build_dir)
    run_tool([str(exe_path), "--self-test", str(build_dir / "native_selftest_redacted.png")], env, build_dir)
    run_tool([str(exe_path), "--test-knowledge-pack"], env, build_dir)
    run_tool([str(exe_path), "--test-file-guard"], env, build_dir)
    run_tool([str(exe_path), "--test-diag-pipe"], env, build_dir)
    run_tool([str(exe_path), "--test-v2-workflow"], env, build_dir)
    run_tool([str(exe_path), "--test-v3-annotations"], env, build_dir)
    run_tool([str(exe_path), "--test-export-policy"], env, build_dir)
    run_tool([str(exe_path), "--test-ink-growth"], env, build_dir)
    run_tool([str(exe_path), "--test-blur-scale"], env, build_dir)
    run_tool([str(exe_path), "--test-image-file-io"], env, build_dir)
    run_tool([str(exe_path), "--test-window-capture"], env, build_dir)
    run_tool([str(exe_path), "--test-snip-overlay"], env, build_dir)
    run_tool([str(exe_path), "--test-scroll-capture"], env, build_dir)
    run_tool([str(exe_path), "--test-session-tray"], env, build_dir)
    run_tool([str(exe_path), "--test-session-limits"], env, build_dir)
    run_tool([str(exe_path), "--test-settings"], env, build_dir)

    for src_f, dst_f in [
        (exe_path, root / "PrivateShot.exe"),
        (ort_dll_dst, root / "onnxruntime.dll"),
        (setup_path, root / "PrivateShot-Setup.exe"),
    ]:
        if dst_f.name.lower() == "onnxruntime.dll" and dst_f.exists() and dst_f.stat().st_size == src_f.stat().st_size:
            try:
                dst_f.unlink()
                shutil.copy2(src_f, dst_f)
            except PermissionError:
                print("[INFO] onnxruntime.dll in use and already up-to-date; keeping existing copy.")
            continue
        try:
            if dst_f.exists():
                dst_f.unlink()
            shutil.copy2(src_f, dst_f)
        except PermissionError:
            prev_f = root / f"{dst_f.stem}_prev_running{dst_f.suffix}"
            try:
                if prev_f.exists():
                    prev_f.unlink()
            except PermissionError:
                pass
            try:
                if not prev_f.exists():
                    dst_f.rename(prev_f)
                    shutil.copy2(src_f, dst_f)
                    print(f"[INFO] Moved running {dst_f.name} aside to {prev_f.name} and installed v{APP_VERSION}.")
                    continue
            except OSError:
                pass
            if dst_f.name.lower() == "privateshot.exe":
                staged = root / f"PrivateShot_v{APP_VERSION}.exe"
                shutil.copy2(src_f, staged)
                print(
                    "[WARN] Root PrivateShot.exe is currently open/locked; "
                    f"build/PrivateShot.exe, PrivateShot-Setup.exe, and {staged.name} are updated to v{APP_VERSION}."
                )
            else:
                print(f"[WARN] {dst_f.name} is currently locked; build/{src_f.name} was updated.")
    help_html = root / "PrivateShot_Hilfe.html"
    if help_html.exists():
        shutil.copy2(help_html, build_dir / "PrivateShot_Hilfe.html")

    lfm_worker = root / "src" / "pipeline" / "lfm_d1_deepscan.py"
    if lfm_worker.exists():
        shutil.copy2(lfm_worker, build_dir / "lfm_d1_deepscan.py")
        local_app = os.environ.get("LOCALAPPDATA")
        if local_app:
            d1_dir = Path(local_app) / "PrivateShot" / "models" / "d1-2B-ONNX"
            if d1_dir.is_dir():
                shutil.copy2(lfm_worker, d1_dir / "lfm_d1_deepscan.py")

    return {
        "lib_bytes": (build_dir / "privateshot_inference.lib").stat().st_size,
        "exe_bytes": exe_path.stat().st_size,
        "setup_bytes": setup_path.stat().st_size,
        "ort_dll_bytes": ort_dll_dst.stat().st_size,
        "imported_dlls": imported_dlls,
    }


if __name__ == "__main__":
    root_dir = Path(__file__).resolve().parent
    stats = build_all(root_dir)
    print("Native build complete:", stats)
