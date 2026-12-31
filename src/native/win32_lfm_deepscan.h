// The LFM deep scan in RAM: the job, its start on a worker thread, applying the
// report, the active protection policy and the automatic triggers.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_LFM_DEEPSCAN_H
#define PRIVATESHOT_WIN32_LFM_DEEPSCAN_H

namespace {

struct LfmWork {
    std::vector<uint8_t> bgra;
    int w = 0, h = 0;
    std::vector<PS_Token> toks;
    std::vector<PS_Region> regs;
    PS_DeepScanOptions opt;
};

// Starts the deep scan on a worker thread and returns at once. Nothing in the window is blocked while it runs.
static void StartLfmDeepScan(HWND hwnd, bool is_auto, PS_DeepScanOptions opt) {
    if (!g_app || g_app->raw_zeroed || g_app->raw_bgra.empty() || g_app->img_w <= 0 || g_app->img_h <= 0) return;
    if (g_lfm.busy) {
        // Same image: a scan is running already. Older image: let it wind down, then scan the current one
        // with the strongest requested mode (a manual click must not be downgraded to an auto scan).
        if (g_lfm.gen != g_capture_gen) {
            g_lfm.cancel = true;
            if (!is_auto) {
                g_lfm.pending_manual = true;
                g_lfm.pending_manual_opt = opt;
                g_lfm.pending_auto = false;
            } else if (!g_lfm.pending_manual) {
                g_lfm.pending_auto = true;
            }
        }
        return;
    }
    if (g_lfm.worker.joinable()) g_lfm.worker.join();
    auto* job = new LfmWork();
    job->bgra = g_app->raw_bgra;
    job->w = g_app->img_w;
    job->h = g_app->img_h;
    job->toks = g_app->last_tokens;
    job->regs = g_app->regions;
    job->opt = opt;
    job->opt.cancel = &g_lfm.cancel;
    g_lfm.cancel = false;
    g_lfm.busy = true;
    g_lfm.is_auto = is_auto;
    g_lfm.gen = g_capture_gen;
    g_lfm.t0 = std::chrono::steady_clock::now();
    g_app->lfm_scanning = true;
    g_app->lfm_elapsed_sec = 0.0;
    const int gen = g_lfm.gen;
    g_lfm.worker = std::thread([hwnd, job, gen]() {
        // 100% native C++17 LFM3 d1-2B-ONNX deep scan (zero Python, 0 temp files, 0 sockets); the private copy of the
        // raw image is zeroed as soon as the model has seen it.
        PS_DeepScanReport out = g_app->engine.RunNativeLfmDeepScan(job->bgra, job->w, job->h, job->toks, job->regs, job->opt);
        InferenceEngine::SecureZeroAndVerify(job->bgra);
        delete job;
        {
            std::lock_guard<std::mutex> lk(g_lfm_report.mu);
            g_lfm_report.report = std::move(out);
            g_lfm_report.gen = gen;
            g_lfm_report.ready = true;
        }
        // The message carries the generation only - the report itself stays in app state.
        PostMessageW(hwnd, WM_LFM_DONE, static_cast<WPARAM>(gen), 0);
    });
    SetTimer(hwnd, kLfmTimerId, 250, nullptr);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void RunLfmDeepScanInRAM(HWND hwnd) {
    StartLfmDeepScan(hwnd, false, PS_DeepScanOptions());
}

static void ApplyDeepScanReport(HWND hwnd, const PS_DeepScanReport& rep, bool is_auto);

// WM_LFM_DONE: the worker finished (or noticed its cancel flag).
// The report is owned by the caller (stack of the message handler); this function must
// never free a pointer that reached it through a window message.
// The scan owns its indicator while it runs and nothing else: the banner on the screen
// belongs to the learning step or to the path that put the image there, and it stands
// until that owner changes it - a warning the user has not read must survive the scan.
static void OnLfmDeepScanDone(HWND hwnd, int gen, const PS_DeepScanReport* rep_ptr) {
    if (g_lfm.worker.joinable()) g_lfm.worker.join();
    KillTimer(hwnd, kLfmTimerId);
    g_lfm.busy = false;
    ++g_lfm_done_total;
    const bool was_auto = g_lfm.is_auto;
    if (g_app) {
        g_app->lfm_scanning = false;
        const bool stale = !rep_ptr || gen != g_capture_gen || rep_ptr->cancelled || g_app->raw_zeroed;
        if (stale) {
            ++g_lfm_done_discarded;
            // Said only when the user clicked for it: a scan nobody clicked is routine.
            if (!was_auto) ShowAppToast(ui::Str(ui::UiKey::DeepScanDiscarded), false, 4200);
        } else {
            ApplyDeepScanReport(hwnd, *rep_ptr, was_auto);
        }
    }
    InvalidateRect(hwnd, nullptr, FALSE);
    if (g_lfm.pending_manual) {
        g_lfm.pending_manual = false;
        g_lfm.pending_auto = false;
        const PS_DeepScanOptions next_opt = g_lfm.pending_manual_opt;
        g_lfm.pending_manual_opt = PS_DeepScanOptions{};
        StartLfmDeepScan(hwnd, false, next_opt);
    } else if (g_lfm.pending_auto) {
        g_lfm.pending_auto = false;
        StartAutoDeepScanIfNeeded(hwnd);
    }
}

void CopyTextToClipboard(HWND hwnd, const wchar_t* text);
static void ApplyDeepScanReport(HWND hwnd, const PS_DeepScanReport& rep, bool is_auto) {
    if (!rep.ok) {
        g_app->last_lfm_hits = 0;
        if (!is_auto) {
            std::wstring werr = rep.error.empty() ? L"LFM3 Tiefenscan konnte nicht abgeschlossen werden." : ToWide(rep.error);
            MessageBoxW(hwnd, werr.c_str(), L"PrivateShot \u2014 LFM Tiefenscan", MB_OK | MB_ICONWARNING);
        }
        return;
    }

    g_app->last_lfm_ms = rep.elapsed_ms;
    g_app->last_lfm_cands = rep.candidates;
    g_app->last_lfm_max_prob = rep.max_prob;
    int hits = 0;
    int max_id = -1;
    for (const auto& r : g_app->regions) max_id = std::max(max_id, r.id);

    for (const auto& item : rep.results) {
        const std::string& kind = item.kind;
        if (!(g_cat_mask & (kind == "number" ? PS_CAT_PHONE : PS_CAT_NAMES))) continue; // layer switched off
        float prob = item.prob;
        int rx = item.x, ry = item.y, rw = item.w, rh = item.h;
        const std::string& txt = item.text;
        int reg_idx = item.reg_idx;

        // LiquidAI/d1-2B official calibrated decision threshold: prob >= 0.44..0.48 -> YES (REDACT)
        if (kind == "review") {
            if (reg_idx < 0 || reg_idx >= static_cast<int>(g_app->regions.size())) continue;
            auto& target = g_app->regions[static_cast<size_t>(reg_idx)];
            if (target.x != rx || target.y != ry || target.w != rw || target.h != rh) continue;
            if (target.user_overridden || target.action != "REVIEW") continue;
            if (prob >= 0.44f) {
                target.action = "REDACT";
                target.data_type = "FULL_NAME";
                target.confidence = prob;
                target.reason = "LFM3 d1-2B Tiefenscan (Person best\u00E4tigt)";
                ++hits;
            } else if (prob <= 0.14f) {
                target.action = "SAFE";
                target.confidence = 1.0f - prob;
                target.reason = "LFM3 d1-2B Tiefenscan (Kein Personenname)";
                ++hits;
            }
        } else if (kind == "number") {
            // Number question: only confident answers become a redaction, typed by what the question asked for.
            bool resolved = false;
            for (auto& ex : g_app->regions) {
                int hx = rx + rw / 2, hy = ry + rh / 2;
                if (ex.data_type != "PHONE_NUMBER" || hx < ex.x - 2 || hx > ex.x + ex.w + 2 || hy < ex.y - 2 || hy > ex.y + ex.h + 2) continue;
                resolved = true;
                if (ex.action != "REVIEW" || ex.user_overridden) break; // the user decided meanwhile: that stands
                if (prob >= 0.48f) {
                    ex.action = "REDACT"; ex.confidence = prob;
                    ex.reason = "LFM3 d1-2B Tiefenscan (Telefonnummer)";
                    ++hits;
                } else if (prob <= 0.14f) {
                    ex.action = "SAFE"; ex.confidence = 1.0f - prob;
                    ex.reason = "LFM3 d1-2B Tiefenscan (keine Telefonnummer)";
                    ++hits;
                }
                break;
            }
            if (resolved) continue;
            if (rw < 8 || rh < 6 || prob < 0.48f) continue;
            bool covered = false;
            for (const auto& ex : g_app->regions) {
                const bool enclosed = rx >= ex.x - 4 && rx + rw <= ex.x + ex.w + 4 && ry >= ex.y - 4 && ry + rh <= ex.y + ex.h + 4;
                const bool safe_overlap = ex.user_overridden && ex.action == "SAFE" &&
                                          (std::min(rx + rw, ex.x + ex.w) - std::max(rx, ex.x) > 2) &&
                                          (std::min(ry + rh, ex.y + ex.h) - std::max(ry, ex.y) > 0);
                if ((ex.action == "REDACT" && enclosed) || (ex.user_overridden && enclosed) || safe_overlap) {
                    covered = true; break;
                }
            }
            if (covered) continue;
            PS_Region nr{};
            nr.id = ++max_id;
            nr.x = rx; nr.y = ry; nr.w = rw; nr.h = rh;
            nr.text = txt;
            nr.confidence = prob;
            nr.data_type = item.data_type.empty() ? "PHONE_NUMBER" : item.data_type;
            nr.action = "REDACT";
            nr.reason = "LFM3 d1-2B Tiefenscan (Telefonnummer)";
            g_app->regions.push_back(nr);
            ++hits;
        } else if (rw >= 8 && rh >= 6 && prob >= 0.35f) {
            int rx2 = rx + rw, ry2 = ry + rh;
            int cy = ry + rh / 2;
            bool fully_redacted = false;
            bool user_protected = false;
            int merge_idx = -1;
            for (size_t ei = 0; ei < g_app->regions.size(); ++ei) {
                const auto& ex = g_app->regions[ei];
                int ex_x2 = ex.x + ex.w, ex_y2 = ex.y + ex.h;
                int ex_cy = ex.y + ex.h / 2;
                if (ex.action == "REDACT" && rx >= ex.x - 4 && rx2 <= ex_x2 + 4 && ry >= ex.y - 4 && ry2 <= ex_y2 + 4) {
                    fully_redacted = true;
                    break;
                }
                int ov_x = std::min(rx2, ex_x2) - std::max(rx, ex.x);
                int ov_y = std::min(ry2, ex_y2) - std::max(ry, ex.y);
                if (ov_x > 2 && std::abs(cy - ex_cy) <= std::max(rh, ex.h)) {
                    if (ex.user_overridden) {
                        if (ex.action == "SAFE" && ov_y > 0) {
                            user_protected = true;
                            break;
                        }
                        continue;
                    }
                    merge_idx = static_cast<int>(ei);
                }
            }
            if (fully_redacted || user_protected) continue;

            if (merge_idx >= 0 && prob >= 0.48f) {
                auto& ex = g_app->regions[static_cast<size_t>(merge_idx)];
                int nx1 = std::min(ex.x, rx);
                int ny1 = std::min(ex.y, ry);
                int nx2 = std::max(ex.x + ex.w, rx2);
                int ny2 = std::max(ex.y + ex.h, ry2);
                ex.x = nx1; ex.y = ny1; ex.w = nx2 - nx1; ex.h = ny2 - ny1;
                ex.action = "REDACT";
                ex.data_type = "FULL_NAME";
                ex.confidence = prob;
                if (!txt.empty()) ex.text = txt;
                ex.reason = "LFM3 d1-2B Multimodal-Tiefenscan";
                ++hits;
            } else {
                PS_Region nr{};
                nr.id = ++max_id;
                nr.x = rx;
                nr.y = ry;
                nr.w = rw;
                nr.h = rh;
                nr.text = txt.empty() ? "<LFM Tiefenscan>" : txt;
                nr.confidence = prob;
                if (prob >= 0.48f) {
                    nr.data_type = "FULL_NAME";
                    nr.action = "REDACT";
                    nr.reason = "LFM3 d1-2B Multimodal-Tiefenscan";
                } else {
                    nr.data_type = "AMBIGUOUS_NAME";
                    nr.action = "REVIEW";
                    nr.reason = "LFM3 d1-2B Tiefenscan (Pr\u00FCfung)";
                }
                g_app->regions.push_back(nr);
                ++hits;
            }
        }
    }

    g_app->last_lfm_hits = hits;
    if (hits > 0) {
        g_app->has_uncommitted_learning = true;
        g_app->studio.MarkPreviewDirty();
    }
    InvalidateRect(hwnd, nullptr, FALSE);

    if (!is_auto && rep.model_label.find("d1-2B-ONNX") == std::string::npos) {
        const wchar_t* msg =
            L"Der integrierte Offline-Tiefenscan wurde ausgef\u00FChrt (PrivateShot arbeitet vollst\u00E4ndig ohne externes LLM).\n\n"
            L"Das optionale multimodale Modell LiquidAI/d1-2B-ONNX (~1,95 GB, LFM Open License v1.0) ist lokal noch nicht installiert.\n"
            L"Aus Sicherheitsgr\u00FCnden enth\u00E4lt PrivateShot.exe keinerlei Netzwerk-DLLs.\n\n"
            L"Offizielle Quelle: https://huggingface.co/LiquidAI/d1-2B-ONNX\n\n"
            L"\u2022 [Ja]        Gepr\u00FCften PowerShell-Installationsbefehl (SHA-256) in Zwischenablage kopieren\n"
            L"\u2022 [Nein]      Lokalen Modell-Ordner (%LOCALAPPDATA%\\PrivateShot\\models) im Explorer \u00F6ffnen\n"
            L"\u2022 [Abbrechen] Ohne externes Modell weiterarbeiten";
        int choice = MessageBoxW(hwnd, msg, L"PrivateShot \u2014 Optionales LFM-3 Modell",
                                 MB_YESNOCANCEL | MB_ICONINFORMATION);
        if (choice == IDYES) {
            CopyTextToClipboard(
                hwnd,
                L"powershell -NoProfile -ExecutionPolicy Bypass -File .\\scripts\\fetch_optional_lfm3.ps1"
            );
            ShowAppToast(L"LFM-3 Setup-Befehl (SHA-256) in Zwischenablage kopiert.", true);
        } else if (choice == IDNO) {
            wchar_t local_app[MAX_PATH] = {0};
            if (GetEnvironmentVariableW(L"LOCALAPPDATA", local_app, MAX_PATH) > 0) {
                std::wstring ps_dir = std::wstring(local_app) + L"\\PrivateShot";
                std::wstring models_dir = ps_dir + L"\\models";
                CreateDirectoryW(ps_dir.c_str(), nullptr);
                CreateDirectoryW(models_dir.c_str(), nullptr);
                ShellExecuteW(hwnd, L"open", models_dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
        }
    }
}

// Applies the active layers to the current findings and to the learning baseline, and shows in the window title
// when anything is left readable on purpose.
void ApplyActivePolicy() {
    if (!g_app) return;
    // A layer that parks or restores a verdict changes what the export shows. The preview and
    // the thumbnail of the tray were drawn from the regions of before, so the change is marked
    // here: a caller that only applied the mask - a tray slot stashed under another mask and
    // loaded now - has nothing else that says so.
    if (InferenceEngine::ApplyCategoryPolicy(g_app->regions, g_cat_mask) > 0) {
        g_app->studio.MarkPreviewDirty();
    }
    InferenceEngine::ApplyCategoryPolicy(g_app->initial_regions, g_cat_mask);
    // The IP layer is gated in the detector itself: switched off, no IP literal is found at all.
    // The detector hears of the layer before the File Guard does: a preview the File Guard
    // reads again because of the mask is read under the layer of now.
    g_app->engine.SetIpProtectionEnabled((g_cat_mask & PS_CAT_IP) != 0);
    g_guard_ui.SetCategoryMask(g_cat_mask);
    if (!g_app->hwnd) return;
    std::wstring title = kBaseWindowTitle;
    if ((g_cat_mask & PS_CAT_ALL) != PS_CAT_ALL) {
        std::wstring off;
        auto add = [&](unsigned bit, const wchar_t* name) {
            if (g_cat_mask & bit) return;
            if (!off.empty()) off += L", ";
            off += name;
        };
        add(PS_CAT_NAMES, L"Namen");
        add(PS_CAT_PHONE, L"Telefon");
        add(PS_CAT_EMAIL, L"E-Mail");
        add(PS_CAT_FINANCE, L"Finanzen/Secrets");
        add(PS_CAT_ADDRESS, L"Adressen/Geburtsdaten");
        add(PS_CAT_CUSTOM, L"Eigene Muster");
        title += L"   \u26A0 Ebenen aus (bleiben lesbar): " + off;
    }
    SetWindowTextW(g_app->hwnd, title.c_str());
    InvalidateRect(g_app->hwnd, nullptr, FALSE);
}

void StartAutoDeepScanIfNeeded(HWND hwnd) {
    if (!g_app || !g_auto_deepscan || g_app->raw_zeroed || g_app->raw_bgra.empty()) return;
    PS_DeepScanNeed need = g_app->engine.AssessDeepScanNeed(g_app->last_tokens, g_app->regions);
    // A switched-off layer has nothing to decide
    if (!(g_cat_mask & PS_CAT_NAMES)) need.review_regions = 0;
    if (!(g_cat_mask & PS_CAT_PHONE)) need.open_number_runs = 0;
    if (!need.needed()) return;
    // Ask only what is open. The extra full-image box search (the slowest part) stays with the manual button.
    PS_DeepScanOptions opt;
    opt.ask_names = need.review_regions > 0;
    opt.ask_numbers = need.open_number_runs > 0;
    opt.visual_fallback = false;
    StartLfmDeepScan(hwnd, true, opt);
}

void MaybeAutoTriggerLfmFallback(HWND hwnd) {
    // Called once per accepted capture (or when re-enabling layers). The fast result is on screen already (<0.5 s).
    // Open numbers are shown as yellow doubts at once; the deep scan follows in the background, only when there is
    // something to decide and the local model is installed, and turns each doubt red or green when it is done.
    if (!g_app || g_app->raw_zeroed || g_app->raw_bgra.empty()) return;
    int max_id = -1;
    for (const auto& r : g_app->regions) max_id = std::max(max_id, r.id);
    for (auto& r : g_app->engine.BuildOpenNumberReviewRegions(g_app->last_tokens, g_app->regions)) {
        int rcx = r.x + r.w / 2, rcy = r.y + r.h / 2;
        bool dup = false;
        for (const auto& ex : g_app->regions) {
            if (rcx >= ex.x - 2 && rcx <= ex.x + ex.w + 2 && rcy >= ex.y - 2 && rcy <= ex.y + ex.h + 2) { dup = true; break; }
        }
        if (dup) continue;
        r.id = ++max_id;
        g_app->regions.push_back(r);
        g_app->initial_regions.push_back(r);
    }
    ApplyActivePolicy();
    if (g_auto_deepscan && InferenceEngine::HasLocalD1ModelFiles()) {
        StartAutoDeepScanIfNeeded(hwnd);
    }
}

} // namespace

#endif // PRIVATESHOT_WIN32_LFM_DEEPSCAN_H
