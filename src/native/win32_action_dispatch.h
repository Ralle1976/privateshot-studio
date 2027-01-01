// Pan and zoom of the editor picture, and the one dispatcher that turns a
// command id into its action.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_ACTION_DISPATCH_H
#define PRIVATESHOT_WIN32_ACTION_DISPATCH_H

namespace {

// The one pan entrance (hook B-1): wheel and middle-drag dock here. The pan is
// stored as the picture placement offset relative to the canvas origin; the
// layout clamps both axes on the next paint (invariant 6: at least one image
// row and column stay visible).
static void StudioPanBy(HWND hwnd, float dx, float dy) {
    if (!g_app || g_app->raw_zeroed || g_app->raw_bgra.empty() || g_app->img_w <= 0 || g_app->img_h <= 0) return;
    v3::StudioState& st = g_app->studio;
    if (st.view.scale <= 0.05f) {
        // Leaving the fit mode: the pan starts from where the picture sits now,
        // so the first wheel notch moves it instead of teleporting it.
        st.view.scale = g_app->canvas_scale;
        st.view.pan_x = g_app->canvas_ox - g_app->studio_layout.canvas_rect.X;
        st.view.pan_y = g_app->canvas_oy - g_app->studio_layout.canvas_rect.Y;
    }
    st.view.pan_x += dx;
    st.view.pan_y += dy;
    InvalidateRect(hwnd, nullptr, FALSE);
}

// The one zoom entrance (hook B-1): the buttons and Ctrl+wheel dock here. The
// image point under the focus stays at its screen place (invariant 3); the
// focus is the pointer over the canvas (Ctrl+wheel), else the image center
// (the buttons). A zoom gesture leaves the fit mode; the layout clamps on the
// next paint - invariant 6 wins over the anchor when both bite.
static void StudioZoomAt(HWND hwnd, float delta, float fx, float fy) {
    if (!g_app || g_app->raw_zeroed || g_app->raw_bgra.empty() || g_app->img_w <= 0 || g_app->img_h <= 0) return;
    v3::StudioState& st = g_app->studio;
    const float cur = (st.view.scale > 0.05f) ? st.view.scale : g_app->canvas_scale;
    const float next = std::clamp(cur + delta, v3::kEditorMinZoom, v3::kEditorMaxZoom);
    if (next == cur) return;
    const float px = (fx - g_app->canvas_ox) / g_app->canvas_scale;
    const float py = (fy - g_app->canvas_oy) / g_app->canvas_scale;
    st.view.scale = next;
    st.view.pan_x = (fx - px * next) - g_app->studio_layout.canvas_rect.X;
    st.view.pan_y = (fy - py * next) - g_app->studio_layout.canvas_rect.Y;
    InvalidateRect(hwnd, nullptr, FALSE);
}

void TriggerAction(HWND hwnd, int id) {
    if (!g_app) return;
    ClearComparePeek(hwnd);
    if (g_app->lfm_scanning && id == ID_BTN_DEEPSCAN) return; // one scan at a time; everything else stays usable
    bool has_img = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;

    if (id == ID_TAB_EDITOR) {
        g_guard_ui.SetGuardTabActive(false);
        InvalidateRect(hwnd, nullptr, FALSE);
        return;
    }
    if (id == ID_TAB_GUARD) {
        g_guard_ui.SetGuardTabActive(true);
        if (g_guard_ui.IsScanning()) {
            SetTimer(hwnd, kGuardPollTimerId, 350, nullptr);
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return;
    }
    if (id == ID_BTN_STYLE_BLACK || id == ID_BTN_STYLE_PIXELATE || id == ID_BTN_STYLE_BLUR || id == ID_BTN_STYLE_SMARTFILL) {
        int st = 0;
        if (id == ID_BTN_STYLE_PIXELATE) st = 1;
        else if (id == ID_BTN_STYLE_BLUR) st = 2;
        else if (id == ID_BTN_STYLE_SMARTFILL) st = 3;
        SetRedactStyle(hwnd, st);
        return;
    }
    if (id == ID_BTN_UNDO) {
        UndoRedoAction(hwnd, false);
        return;
    }
    if (id == ID_BTN_REDO) {
        UndoRedoAction(hwnd, true);
        return;
    }
    if (id == ID_BTN_CLIPBOARD) {
        if (has_img) CopyRedactedToClipboard(hwnd);
        return;
    }
    if (id == ID_BTN_QUICK_SAVE) {
        if (has_img) QuickSaveAction(hwnd);
        return;
    }
    if (id == ID_BTN_AUTOMASK) {
        if (has_img) AutoMaskSensitiveZones(hwnd);
        return;
    }
    if (id == ID_BTN_CAPTURE_ACTIVE) {
        RunActiveMonitorCapture(hwnd);
        return;
    }
    if (id == ID_BTN_OPEN_FILE) {
        OpenImageFileIntoEditor(hwnd);
        return;
    }
    if (id == ID_BTN_GUARD_BACK) {
        g_guard_ui.SetGuardTabActive(true);
        InvalidateRect(hwnd, nullptr, FALSE);
        return;
    }
    if (id == ID_BTN_GUARD_COMMIT_REPLACE && has_img && g_app->guard_edit_uid != 0) {
        ExportDoubts guard_doubts = ExportDoubts::None;
        if (!ResolveExportDoubts(hwnd, L"ersetzen", guard_doubts)) return;
        bool profile_written = true;
        if (HasPendingUserLearningEdits()) {
            int nrx = 0;
            bool upd = false;
            // The result says whether the profile took the step: a learning that stayed in
            // RAM must not be announced as one that was stored.
            profile_written = g_app->engine.CommitUserLearningAndSave(g_app->initial_regions, g_app->regions, g_app->last_tokens, nrx, upd);
            g_app->has_uncommitted_learning = false;
        }
        std::wstring replaced_path;
        if (g_guard_ui.CommitEditorSessionAndReplace(
                hwnd, g_app->regions, replaced_path,
                &g_app->studio.annotations, &g_app->studio.crop)) {
            g_app->raw_zeroed = InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
            g_app->last_tokens.clear();
            g_app->initial_regions.clear();
            g_app->regions.clear();
            ResetStudioDocumentState();
            const uint64_t done_id = g_app->session_tray.ActiveId();
            if (done_id != 0) g_app->session_tray.CloseSlot(done_id);
            LoadActiveTraySlotToEditor(hwnd);
            g_app->last_saved_path = replaced_path;
            std::wstring msg;
            const wchar_t* title;
            if (g_guard_ui.LastCommitDeletedOriginal()) {
                msg = L"Die E-Mail wurde erfolgreich geschw\u00E4rzt als PDF gespeichert:\n\n" + replaced_path +
                      L"\n\n\u2022 Die ungeschw\u00E4rzte Original-Mail wurde auf deinen Wunsch gel\u00F6scht.\n";
                title = L"PrivateShot Datei-W\u00E4chter \u2014 Exportiert & RAM genullt";
            } else if (g_guard_ui.LastCommitWroteCopy()) {
                msg = L"Die geschw\u00E4rzte Kopie wurde erfolgreich gespeichert:\n\n" + replaced_path +
                      L"\n\n\u2022 Das Original ist unver\u00E4ndert und enth\u00E4lt weiterhin personenbezogene Daten.\n"
                      L"\u2022 Eine vorhandene Datei wurde nicht \u00FCberschrieben.\n";
                title = L"PrivateShot Datei-W\u00E4chter \u2014 Kopie erstellt & RAM genullt";
            } else {
                msg = L"Die Datei wurde erfolgreich geschw\u00E4rzt ersetzt:\n\n" + replaced_path +
                      L"\n\n\u2022 Original-Zeitstempel (Erstellt / Ge\u00E4ndert): EXAKT BEIBEHALTEN\n";
                title = L"PrivateShot Datei-W\u00E4chter \u2014 Ersetzt & RAM genullt";
            }
            msg += L"\u2022 Rohbild im RAM genullt (RtlSecureZeroMemory): ";
            msg += (g_app->raw_zeroed ? L"BEST\u00C4TIGT (0x00)" : L"Pr\u00FCfung");
            if (!profile_written) {
                // The learning stayed in RAM: the message says so, and the banner keeps it
                // in front of any banner carried by the next tray slot.
                msg += ui::Str(ui::UiKey::LearningNotWrittenNote);
                g_app->last_learn_banner = LearningProfileWarning(false, g_app->last_learn_banner);
                g_app->last_banner_is_success = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            if (guard_doubts == ExportDoubts::Kept) {
                msg += L"\n\n\u26A0 Offene Zweifelsf\u00E4lle (gelb) bleiben in der Datei sichtbar (evtl. personenbezogene Daten!).";
            }
            MessageBoxW(hwnd, msg.c_str(), title, MB_OK | MB_ICONINFORMATION);
        } else if (!profile_written) {
            // The replace was cancelled or failed, but the learning step stayed in RAM:
            // keep the warning on the banner so it is never lost silently.
            g_app->last_learn_banner = LearningProfileWarning(false, g_app->last_learn_banner);
            g_app->last_banner_is_success = false;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return;
    }

    if (id == ID_BTN_CAPTURE) {
        RunInteractiveSnipOverlay(hwnd, 200);
    } else if (id == ID_BTN_CAPTURE_DELAY) {
        RunInteractiveSnipOverlay(hwnd, g_app->delay_sec * 1000);
    } else if (id == ID_OPEN_DELAY_MENU) {
        OpenDelayMenu(hwnd, false);
    } else if (id == ID_BTN_CAPTURE_FULL) {
        RunVisualMonitorPicker(hwnd);
    } else if (id == ID_BTN_DEMO) {
        LoadBuiltInDemo();
    } else if (id == ID_BTN_DEEPSCAN && has_img) {
        RunLfmDeepScanInRAM(hwnd);
    } else if (id == ID_BTN_REDACT_AMBIG && has_img) {
        PushRegionHistory();
        bool any_flipped = false;
        for (auto& r : g_app->regions) {
            if (r.action == "REVIEW") {
                r.action = "REDACT";
                r.user_overridden = true;
                any_flipped = true;
            }
        }
        if (any_flipped) {
            g_app->studio.MarkPreviewDirty();
            g_app->has_uncommitted_learning = true;
            g_app->last_learn_banner.clear();
        }
        InvalidateRect(hwnd, nullptr, FALSE);
    } else if (id == ID_BTN_REDACT_FIRSTNAMES && has_img) {
        PushRegionHistory();
        bool any_flipped = false;
        for (auto& r : g_app->regions) {
            if (r.action == "SAFE" && r.data_type == "SAFE_FIRST_NAME_ONLY" && r.policy_prev_action.empty()) {
                r.action = "REDACT";
                r.user_overridden = true;
                any_flipped = true;
            }
        }
        if (any_flipped) {
            g_app->studio.MarkPreviewDirty();
            g_app->has_uncommitted_learning = true;
            g_app->last_learn_banner.clear();
        }
        InvalidateRect(hwnd, nullptr, FALSE);
    } else if (id == ID_BTN_LEARN_NOW && has_img) {
        CommitActiveScreenLearning(hwnd, true);
    } else if (id == ID_BTN_TOGGLE_SAFE) {
        g_app->show_safe = !g_app->show_safe;
        InvalidateRect(hwnd, nullptr, FALSE);
    } else if (id == ID_BTN_SAVE && has_img) {
        ExportDoubts save_doubts = ExportDoubts::None;
        if (!ResolveExportDoubts(hwnd, L"speichern", save_doubts)) return;
        wchar_t file_buf[MAX_PATH] = L"redacted_screenshot.png";
        wchar_t init_dir[MAX_PATH] = {0};
        wchar_t up_buf[MAX_PATH] = {0};
        if (GetEnvironmentVariableW(L"USERPROFILE", up_buf, MAX_PATH) > 0) {
            std::wstring od_pics = std::wstring(up_buf) + L"\\OneDrive\\Bilder";
            std::wstring loc_pics = std::wstring(up_buf) + L"\\Pictures";
            if (GetFileAttributesW(od_pics.c_str()) != INVALID_FILE_ATTRIBUTES) {
                wcscpy_s(init_dir, od_pics.c_str());
            } else if (GetFileAttributesW(loc_pics.c_str()) != INVALID_FILE_ATTRIBUTES) {
                wcscpy_s(init_dir, loc_pics.c_str());
            }
        }
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd;
        ofn.lpstrFilter = L"PNG Image (*.png)\0*.png\0";
        ofn.lpstrFile = file_buf;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrInitialDir = (init_dir[0] != 0) ? init_dir : nullptr;
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
        ofn.lpstrDefExt = L"png";
        if (GetSaveFileNameW(&ofn)) {
            // A file with several pictures is never written over: the save would hold the picture of the editor and
            // drop the other pictures of the file without a word. A file that cannot be counted (over the limit
            // of the counter, locked, changing while it is read) is never written over either.
            privateshot::pictures::Count target_pictures;
            if (GetFileAttributesW(file_buf) != INVALID_FILE_ATTRIBUTES &&
                (!privateshot::pictures::CountPicturesInFile(file_buf, target_pictures) ||
                 (target_pictures.is_image && !target_pictures.IsSingle()))) {
                MessageBoxW(
                    hwnd,
                    privateshot::pictures::RefusalText(target_pictures).c_str(),
                    ui::Str(ui::UiKey::GuardMultiPictureTitle).c_str(),
                    MB_OK | MB_ICONWARNING);
                return;
            }
            int new_rx = 0;
            bool db_upd = false;
            bool had_pending_save = HasPendingUserLearningEdits();
            PS_HeuristicsStats before_save = g_app->engine.GetHeuristicsStats();
            // Stage-3 Learn-on-Commit: only final committed regions (M_init vs M_final) train System-1 weights!
            // The result says whether the profile took the step: a learning that stayed in
            // RAM must not be announced as one that was stored.
            const bool profile_written = g_app->engine.CommitUserLearningAndSave(
                g_app->initial_regions, g_app->regions, g_app->last_tokens, new_rx, db_upd);
            PS_HeuristicsStats after_save = g_app->engine.GetHeuristicsStats();
            int delta_save_hashes = std::max(
                0,
                (after_save.learned_name_hash_count + after_save.learned_safe_hash_count) -
                (before_save.learned_name_hash_count + before_save.learned_safe_hash_count)
            );
            g_app->has_uncommitted_learning = false;
            g_app->last_learn_banner.clear();
            g_app->last_banner_is_success = false;
            bool zv = false;
            std::vector<uint8_t> exported;
            int out_w = 0, out_h = 0;
            bool saved_ok = false;
            if (v3::RenderFinalStudioExport(
                    g_app->raw_bgra, g_app->img_w, g_app->img_h,
                    g_app->regions, g_app->studio.annotations, g_app->studio.crop,
                    exported, out_w, out_h)) {
                saved_ok = v2::SaveBgraToPng(exported, out_w, out_h, file_buf);
                InferenceEngine::SecureZeroAndVerify(exported);
            }
            zv = InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
            g_app->raw_zeroed = zv;
            g_app->last_tokens.clear();
            g_app->initial_regions.clear();
            if (saved_ok) {
                const std::wstring saved_path_copy(file_buf);
                g_app->guard_edit_uid = 0;
                g_app->guard_edit_page = 0;
                g_guard_ui.ClearActiveEditorSession();
                g_app->regions.clear();
                ResetStudioDocumentState();
                const uint64_t saved_id = g_app->session_tray.ActiveId();
                if (saved_id != 0) g_app->session_tray.CloseSlot(saved_id);
                LoadActiveTraySlotToEditor(hwnd);
                if (!profile_written) {
                    // The learning stayed in RAM: keep the warning in front of any banner
                    // carried by the next tray slot.
                    g_app->last_learn_banner = LearningProfileWarning(false, g_app->last_learn_banner);
                    g_app->last_banner_is_success = false;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                g_app->last_saved_path = saved_path_copy;
                std::wstring learn_note;
                if (had_pending_save || db_upd || delta_save_hashes > 0 || new_rx > 0) {
                    if (profile_written) {
                        learn_note = L"\n\n\u2713 KI-LERNSCHRITT AUSGEF\u00DCHRT:\n"
                                     L"Deine Korrekturen wurden lokal gelernt (+" + std::to_wstring(delta_save_hashes) +
                                     L" Einweg-Hashes, +" + std::to_wstring(new_rx) +
                                     L" Code-Regex, Durchlauf #" + std::to_wstring(after_save.s1_commit_count) +
                                     L", 0 Klartext-Namen).\nBeim n\u00E4chsten Scan erkennt System-1 diese Muster sofort automatisch.";
                    } else {
                        // The profile did not take the step: the learning is in RAM only
                        // and is gone at the next start. The note says that instead of
                        // announcing a learning that was stored.
                        learn_note = ui::Str(ui::UiKey::LearningNotWrittenNote);
                    }
                }
                std::wstring doubt_note;
                std::wstring lead = L"Geschw\u00E4rzte PNG-Datei gespeichert unter:\n\n";
                if (save_doubts == ExportDoubts::Kept) {
                    lead = L"PNG-Datei gespeichert unter (offene Zweifelsf\u00E4lle bleiben sichtbar):\n\n";
                    doubt_note = L"\n\n\u26A0 Die gelben Zweifelsf\u00E4lle bleiben im Bild lesbar (evtl. personenbezogene Daten!).";
                }
                std::wstring msg = lead + saved_path_copy +
                                   L"\n\nRohbild im RAM genullt (RtlSecureZeroMemory): " + (zv ? L"BEST\u00C4TIGT (0x00)" : L"Pr\u00FCfung") +
                                   doubt_note + learn_note;
                MessageBoxW(hwnd, msg.c_str(), L"PrivateShot \u2014 Gespeichert & RAM genullt", MB_OK | MB_ICONINFORMATION);
            } else {
                std::wstring err_msg = L"Speichern der PNG-Datei fehlgeschlagen.";
                if (!profile_written) {
                    err_msg += ui::Str(ui::UiKey::LearningNotWrittenNote);
                    g_app->last_learn_banner = LearningProfileWarning(false, g_app->last_learn_banner);
                    g_app->last_banner_is_success = false;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                MessageBoxW(hwnd, err_msg.c_str(), L"PrivateShot Fehler", MB_OK | MB_ICONERROR);
            }
        }
    } else if (id == ID_BTN_WIPE && has_img) {
        WipeAllStudioRam(hwnd);
    } else if (id == ID_BTN_THEME) {
        OpenThemeMenu(hwnd);
    } else if (id == ID_BTN_PROTECT_LEVELS) {
        OpenProtectLevelsMenu(hwnd);
    } else if (id == ID_BTN_MORE_MENU) {
        OpenMoreMenu(hwnd);
    } else if (id == ID_BTN_SHORTCUTS_AI) {
        RunShortcutsAndAiDialog(hwnd);
    } else if (id == ID_BTN_HELP) {
        OpenHelpHtml(hwnd);
    } else if (id == ID_BTN_ABOUT) {
        RunAboutDialog(hwnd);
    } else if (id == ID_BTN_COMPACT) {
        ShowWindow(hwnd, SW_HIDE);
        ShowEdgeSliders(true);
    } else if (id == ID_SLIDER_OPEN_EDITOR) {
        ShowWindow(hwnd, SW_SHOW);
        if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
        SetForegroundWindow(hwnd);
    } else if (id == ID_BTN_ZOOM_OUT) {
        if (!g_guard_ui.IsGuardTabActive() && has_img) {
            // The seen crop stays: the anchor is the image center (invariant 3).
            const float fcx = g_app->canvas_ox + g_app->img_w * g_app->canvas_scale * 0.5f;
            const float fcy = g_app->canvas_oy + g_app->img_h * g_app->canvas_scale * 0.5f;
            StudioZoomAt(hwnd, -0.20f, fcx, fcy);
        } else {
            AdjustUiScale(hwnd, -0.15f);
        }
    } else if (id == ID_BTN_ZOOM_IN) {
        if (!g_guard_ui.IsGuardTabActive() && has_img) {
            const float fcx = g_app->canvas_ox + g_app->img_w * g_app->canvas_scale * 0.5f;
            const float fcy = g_app->canvas_oy + g_app->img_h * g_app->canvas_scale * 0.5f;
            StudioZoomAt(hwnd, +0.20f, fcx, fcy);
        } else {
            AdjustUiScale(hwnd, +0.15f);
        }
    }
}

} // namespace

#endif // PRIVATESHOT_WIN32_ACTION_DISPATCH_H
