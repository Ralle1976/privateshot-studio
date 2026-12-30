// Wave 22 Session-Tray, Rapid Doubt Review, Hold-to-Compare, and tray-aware
// File-Guard editor transitions for the main window shell.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_SESSION_TRAY_H
#define PRIVATESHOT_WIN32_SESSION_TRAY_H

namespace {

void ClearComparePeek(HWND hwnd) {
    if (g_app && g_app->studio.compare_peek_active) {
        g_app->studio.compare_peek_active = false;
        if (hwnd && IsWindow(hwnd)) InvalidateRect(hwnd, nullptr, FALSE);
    }
}

bool BuildActiveSlotThumbnailVector(std::vector<uint8_t>& out_thumb) {
    out_thumb.clear();
    if (!g_app || g_app->raw_zeroed || g_app->raw_bgra.empty() || g_app->img_w <= 0 || g_app->img_h <= 0) {
        return false;
    }
    if (!g_app->studio.crop.active &&
        v3::EnsureStudioPreviewBuffer(g_app->studio, g_app->raw_bgra, g_app->img_w, g_app->img_h, g_app->regions)) {
        return privateshot::tray::BuildRedactedThumbnailBGRA(
            g_app->studio.preview_bgra, g_app->img_w, g_app->img_h,
            privateshot::tray::kTrayThumbW, privateshot::tray::kTrayThumbH, out_thumb
        );
    }
    return privateshot::tray::BuildRedactedSlotThumbnail(
        g_app->raw_bgra, g_app->img_w, g_app->img_h,
        g_app->regions, g_app->studio.annotations, g_app->studio.crop,
        privateshot::tray::kTrayThumbW, privateshot::tray::kTrayThumbH, out_thumb
    );
}

void RefreshActiveTrayThumbnailIfNeeded() {
    if (!g_app || g_app->raw_zeroed || g_app->raw_bgra.empty() || g_app->img_w <= 0 || g_app->img_h <= 0) {
        return;
    }
    if (g_app->session_tray.Count() < 2) return;
    if (g_app->tray_thumb_rev == g_app->studio.preview_rev) return;
    privateshot::tray::SessionSlot* cur = g_app->session_tray.ActiveSlot();
    if (!cur) return;
    BuildActiveSlotThumbnailVector(cur->thumb_bgra);
    cur->thumb_w = privateshot::tray::kTrayThumbW;
    cur->thumb_h = privateshot::tray::kTrayThumbH;
    g_app->tray_thumb_rev = g_app->studio.preview_rev;
}

void CommitActiveEditorToTraySlot() {
    if (!g_app) return;
    ClearComparePeek(nullptr);
    const bool has_img = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
    if (!has_img) return;
    InvalidateLfmJob();

    privateshot::tray::SessionSlot* cur = g_app->session_tray.ActiveSlot();
    if (!cur) {
        privateshot::tray::SessionSlot fresh{};
        fresh.label = privateshot::tray::MakeDefaultSlotLabel(g_app->img_from_screen ? L"Monitor" : L"Aufnahme");
        g_app->session_tray.PushOrStash(std::move(fresh));
        cur = g_app->session_tray.ActiveSlot();
    }
    if (!cur) return;

    BuildActiveSlotThumbnailVector(cur->thumb_bgra);
    cur->thumb_w = privateshot::tray::kTrayThumbW;
    cur->thumb_h = privateshot::tray::kTrayThumbH;
    cur->raw_bgra = std::move(g_app->raw_bgra);
    cur->img_w = g_app->img_w;
    cur->img_h = g_app->img_h;
    cur->img_screen_x = g_app->img_screen_x;
    cur->img_screen_y = g_app->img_screen_y;
    cur->img_from_screen = g_app->img_from_screen;
    cur->last_tokens = std::move(g_app->last_tokens);
    cur->regions = std::move(g_app->regions);
    cur->initial_regions = std::move(g_app->initial_regions);
    cur->annotations = std::move(g_app->studio.annotations);
    cur->crop = g_app->studio.crop;
    cur->history = std::move(g_app->history);
    cur->view = g_app->studio.view;
    cur->redact_style = g_app->redact_style;
    cur->last_ms = g_app->last_ms;
    cur->last_learn_banner = std::move(g_app->last_learn_banner);
    cur->last_banner_is_success = g_app->last_banner_is_success;
    cur->has_uncommitted_learning = g_app->has_uncommitted_learning;
    cur->guard_edit_uid = g_app->guard_edit_uid;
    cur->guard_edit_page = g_app->guard_edit_page;
    cur->last_saved_path = std::move(g_app->last_saved_path);

    g_app->raw_zeroed = true;
    g_app->img_w = 0;
    g_app->img_h = 0;
    InferenceEngine::SecureZeroAndVerify(g_app->studio.preview_bgra);
    std::vector<uint8_t>().swap(g_app->studio.preview_bgra);
    g_app->studio.preview_w = 0;
    g_app->studio.preview_h = 0;
}

void RegisterNewActiveTraySlot(const std::wstring& kind_tag) {
    if (!g_app || g_app->raw_zeroed || g_app->raw_bgra.empty() || g_app->img_w <= 0 || g_app->img_h <= 0) {
        return;
    }
    privateshot::tray::SessionSlot slot{};
    slot.label = privateshot::tray::MakeDefaultSlotLabel(kind_tag);
    slot.img_w = g_app->img_w;
    slot.img_h = g_app->img_h;
    slot.img_screen_x = g_app->img_screen_x;
    slot.img_screen_y = g_app->img_screen_y;
    slot.img_from_screen = g_app->img_from_screen;
    slot.thumb_w = privateshot::tray::kTrayThumbW;
    slot.thumb_h = privateshot::tray::kTrayThumbH;
    BuildActiveSlotThumbnailVector(slot.thumb_bgra);
    slot.raw_bgra = std::move(g_app->raw_bgra);
    g_app->session_tray.PushOrStash(std::move(slot));
    if (auto* act = g_app->session_tray.ActiveSlot()) {
        g_app->raw_bgra = std::move(act->raw_bgra);
    }
    g_app->raw_zeroed = g_app->raw_bgra.empty();
    g_app->tray_thumb_rev = g_app->studio.preview_rev;
}

void LoadActiveTraySlotToEditor(HWND hwnd) {
    if (!g_app) return;
    ClearComparePeek(nullptr);
    InvalidateLfmJob();
    g_app->last_lfm_ms = 0.0;
    g_app->last_lfm_hits = 0;
    g_app->last_lfm_cands = 0;
    g_app->last_lfm_max_prob = 0.0f;

    InferenceEngine::SecureZeroAndVerify(g_app->studio.preview_bgra);
    std::vector<uint8_t>().swap(g_app->studio.preview_bgra);
    g_app->studio.preview_w = 0;
    g_app->studio.preview_h = 0;

    privateshot::tray::SessionSlot* act = g_app->session_tray.ActiveSlot();
    if (!act) {
        InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
        g_app->raw_zeroed = true;
        g_app->img_w = 0;
        g_app->img_h = 0;
        g_app->last_tokens.clear();
        g_app->regions.clear();
        g_app->initial_regions.clear();
        g_app->has_uncommitted_learning = false;
        g_app->last_learn_banner.clear();
        g_app->last_banner_is_success = false;
        g_app->guard_edit_uid = 0;
        g_app->guard_edit_page = 0;
        g_guard_ui.ClearActiveEditorSession();
        g_app->img_from_screen = false;
        ResetStudioDocumentState();
        ApplyActivePolicy();
        if (hwnd && IsWindow(hwnd)) InvalidateRect(hwnd, nullptr, FALSE);
        return;
    }

    CancelInlineTextEdit(hwnd);
    InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
    g_app->raw_bgra = std::move(act->raw_bgra);
    g_app->img_w = act->img_w;
    g_app->img_h = act->img_h;
    g_app->img_screen_x = act->img_screen_x;
    g_app->img_screen_y = act->img_screen_y;
    g_app->img_from_screen = act->img_from_screen;
    g_app->last_tokens = std::move(act->last_tokens);
    g_app->regions = std::move(act->regions);
    g_app->initial_regions = std::move(act->initial_regions);
    g_app->studio.annotations = std::move(act->annotations);
    g_app->studio.crop = act->crop;
    g_app->studio.crop_draft = v3::CropRect{};
    g_app->studio.cropping_drag = false;
    g_app->studio.selected_ann_idx = -1;
    g_app->studio.hover_ann_idx = -1;
    g_app->studio.drawing_ann = false;
    g_app->studio.dragging_ann = false;
    g_app->studio.focused_review_idx = -1;
    g_app->studio.compare_peek_active = false;
    g_app->studio.color_picker_open = false;
    g_app->studio.layers_scroll = 0;
    g_app->studio.step_counter = v3::NextStepBadgeNumber(g_app->studio.annotations);
    g_app->history = std::move(act->history);
    g_app->studio.view = act->view;
    g_app->redact_style = act->redact_style;
    g_app->last_ms = act->last_ms;
    g_app->last_learn_banner = std::move(act->last_learn_banner);
    g_app->last_banner_is_success = act->last_banner_is_success;
    g_app->has_uncommitted_learning = act->has_uncommitted_learning;
    g_app->guard_edit_uid = act->guard_edit_uid;
    g_app->guard_edit_page = act->guard_edit_page;
    g_app->last_saved_path = std::move(act->last_saved_path);
    g_app->raw_zeroed = g_app->raw_bgra.empty();
    g_app->sidebar_scroll = 0;
    g_app->studio.MarkPreviewDirty();
    g_app->tray_thumb_rev = g_app->studio.preview_rev;
    g_guard_ui.SetGuardTabActive(false);
    ApplyActivePolicy();
    if (hwnd && IsWindow(hwnd)) InvalidateRect(hwnd, nullptr, FALSE);
}

void SwitchToTraySlot(HWND hwnd, uint64_t slot_id) {
    if (!g_app || slot_id == 0 || slot_id == g_app->session_tray.ActiveId()) return;
    CommitActiveEditorToTraySlot();
    if (g_app->session_tray.ActivateSlot(slot_id)) {
        LoadActiveTraySlotToEditor(hwnd);
    }
}

void CloseTraySlot(HWND hwnd, uint64_t slot_id) {
    if (!g_app || slot_id == 0) return;
    if (slot_id == g_app->session_tray.ActiveId()) {
        ClearComparePeek(nullptr);
        InvalidateLfmJob();
        bool profile_written = true;
        CommitPendingLearning(hwnd, &profile_written);
        InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
        InferenceEngine::SecureZeroAndVerify(g_app->studio.preview_bgra);
        g_app->session_tray.CloseSlot(slot_id);
        LoadActiveTraySlotToEditor(hwnd);
        // The image that comes next shows its own banner; a learning that stayed in
        // RAM is said in front of it.
        if (!profile_written) {
            g_app->last_learn_banner = LearningProfileWarning(false, g_app->last_learn_banner);
            g_app->last_banner_is_success = false;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    } else if (g_app->session_tray.CloseSlot(slot_id) && hwnd && IsWindow(hwnd)) {
        InvalidateRect(hwnd, nullptr, FALSE);
    }
}

void WipeAllStudioRam(HWND hwnd) {
    if (!g_app) return;
    ClearComparePeek(nullptr);
    InvalidateLfmJob();
    const bool zv_raw = InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
    InferenceEngine::SecureZeroAndVerify(g_app->studio.preview_bgra);
    std::vector<uint8_t>().swap(g_app->studio.preview_bgra);
    g_app->studio.preview_w = 0;
    g_app->studio.preview_h = 0;
    g_app->session_tray.WipeAll();
    g_app->raw_zeroed = zv_raw;
    g_app->guard_edit_uid = 0;
    g_app->guard_edit_page = 0;
    g_guard_ui.ClearActiveEditorSession();
    g_app->last_tokens.clear();
    g_app->initial_regions.clear();
    g_app->has_uncommitted_learning = false;
    g_app->last_learn_banner.clear();
    g_app->last_banner_is_success = false;
    g_app->img_w = 0;
    g_app->img_h = 0;
    g_app->last_ms = 0.0;
    g_app->last_lfm_ms = 0.0;
    g_app->last_lfm_hits = 0;
    g_app->last_lfm_cands = 0;
    g_app->last_lfm_max_prob = 0.0f;
    g_app->sidebar_scroll = 0;
    g_app->regions.clear();
    g_app->img_from_screen = false;
    ResetStudioDocumentState();
    ApplyActivePolicy();
    ShowAppToast(L"\u2713 RAM vollst\u00E4ndig genullt (0x00 verifiziert)", true, 2200);
    if (hwnd && IsWindow(hwnd)) InvalidateRect(hwnd, nullptr, FALSE);
}

bool NavigateReviewFocus(HWND hwnd, bool backwards) {
    if (!g_app || g_app->raw_zeroed || g_app->raw_bgra.empty()) return false;
    const int cur = privateshot::tray::IsValidReviewIndex(g_app->regions, g_app->studio.focused_review_idx)
        ? g_app->studio.focused_review_idx : -1;
    const int next = privateshot::tray::FindNextReviewIndex(g_app->regions, cur, backwards);
    if (next < 0) {
        g_app->studio.focused_review_idx = -1;
        ShowAppToast(L"Keine offenen Pr\u00FCff\u00E4lle mehr vorhanden", true, 1800);
        if (hwnd && IsWindow(hwnd)) InvalidateRect(hwnd, nullptr, FALSE);
        return false;
    }
    g_app->studio.focused_review_idx = next;
    g_app->studio.selected_ann_idx = -1;
    if (hwnd && IsWindow(hwnd)) {
        RECT rc{};
        GetClientRect(hwnd, &rc);
        LayoutUI(rc.right, rc.bottom);
    }
    v3::CenterCanvasOnReviewRect(g_app->studio, g_app->studio_layout, g_app->regions[static_cast<size_t>(next)]);
    if (hwnd && IsWindow(hwnd)) InvalidateRect(hwnd, nullptr, FALSE);
    return true;
}

bool ResolveFocusedReview(HWND hwnd, const char* new_action) {
    if (!g_app || g_app->raw_zeroed || g_app->raw_bgra.empty()) return false;
    const int idx = g_app->studio.focused_review_idx;
    if (!privateshot::tray::IsValidReviewIndex(g_app->regions, idx)) {
        g_app->studio.focused_review_idx = -1;
        return false;
    }
    PushRegionHistory();
    auto& r = g_app->regions[static_cast<size_t>(idx)];
    r.action = new_action;
    r.user_overridden = true;
    g_app->has_uncommitted_learning = true;
    g_app->last_learn_banner.clear();
    g_app->studio.MarkPreviewDirty();

    const int next = privateshot::tray::FindNextReviewIndex(g_app->regions, idx, false);
    if (next >= 0) {
        g_app->studio.focused_review_idx = next;
        if (hwnd && IsWindow(hwnd)) {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            LayoutUI(rc.right, rc.bottom);
        }
        v3::CenterCanvasOnReviewRect(g_app->studio, g_app->studio_layout, g_app->regions[static_cast<size_t>(next)]);
    } else {
        g_app->studio.focused_review_idx = -1;
        ShowAppToast(L"\u2713 Alle Pr\u00FCff\u00E4lle entschieden", true, 2200);
    }
    if (hwnd && IsWindow(hwnd)) InvalidateRect(hwnd, nullptr, FALSE);
    return true;
}

void ApplyGuardFindingPayload(HWND hwnd, privateshot::guard_ui::OpenInEditorPayload&& payload) {
    if (!g_app) {
        InferenceEngine::SecureZeroAndVerify(payload.bgra);
        return;
    }
    bool profile_written = true;
    CommitPendingLearning(hwnd, &profile_written);
    CommitActiveEditorToTraySlot();
    InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
    g_app->raw_bgra = std::move(payload.bgra);
    g_app->img_w = payload.width;
    g_app->img_h = payload.height;
    g_app->raw_zeroed = false;
    g_app->last_tokens = std::move(payload.tokens);
    g_app->regions = std::move(payload.regions);
    g_app->initial_regions = g_app->regions;
    g_app->guard_edit_uid = payload.finding_uid;
    g_app->guard_edit_page = payload.page_index;
    g_app->sidebar_scroll = 0;
    g_app->img_from_screen = false;
    ResetStudioDocumentState();
    g_app->has_uncommitted_learning = false;
    g_app->last_lfm_ms = 0.0;
    g_app->last_lfm_hits = 0;
    g_app->last_lfm_cands = 0;
    g_app->last_lfm_max_prob = 0.0f;
    InvalidateLfmJob();
    ApplyActivePolicy();
    RegisterNewActiveTraySlot(L"W\u00E4chter");
    g_app->last_learn_banner = LearningProfileWarning(
        profile_written,
        L"Datei-W\u00E4chter: \u201E" + payload.file_name + L"\u201C (" + payload.page_label +
        L") \u2014 Rahmen pr\u00FCfen/anpassen & oben \u201EOriginaldatei geschw\u00E4rzt ersetzen\u201C klicken.");
    g_app->last_banner_is_success = false;
    InvalidateRect(hwnd, nullptr, FALSE);
}

bool HandleWave22EditorKeyDown(HWND hwnd, WPARAM wParam, LPARAM lParam, bool shift_down) {
    if (!g_app) return false;
    if (wParam == VK_TAB) {
        NavigateReviewFocus(hwnd, shift_down);
        return true;
    }
    if (wParam == VK_SPACE) {
        const bool has_img = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0;
        if (has_img && ((lParam & (1LL << 30)) == 0) && !g_app->studio.compare_peek_active) {
            g_app->studio.compare_peek_active = true;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return true;
    }
    if (wParam == VK_DELETE || wParam == VK_BACK) {
        if (g_app->studio.selected_ann_idx >= 0) {
            DeleteSelectedAnnotation(hwnd);
        } else if (privateshot::tray::IsValidReviewIndex(g_app->regions, g_app->studio.focused_review_idx)) {
            ResolveFocusedReview(hwnd, "SAFE");
        }
        return true;
    }
    if (wParam == VK_RETURN) {
        if (g_app->studio.active_tool == v3::StudioTool::Crop && g_app->studio.crop_draft.active) {
            HandleStudioContextCmd(hwnd, v3::SCMD_CROP_APPLY);
            return true;
        }
        if (privateshot::tray::IsValidReviewIndex(g_app->regions, g_app->studio.focused_review_idx)) {
            ResolveFocusedReview(hwnd, "REDACT");
            return true;
        }
        return false;
    }
    if (wParam == VK_ESCAPE) {
        g_app->studio.color_picker_open = false;
        g_app->studio.crop_draft = v3::CropRect{};
        g_app->studio.selected_ann_idx = -1;
        g_app->studio.focused_review_idx = -1;
        g_app->studio.compare_peek_active = false;
        InvalidateRect(hwnd, nullptr, FALSE);
        return true;
    }
    return false;
}

void HandleTrayMouseMove(
    const v3::StudioLayout& lo, float fx, float fy,
    uint64_t& new_slot, uint64_t& new_close, bool& new_wipe
) {
    if (lo.tray_strip_rect.Height <= 0.0f || !ContainsPoint(lo.tray_strip_rect, fx, fy)) return;
    if (ContainsPoint(lo.tray_wipe_all_rect, fx, fy)) {
        new_wipe = true;
        return;
    }
    for (const auto& th : lo.tray_slots) {
        if (ContainsPoint(th.close_rect, fx, fy)) { new_close = th.id; return; }
        if (ContainsPoint(th.card_rect, fx, fy)) { new_slot = th.id; return; }
    }
}

bool HandleTrayLButtonDown(HWND hwnd, const v3::StudioLayout& lo, float fx, float fy) {
    if (lo.tray_strip_rect.Height <= 0.0f || !ContainsPoint(lo.tray_strip_rect, fx, fy)) return false;
    if (ContainsPoint(lo.tray_wipe_all_rect, fx, fy)) {
        WipeAllStudioRam(hwnd);
        return true;
    }
    for (const auto& th : lo.tray_slots) {
        if (ContainsPoint(th.close_rect, fx, fy)) { CloseTraySlot(hwnd, th.id); return true; }
        if (ContainsPoint(th.card_rect, fx, fy)) { SwitchToTraySlot(hwnd, th.id); return true; }
    }
    return true;
}

} // namespace

#endif // PRIVATESHOT_WIN32_SESSION_TRAY_H
