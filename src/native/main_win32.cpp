#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <objidl.h>
#include <gdiplus.h>

#include "ip_detect.h"
#include "app_version.h"
#include "console_attach.h"
#include "privateshot_inference.h"
#include "image_decode_count.h"
#include "image_file_io.h"
#include "window_capture.h"
#include "snip_overlay.h"
#include "scroll_stitch.h"
#include "scroll_capture.h"
#include "capture_proof.h"
#include "file_guard_ui.h"
#include "diag_pipe.h"
#include "key_rescue.h"
#include "credential_label.h"
#include "card_glue.h"
#include "label_glue.h"
#include "label_value.h"
#include "fragment_anchor.h"
#include "name_list.h"
#include "name_in_filename.h"
#include "monitor_geometry.h"
#include "quick_export.h"
#include "redaction_ops.h"
#include "session_messages.h"
#include "export_policy.h"
#include "annotation_ops.h"
#include "studio_ui.h"
#include "session_tray.h"
#include "session_tray_selftest.h"
#include "dialogs_ui.h"
#include "v2_ui.h"
#include "ui_text.h"
#include "ui_strings.h"
#include "ui_strings_selftest.h"
#include "v2_selftest.h"
#include "export_policy_selftest.h"
#include "ink_growth_selftest.h"
#include "blur_scale_selftest.h"
#include "resource.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace privateshot;

// The app shell is one translation unit split into parts by responsibility. The
// parts (win32_*.h) are included below in definition order - a part may use what
// the parts before it define - and each one wraps its code in this unit's
// anonymous namespace. New code goes into the part that owns it, not into this file.
#include "win32_app_state.h"
#include "win32_settings_file.h"
#include "win32_theme_prefs.h"
#include "win32_draw_helpers.h"
#include "win32_editor_layout.h"
#include "win32_learning_ui.h"
#include "win32_countdown.h"
#include "win32_capture.h"
#include "win32_monitor_picker.h"
#include "win32_image_file_open.h"
#include "win32_lfm_deepscan.h"
#include "win32_delay_dialog.h"
#include "win32_menus_dialogs.h"

namespace {

// The export doubt gate is the one block that stays here between the parts: the
// release gate anchors the privacy fix of this file at its name and reads this file
// as it is, without the parts (scripts/release_tags.py). It stands before its first call.
// Open (yellow) boxes leave the image readable unless the user decides otherwise, so every export asks first.
// The one gate for all export paths (clipboard F10, quick save F11, save dialog, file guard commit):
// open doubts are resolved before a single pixel is written, so no export path can leak a readable
// name while the UI reports "geschw\u00E4rzt".
enum class ExportDoubts {
    None,     // nothing was undecided
    Resolved, // the user chose to redact the open doubts
    Kept,     // the user chose to keep the open doubts visible
};

// Returns false when the export must not continue (the user pressed Abbrechen).
bool ResolveExportDoubts(HWND hwnd, const wchar_t* export_verb, ExportDoubts& out_state) {
    out_state = ExportDoubts::None;
    if (!g_app) return true;
    const int open_doubts = v2::CountOpenDoubts(g_app->regions);
    if (open_doubts == 0) return true;

    wchar_t ask[640];
    if (g_app->lfm_scanning) {
        swprintf_s(ask,
            L"Der Tiefenscan l\u00E4uft noch. %d Zweifelsfall/-f\u00E4lle (gelb) sind noch nicht entschieden.\n\n"
            L"Ja\t= Zweifelsf\u00E4lle vorsorglich schw\u00E4rzen und %s\n"
            L"Nein\t= so %s, Zweifelsf\u00E4lle bleiben sichtbar\n"
            L"Abbrechen\t= zur\u00FCck, Ergebnis abwarten", open_doubts, export_verb, export_verb);
    } else {
        swprintf_s(ask,
            L"%d Zweifelsfall/-f\u00E4lle (gelb) sind noch nicht entschieden.\n\n"
            L"Ja\t= Zweifelsf\u00E4lle vorsorglich schw\u00E4rzen und %s\n"
            L"Nein\t= so %s, Zweifelsf\u00E4lle bleiben sichtbar (evtl. personenbezogene Daten!)\n"
            L"Abbrechen\t= zur\u00FCck", open_doubts, export_verb, export_verb);
    }
    const int ans = MessageBoxW(hwnd, ask, L"PrivateShot \u2014 Offene Zweifelsf\u00E4lle",
                                 MB_YESNOCANCEL | MB_ICONQUESTION | MB_DEFBUTTON1);
    if (ans == IDCANCEL) return false;
    if (ans == IDYES) {
        // Promote after the dialog closed: the background deep scan may have found further doubts
        // while the message box was up, and those have to be redacted as well.
        if (v2::PromoteOpenDoubtsToRedact(g_app->regions) > 0) {
            g_app->has_uncommitted_learning = true;
            g_app->studio.MarkPreviewDirty();
            if (hwnd && IsWindow(hwnd)) InvalidateRect(hwnd, nullptr, FALSE);
        }
        out_state = ExportDoubts::Resolved;
    } else {
        out_state = ExportDoubts::Kept;
    }
    return true;
}

// Keeps the success message honest: with open doubts left visible the export is not
// "geschw\u00E4rzt", and the message must not claim otherwise.
std::wstring ExportPrivacyClaim(ExportDoubts doubts) {
    if (doubts == ExportDoubts::Kept) {
        return L"Zweifelsf\u00E4lle bleiben sichtbar";
    }
    return L"DSGVO-geschw\u00E4rzt";
}

} // namespace

#include "win32_studio_actions.h"
#include "win32_action_dispatch.h"
#include "win32_session_limits.h"
#include "win32_session_tray.h"
#include "win32_main_window_paint.h"
#include "win32_edge_sliders.h"
#include "win32_diag_pipe.h"
#include "win32_wndproc.h"
#include "win32_cli_selftests.h"
#include "win32_knowledge_pack_reject.h"
#include "win32_cli_devtools.h"
#include "win32_proofs.h"
#include "win32_tray_proof.h"

int wmain(int argc, wchar_t** argv) {
    // CLI mode (/SUBSYSTEM:WINDOWS gives no console by default): attach to the
    // parent PowerShell/CMD so documented CLI output is actually visible, while
    // preserving redirected pipes/files (GetFileType() == FILE_TYPE_PIPE/DISK).
    bool outRedirected = false;
    bool errRedirected = false;
    if (argc > 1) {
        DWORD outType = GetFileType(GetStdHandle(STD_OUTPUT_HANDLE));
        DWORD errType = GetFileType(GetStdHandle(STD_ERROR_HANDLE));
        outRedirected = (outType == FILE_TYPE_PIPE || outType == FILE_TYPE_DISK);
        errRedirected = (errType == FILE_TYPE_PIPE || errType == FILE_TYPE_DISK);
    }
    if (argc > 1 && (!outRedirected || !errRedirected) &&
        AttachConsole(ATTACH_PARENT_PROCESS)) {
        if (!outRedirected) ReopenConsoleOutput(stdout);
        if (!errRedirected) ReopenConsoleOutput(stderr);
    }

    bool cli_enable_diag_pipe = false;
    bool cli_enable_ip_address = false;
    bool cli_open_guard_tab = false;
    bool cli_yes = false;
    std::wstring cli_open_image;
    std::wstring cli_merge_pack;
    // --merge-knowledge-pack and --yes stand alone on a command line. The check reads the
    // whole line before the loop, so no switch below ends the process or opens the window
    // with a pack still waiting, whichever side of the pack it stands on.
    if (const int merge_line_rc = CheckMergePackCommandLine(argc, argv); merge_line_rc != 0) {
        std::cerr.flush();
        return merge_line_rc;
    }
    for (int i = 1; i < argc; ++i) {
        if (wcscmp(argv[i], L"--help") == 0 || wcscmp(argv[i], L"-h") == 0) {
            PrintCliUsage(std::cout);
            std::cout.flush();
            return 0;
        }
        if (wcscmp(argv[i], L"--version") == 0) {
            std::cout << "PrivateShot Studio v" << PRIVATESHOT_VERSION_STR << "\n";
            std::cout.flush();
            return 0;
        }
        if (wcscmp(argv[i], L"--open-image") == 0) {
            if (i + 1 >= argc || argv[i + 1][0] == L'-') {
                std::cerr << "[FAIL] --open-image requires a file path.\n";
                return 2;
            }
            cli_open_image = argv[++i];
            continue;
        }
        // A bare image path ("PrivateShot.exe shot.png", e.g. "Open with" in
        // Explorer) opens that file; anything else is rejected below.
        if (argv[i][0] != L'-' && cli_open_image.empty() &&
            privateshot::imgio::IsSupportedImageExtension(argv[i])) {
            cli_open_image = argv[i];
            continue;
        }
        if (wcscmp(argv[i], L"--enable-diag-pipe") == 0) {
            cli_enable_diag_pipe = true;
            continue;
        }
        if (wcscmp(argv[i], L"--enable-ip-address") == 0) {
            cli_enable_ip_address = true;
            continue;
        }
        if (wcscmp(argv[i], L"--guard-tab") == 0) {
            cli_open_guard_tab = true;
            continue;
        }
        if (wcscmp(argv[i], L"--test-diag-pipe") == 0) {
            ULONG_PTR gdip_tok = 0;
            Gdiplus::GdiplusStartupInput gdip_in;
            bool gdip_ok = (Gdiplus::GdiplusStartup(&gdip_tok, &gdip_in, nullptr) == Gdiplus::Ok);
            int diag_rc = privateshot::diag::RunDiagPipeSelfTest();
            if (gdip_ok && gdip_tok) {
                Gdiplus::GdiplusShutdown(gdip_tok);
            }
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(diag_rc));
            return diag_rc;
        }
        if (wcscmp(argv[i], L"--test-lfm-background") == 0) {
            if (i + 2 >= argc || argv[i + 1][0] == L'-' || argv[i + 2][0] == L'-') {
                std::cerr << "[FAIL] --test-lfm-background requires <in.png> <out>.\n";
                return 2;
            }
            // Runs in the real main window against an isolated heuristics file next to the result
            g_bg_test.active = true; g_bg_test.png = argv[i + 1]; g_bg_test.out = argv[i + 2];
            std::wstring iso = g_bg_test.out + L".heuristics.json";
            DeleteFileW(iso.c_str());
            SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", iso.c_str());
            break;
        }
        if (wcscmp(argv[i], L"--dev-diag") == 0) {
            return RunDevDiagCli(argc, argv);
        }
        if (wcscmp(argv[i], L"--test-lfm-native") == 0) {
            return RunNativeLfmTest();
        }
        if (wcscmp(argv[i], L"--test-learning") == 0) {
            if (i + 1 >= argc || argv[i + 1][0] == L'-') {
                std::cerr << "[FAIL] --test-learning requires a path.\n";
                return 2;
            }
            return RunLearningTest(argv[i + 1]);
        }
        if (wcscmp(argv[i], L"--test-knowledge-pack") == 0) {
            return RunKnowledgePackTest();
        }
        if (wcscmp(argv[i], L"--validate-knowledge-pack") == 0) {
            if (i + 1 >= argc || argv[i + 1][0] == L'-') {
                std::cerr << "[FAIL] --validate-knowledge-pack requires a file path.\n";
                return 2;
            }
            PS_KnowledgePackReport rep{};
            bool ok = InferenceEngine::ValidateKnowledgePackFile(argv[i + 1], rep);
            std::cout << "{\n"
                      << "  \"valid\": " << (ok ? "true" : "false") << ",\n"
                      << "  \"pack_version\": " << rep.pack_version << ",\n"
                      << "  \"s1_dim\": " << rep.s1_dim << ",\n"
                      << "  \"regex_count\": " << rep.regex_count << ",\n"
                      << "  \"s1_seed_confidence\": " << rep.s1_seed_confidence << ",\n"
                      << "  \"error\": \"" << rep.error << "\"\n"
                      << "}\n";
            return ok ? 0 : 1;
        }
        if (wcscmp(argv[i], L"--export-knowledge-pack") == 0) {
            if (i + 1 >= argc || argv[i + 1][0] == L'-') {
                std::cerr << "[FAIL] --export-knowledge-pack requires a file path.\n";
                return 2;
            }
            InferenceEngine eng;
            if (!eng.InitializeFromEmbeddedResources(4, true)) {
                std::cerr << "{\"ok\": false, \"error\": \"engine_init_failed\"}\n";
                return 2;
            }
            PS_KnowledgePackReport rep{};
            bool ok = eng.ExportKnowledgePack(argv[i + 1], rep, 0.45f);
            std::cout << "{\n"
                      << "  \"ok\": " << (ok ? "true" : "false") << ",\n"
                      << "  \"pack_version\": " << rep.pack_version << ",\n"
                      << "  \"s1_dim\": " << rep.s1_dim << ",\n"
                      << "  \"regex_count\": " << rep.regex_count << ",\n"
                      << "  \"s1_seed_confidence\": " << rep.s1_seed_confidence << ",\n"
                      << "  \"error\": \"" << rep.error << "\"\n"
                      << "}\n";
            return ok ? 0 : 1;
        }
        if (wcscmp(argv[i], L"--yes") == 0) {
            cli_yes = true;
            continue;
        }
        if (wcscmp(argv[i], L"--merge-knowledge-pack") == 0) {
            if (!cli_merge_pack.empty()) {
                std::cerr << "[FAIL] --merge-knowledge-pack specified more than once.\n";
                return 2;
            }
            if (i + 1 >= argc || argv[i + 1][0] == L'-' || argv[i + 1][0] == L'\0') {
                std::cerr << "[FAIL] --merge-knowledge-pack requires a file path.\n";
                return 2;
            }
            cli_merge_pack = argv[++i];
            continue;
        }
        if (wcscmp(argv[i], L"--bench") == 0) {
            if (i + 2 >= argc || argv[i + 1][0] == L'-' || argv[i + 2][0] == L'-') {
                std::cerr << "[FAIL] --bench requires <in.png> <out.json>.\n";
                return 2;
            }
            return RunBenchImage(argv[i + 1], argv[i + 2]);
        }
        if (wcscmp(argv[i], L"--inspect-resources") == 0) {
            InferenceEngine eng;
            bool ok = eng.InitializeFromEmbeddedResources(8, false);
            const auto& ri = eng.GetResourceInfo();
            std::string net_rep;
            bool net_ok = eng.VerifyZeroNetworkActivity(net_rep);
            std::cout << "{\n"
                      << "  \"initialized\": " << (ok ? "true" : "false") << ",\n"
                      << "  \"gliner_onnx_bytes\": " << ri.gliner_bytes << ",\n"
                      << "  \"ner_mbert_bytes\": " << ri.ner_mbert_bytes << ",\n"
                      << "  \"ner_mbert_loaded\": " << (ri.ner_mbert_loaded ? "true" : "false") << ",\n"
                      << "  \"ocr_onnx_bytes\": " << ri.ocr_onnx_bytes << ",\n"
                      << "  \"ocr_bin_bytes\": " << ri.ocr_bin_bytes << ",\n"
                      << "  \"manifest_bytes\": " << ri.manifest_bytes << ",\n"
                      << "  \"seed_knowledge_bytes\": " << ri.seed_knowledge_bytes << ",\n"
                      << "  \"seed_knowledge_version\": " << ri.seed_knowledge_version << ",\n"
                      << "  \"seed_knowledge_loaded\": " << (ri.seed_knowledge_loaded ? "true" : "false") << ",\n"
                      << "  \"ort_loaded\": " << (ri.ort_loaded ? "true" : "false") << ",\n"
                      << "  \"ort_version\": \"" << ri.ort_version << "\",\n"
                      << "  \"zero_network_dlls\": " << (net_ok ? "true" : "false") << "\n"
                      << "}\n";
            return ok ? 0 : 1;
        }
        if (wcscmp(argv[i], L"--self-test") == 0) {
            if (i + 1 < argc && argv[i + 1][0] == L'-') {
                std::wcerr << L"[FAIL] Unexpected option after --self-test: " << argv[i + 1] << L"\n";
                return 2;
            }
            std::wstring out_png = (i + 1 < argc) ? argv[i + 1] : L"privateshot_selftest_out.png";
            return RunSelfTest(out_png);
        }
        if (wcscmp(argv[i], L"--test-v2-workflow") == 0) {
            ULONG_PTR gdip_tok = 0;
            Gdiplus::GdiplusStartupInput gdip_in;
            bool gdip_ok = (Gdiplus::GdiplusStartup(&gdip_tok, &gdip_in, nullptr) == Gdiplus::Ok);
            int v2_rc = privateshot::v2::RunV2WorkflowSelfTest();
            if (gdip_ok && gdip_tok) {
                Gdiplus::GdiplusShutdown(gdip_tok);
            }
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(v2_rc));
            return v2_rc;
        }
        if (wcscmp(argv[i], L"--render-studio-proof") == 0) {
            if (i + 1 >= argc || argv[i + 1][0] == L'-') {
                std::cerr << "[FAIL] --render-studio-proof requires an output directory.\n";
                return 2;
            }
            int proof_rc = RunRenderStudioProof(argv[i + 1]);
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(proof_rc));
            return proof_rc;
        }
        if (wcscmp(argv[i], L"--render-tray-proof") == 0) {
            if (i + 1 >= argc || argv[i + 1][0] == L'-') {
                std::cerr << "[FAIL] --render-tray-proof requires an output directory.\n";
                return 2;
            }
            int tray_proof_rc = RunRenderTrayProof(argv[i + 1]);
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(tray_proof_rc));
            return tray_proof_rc;
        }
        if (wcscmp(argv[i], L"--test-session-tray") == 0) {
            ULONG_PTR gdip_tok = 0;
            Gdiplus::GdiplusStartupInput gdip_in;
            bool gdip_ok = (Gdiplus::GdiplusStartup(&gdip_tok, &gdip_in, nullptr) == Gdiplus::Ok);
            int tray_rc = privateshot::tray::RunSessionTraySelfTest();
            if (gdip_ok && gdip_tok) {
                Gdiplus::GdiplusShutdown(gdip_tok);
            }
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(tray_rc));
            return tray_rc;
        }
        // Lies before the gate of the session: a raised runner must still be able to ask.
        if (wcscmp(argv[i], L"--test-session-limits") == 0) {
            int limits_rc = RunSessionLimitsSelfTest();
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(limits_rc));
            return limits_rc;
        }
        if (wcscmp(argv[i], L"--test-settings") == 0) {
            int settings_rc = RunSettingsSelfTest();
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(settings_rc));
            return settings_rc;
        }
        if (wcscmp(argv[i], L"--render-capture-proof") == 0) {
            if (i + 1 >= argc || argv[i + 1][0] == L'-') {
                std::cerr << "[FAIL] --render-capture-proof requires an output directory.\n";
                return 2;
            }
            int capture_rc = RunRenderCaptureProof(argv[i + 1]);
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(capture_rc));
            return capture_rc;
        }
        // The synthetic scene of the capture proofs, shown by a second PrivateShot.
        if (wcscmp(argv[i], L"--proof-scene") == 0) {
            if (i + 1 >= argc || argv[i + 1][0] == L'-') {
                std::cerr << "[FAIL] --proof-scene requires an argument.\n";
                return 2;
            }
            EnablePerMonitorDpiAwareness();
            int scene_rc = privateshot::proof::RunSceneProcess(argv[i + 1]);
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(scene_rc));
            return scene_rc;
        }
        if (wcscmp(argv[i], L"--test-v3-annotations") == 0) {
            ULONG_PTR gdip_tok = 0;
            Gdiplus::GdiplusStartupInput gdip_in;
            bool gdip_ok = (Gdiplus::GdiplusStartup(&gdip_tok, &gdip_in, nullptr) == Gdiplus::Ok);
            int v3_rc = privateshot::v3::RunV3AnnotationsSelfTest();
            if (gdip_ok && gdip_tok) {
                Gdiplus::GdiplusShutdown(gdip_tok);
            }
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(v3_rc));
            return v3_rc;
        }
        if (wcscmp(argv[i], L"--test-export-policy") == 0) {
            int policy_rc = privateshot::v2::RunExportPolicySelfTest();
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(policy_rc));
            return policy_rc;
        }
        if (wcscmp(argv[i], L"--test-ink-growth") == 0) {
            int ink_rc = privateshot::v2::RunInkGrowthSelfTest();
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(ink_rc));
            return ink_rc;
        }
        if (wcscmp(argv[i], L"--test-blur-scale") == 0) {
            int blur_rc = privateshot::v2::RunBlurScaleSelfTest();
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(blur_rc));
            return blur_rc;
        }
        if (wcscmp(argv[i], L"--test-image-file-io") == 0) {
            ULONG_PTR gdip_tok = 0;
            Gdiplus::GdiplusStartupInput gdip_in;
            bool gdip_ok = (Gdiplus::GdiplusStartup(&gdip_tok, &gdip_in, nullptr) == Gdiplus::Ok);
            int io_rc = privateshot::imgio::RunImageFileIoSelfTest();
            if (gdip_ok && gdip_tok) {
                Gdiplus::GdiplusShutdown(gdip_tok);
            }
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(io_rc));
            return io_rc;
        }
        if (wcscmp(argv[i], L"--test-window-capture") == 0) {
            EnablePerMonitorDpiAwareness();
            int winpick_rc = privateshot::winpick::RunWindowCaptureSelfTest();
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(winpick_rc));
            return winpick_rc;
        }
        if (wcscmp(argv[i], L"--test-snip-overlay") == 0) {
            EnablePerMonitorDpiAwareness();
            ULONG_PTR gdip_tok = 0;
            Gdiplus::GdiplusStartupInput gdip_in;
            bool gdip_ok = (Gdiplus::GdiplusStartup(&gdip_tok, &gdip_in, nullptr) == Gdiplus::Ok);
            // The output directory is optional: given, the picture of the
            // keyboard choice (acceptance I7) is written into it.
            const std::wstring proof_dir = (i + 1 < argc && argv[i + 1][0] != L'-') ? argv[i + 1] : std::wstring();
            if (!proof_dir.empty()) EnsureDirHierarchy(proof_dir);
            int snip_rc = privateshot::snip::RunSnipOverlaySelfTest(proof_dir);
            if (gdip_ok && gdip_tok) {
                Gdiplus::GdiplusShutdown(gdip_tok);
            }
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(snip_rc));
            return snip_rc;
        }
        if (wcscmp(argv[i], L"--test-scroll-capture") == 0) {
            // The stitcher first: the session builds on it. The capture
            // starts GDI+ for its own part.
            int scroll_rc = privateshot::stitch::RunScrollStitchSelfTest();
            const int capture_rc = privateshot::scrollcap::RunScrollCaptureSelfTest();
            if (capture_rc != 0) scroll_rc = capture_rc;
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(scroll_rc));
            return scroll_rc;
        }
        if (wcscmp(argv[i], L"--test-editor-view") == 0) {
            // The editor-view selftest: acceptance block D, driven through the
            // real commands and read back from the layout and the pictures.
            std::wstring view_dir = (i + 1 < argc && argv[i + 1][0] != L'-')
                ? argv[i + 1] : std::wstring(L"build/editor_view_proofs");
            int view_rc = RunEditorViewSelfTest(view_dir);
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(view_rc));
            return view_rc;
        }
        if (wcscmp(argv[i], L"--test-file-guard") == 0) {
            ULONG_PTR gdip_tok = 0;
            Gdiplus::GdiplusStartupInput gdip_in;
            bool gdip_ok = (Gdiplus::GdiplusStartup(&gdip_tok, &gdip_in, nullptr) == Gdiplus::Ok);
            int guard_rc = privateshot::guard::RunFileGuardSelfTest();
            if (guard_rc == 0) guard_rc = privateshot::guard::RunFileGuardPictureCountSelfTest();
            if (gdip_ok && gdip_tok) {
                Gdiplus::GdiplusShutdown(gdip_tok);
            }
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(guard_rc));
            return guard_rc;
        }
        std::wcerr << L"[FAIL] Unknown option or argument: " << argv[i] << L"\n";
        std::cerr << "Run 'PrivateShot.exe --help' for usage.\n";
        std::cerr.flush();
        return 2;
    }

    if (cli_yes && cli_merge_pack.empty()) {
        std::cerr << "[FAIL] --yes requires --merge-knowledge-pack <file>.\n";
        std::cerr.flush();
        return 2;
    }
    if (!cli_merge_pack.empty()) {
        if (!cli_open_image.empty() || cli_open_guard_tab || cli_enable_diag_pipe || cli_enable_ip_address || g_bg_test.active) {
            std::cerr << "[FAIL] --merge-knowledge-pack cannot be combined with GUI options.\n";
            std::cerr.flush();
            return 2;
        }
        const bool own_profile = (GetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", nullptr, 0) == 0);
        if (own_profile && !cli_yes && !ConfirmMergeIntoOwnProfile()) {
            std::cout << "{\"ok\": false, \"error\": \"cancelled_before_write\"}\n";
            std::cout.flush();
            std::cerr.flush();
            return 1;
        }
        InferenceEngine eng;
        if (!eng.InitializeFromEmbeddedResources(4, true)) {
            std::cerr << "{\"ok\": false, \"error\": \"engine_init_failed\"}\n";
            return 2;
        }
        PS_KnowledgePackReport rep{};
        bool ok = eng.MergeKnowledgePackFile(cli_merge_pack.c_str(), rep, true);
        std::cout << "{\n"
                  << "  \"ok\": " << (ok ? "true" : "false") << ",\n"
                  << "  \"pack_version\": " << rep.pack_version << ",\n"
                  << "  \"s1_dim\": " << rep.s1_dim << ",\n"
                  << "  \"regex_count\": " << rep.regex_count << ",\n"
                  << "  \"merged_new_regex_count\": " << rep.merged_new_regex_count << ",\n"
                  << "  \"s1_seed_confidence\": " << rep.s1_seed_confidence << ",\n"
                  << "  \"error\": \"" << rep.error << "\"\n"
                  << "}\n";
        return ok ? 0 : 1;
    }

    // The limits of the session come before anything of the program exists
    // (block N): no window, no hotkey, no settings file.
    HANDLE session_mutex = nullptr;
    const StartGate gate = CheckStartGate(session_mutex);
    if (gate != StartGate::Go) {
        const ui::UiKey refusal = gate == StartGate::RaisedStart ? ui::UiKey::StartRaisedRefused : ui::UiKey::SecondInstanceRefused;
        MessageBoxW(nullptr, ui::Str(refusal).c_str(), kBaseWindowTitle, MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
        return gate == StartGate::RaisedStart ? 3 : 4;
    }

    EnablePerMonitorDpiAwareness();
    g_app = new AppState();
    LoadUiPreferences(g_app->ui_scale, g_app->dark_mode, g_app->cvd_mode, g_app->show_patterns, g_app->delay_sec, g_app->hotkey_mods, g_app->hotkey_vk, g_app->quick_save_pattern);
    g_app->engine.InitializeFromEmbeddedResources(8, true);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"PrivateShotMainWindow";
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.hbrBackground = nullptr;
    wc.hIcon = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED));
    wc.hIconSm = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
    RegisterClassExW(&wc);

    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int wa_w = wa.right - wa.left;
    int wa_h = wa.bottom - wa.top;
    int win_w = std::min(wa_w - 40, std::max(1280, static_cast<int>(std::round(1260.0f * g_app->ui_scale))));
    int win_h = std::min(wa_h - 40, std::max(780, static_cast<int>(std::round(760.0f * g_app->ui_scale))));

    g_app->hwnd = CreateWindowExW(
        0, wc.lpszClassName, kBaseWindowTitle,
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        wa.left + (wa_w - win_w) / 2, wa.top + (wa_h - win_h) / 2, win_w, win_h,
        nullptr, nullptr, wc.hInstance, nullptr
    );
    DragAcceptFiles(g_app->hwnd, TRUE);
    // Run switch for the opt-in IP layer - deliberately not written back to the config file.
    if (cli_enable_ip_address) g_cat_mask |= PS_CAT_IP;
    ApplyActivePolicy();
    if (!cli_open_image.empty()) {
        LoadImageFileIntoEditor(g_app->hwnd, cli_open_image);
    }
    if (cli_open_guard_tab) {
        g_guard_ui.SetGuardTabActive(true);
        InvalidateRect(g_app->hwnd, nullptr, FALSE);
    }
    if ((cli_enable_diag_pipe || g_diag_pipe_pref) && !g_bg_test.active) {
        SetDiagPipeEnabled(g_app->hwnd, true, nullptr);
        InvalidateRect(g_app->hwnd, nullptr, FALSE);
    }
    if (g_bg_test.active && !BgTestBegin(g_app->hwnd)) return 5;

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    delete g_app;
    g_app = nullptr;
    std::cout.flush();
    std::cerr.flush();
    std::fflush(nullptr);
    TerminateProcess(GetCurrentProcess(), 0u);
    return 0;
}
