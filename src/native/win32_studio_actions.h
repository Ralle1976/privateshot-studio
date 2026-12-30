// v2 Pro workflow actions: redact styles, undo and redo, the inline text edit,
// deleting and duplicating an annotation, the context commands, clipboard and
// quick save, automatic masking, the quick-save naming dialog, and the app's
// toast (`ShowAppToast`), which `win32_capture.h` shows as well.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_STUDIO_ACTIONS_H
#define PRIVATESHOT_WIN32_STUDIO_ACTIONS_H

namespace {

// =========================================================================
// v2 Pro workflow actions (1-click styles, undo/redo, clipboard, quick save)
// =========================================================================

static const wchar_t* RedactStyleName(int style) {
    switch (style) {
    case 1: return L"Pixelig";
    case 2: return L"Weichzeichnen";
    case 3: return L"Smart-Fill";
    default: return L"Schw\u00E4rzen";
    }
}

void CancelInlineTextEdit(HWND hwnd) {
    if (!g_app) return;
    if (g_app->studio.inline_edit && IsWindow(g_app->studio.inline_edit)) {
        DestroyWindow(g_app->studio.inline_edit);
    }
    g_app->studio.inline_edit = nullptr;
    g_app->studio.editing_ann_idx = -1;
    if (hwnd && IsWindow(hwnd)) {
        SetFocus(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
    }
}

void ResetStudioDocumentState() {
    if (!g_app) return;
    CancelInlineTextEdit(g_app->hwnd);
    g_app->history.Reset();
    g_app->studio.annotations.clear();
    g_app->studio.crop = v3::CropRect{};
    g_app->studio.crop_draft = v3::CropRect{};
    g_app->studio.cropping_drag = false;
    g_app->studio.selected_ann_idx = -1;
    g_app->studio.hover_ann_idx = -1;
    g_app->studio.drawing_ann = false;
    g_app->studio.dragging_ann = false;
    g_app->studio.step_counter = 1;
    g_app->studio.view = v3::EditorView{};
    g_app->studio.layers_scroll = 0;
    g_app->studio.color_picker_open = false;
    g_app->studio.focused_review_idx = -1;
    g_app->studio.compare_peek_active = false;
    g_app->studio.MarkPreviewDirty();
}

void PushRegionHistory() {
    if (!g_app || g_app->raw_zeroed || g_app->raw_bgra.empty()) return;
    v3::StudioSnapshot snap{g_app->regions, g_app->studio.annotations, g_app->studio.crop};
    g_app->history.Record(snap);
}

void ShowAppToast(const std::wstring& text, bool success, int duration_ms) {
    if (!g_app) return;
    v2::ShowToast(g_app->toast, text, success, duration_ms);
    if (g_app->hwnd && IsWindow(g_app->hwnd)) {
        SetTimer(g_app->hwnd, kToastTimerId, static_cast<UINT>(std::max(600, v2::ToastRemainingMs(g_app->toast))), nullptr);
        InvalidateRect(g_app->hwnd, nullptr, FALSE);
    }
}

std::wstring FileNameOnly(const std::wstring& path) {
    const size_t pos = path.find_last_of(L"\\/");
    return (pos == std::wstring::npos) ? path : path.substr(pos + 1);
}

static int g_last_export_w = 0;
static int g_last_export_h = 0;

bool RenderCurrentBurned(std::vector<uint8_t>& out) {
    if (!g_app || g_app->raw_zeroed || g_app->raw_bgra.empty() || g_app->img_w <= 0 || g_app->img_h <= 0) {
        return false;
    }
    int ew = 0, eh = 0;
    if (!v3::RenderFinalStudioExport(
            g_app->raw_bgra, g_app->img_w, g_app->img_h,
            g_app->regions, g_app->studio.annotations, g_app->studio.crop,
            out, ew, eh)) {
        return false;
    }
    g_last_export_w = ew;
    g_last_export_h = eh;
    return true;
}

void SetRedactStyle(HWND hwnd, int style) {
    if (!g_app) return;
    g_app->redact_style = std::max(0, std::min(3, style));
    g_app->studio.active_tool = v3::StudioTool::Redact;
    ShowAppToast(std::wstring(L"Masken-Stil: ") + RedactStyleName(g_app->redact_style) +
                     L" \u2014 Rahmen im Bild ziehen (1/2/3/4)",
                 true, 2200);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void UndoRedoAction(HWND hwnd, bool redo) {
    if (!g_app) return;
    v3::StudioSnapshot cur{g_app->regions, g_app->studio.annotations, g_app->studio.crop};
    const bool changed = redo ? g_app->history.Redo(cur) : g_app->history.Undo(cur);
    if (!changed) {
        ShowAppToast(redo ? L"Nichts zum Wiederholen" : L"Nichts zum R\u00FCckg\u00E4ngigmachen", false, 1600);
        return;
    }
    g_app->regions = std::move(cur.regions);
    g_app->studio.annotations = std::move(cur.annotations);
    g_app->studio.crop = cur.crop;
    g_app->studio.selected_ann_idx = -1;
    if (!privateshot::tray::IsValidReviewIndex(g_app->regions, g_app->studio.focused_review_idx)) {
        g_app->studio.focused_review_idx = -1;
    }
    g_app->studio.step_counter = v3::NextStepBadgeNumber(g_app->studio.annotations);
    g_app->studio.MarkPreviewDirty();
    g_app->has_uncommitted_learning = true;
    g_app->last_learn_banner.clear();
    ShowAppToast(redo ? L"\u21B7 Wiederholt (Strg+Y)" : L"\u21B6 R\u00FCckg\u00E4ngig (Strg+Z)", true, 1600);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void CommitInlineTextEdit(HWND hwnd) {
    if (!g_app || !g_app->studio.inline_edit || !IsWindow(g_app->studio.inline_edit)) return;
    wchar_t buf[512] = {0};
    GetWindowTextW(g_app->studio.inline_edit, buf, 511);
    std::wstring txt(buf);
    while (!txt.empty() && (txt.back() == L'\r' || txt.back() == L'\n' || txt.back() == L' ')) txt.pop_back();
    const int edit_idx = g_app->studio.editing_ann_idx;
    const float ix = g_app->studio.inline_img_x;
    const float iy = g_app->studio.inline_img_y;
    CancelInlineTextEdit(hwnd);
    if (txt.empty()) return;

    PushRegionHistory();
    if (edit_idx >= 0 && edit_idx < static_cast<int>(g_app->studio.annotations.size())) {
        g_app->studio.annotations[static_cast<size_t>(edit_idx)].text = txt;
        g_app->studio.selected_ann_idx = edit_idx;
    } else {
        v3::AnnotationItem item{};
        item.id = g_app->studio.next_ann_id++;
        item.kind = v3::AnnotationKind::Text;
        item.x1 = ix;
        item.y1 = iy;
        item.color_argb = g_app->studio.active_color_argb;
        item.filled = g_app->studio.text_bg_pill;
        item.fill_argb = g_app->studio.text_bg_pill ? 0xE60F172Au : 0x00000000u;
        item.font_size = g_app->studio.font_size;
        item.drop_shadow = g_app->studio.drop_shadow;
        item.text = txt;
        g_app->studio.annotations.push_back(std::move(item));
        g_app->studio.selected_ann_idx = static_cast<int>(g_app->studio.annotations.size()) - 1;
    }
    g_app->studio.MarkPreviewDirty();
    if (hwnd && IsWindow(hwnd)) InvalidateRect(hwnd, nullptr, FALSE);
}

static WNDPROC g_orig_inline_edit_proc = nullptr;
LRESULT CALLBACK InlineEditSubclassProc(HWND ed, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_KEYDOWN) {
        HWND parent = GetParent(ed);
        if (wParam == VK_RETURN) {
            CommitInlineTextEdit(parent);
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            CancelInlineTextEdit(parent);
            return 0;
        }
    }
    return CallWindowProcW(g_orig_inline_edit_proc, ed, msg, wParam, lParam);
}

void BeginInlineTextEdit(HWND hwnd, float img_x, float img_y, int existing_idx = -1, const std::wstring& initial = L"") {
    if (!g_app || !hwnd || !IsWindow(hwnd)) return;
    CancelInlineTextEdit(hwnd);
    const float sc = g_app->studio_layout.canvas_scale;
    const int wx = static_cast<int>(std::round(g_app->studio_layout.canvas_ox + img_x * sc));
    const int wy = static_cast<int>(std::round(g_app->studio_layout.canvas_oy + img_y * sc));
    const int ew = 220;
    const int eh = std::max(28, static_cast<int>(std::round(g_app->studio.font_size * sc * 1.45f)));
    HWND ed = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"EDIT", initial.c_str(),
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        wx, wy, ew, eh, hwnd, nullptr, GetModuleHandleW(nullptr), nullptr
    );
    if (!ed) return;
    HFONT hf = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    if (hf) SendMessageW(ed, WM_SETFONT, reinterpret_cast<WPARAM>(hf), TRUE);
    g_orig_inline_edit_proc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(ed, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(InlineEditSubclassProc)));
    g_app->studio.inline_edit = ed;
    g_app->studio.editing_ann_idx = existing_idx;
    g_app->studio.inline_img_x = img_x;
    g_app->studio.inline_img_y = img_y;
    SendMessageW(ed, EM_SETSEL, 0, -1);
    SetFocus(ed);
}

void DeleteSelectedAnnotation(HWND hwnd) {
    if (!g_app) return;
    int idx = g_app->studio.selected_ann_idx;
    if (idx < 0 || idx >= static_cast<int>(g_app->studio.annotations.size())) return;
    PushRegionHistory();
    g_app->studio.annotations.erase(g_app->studio.annotations.begin() + idx);
    g_app->studio.selected_ann_idx = -1;
    if (!privateshot::tray::IsValidReviewIndex(g_app->regions, g_app->studio.focused_review_idx)) {
        g_app->studio.focused_review_idx = -1;
    }
    g_app->studio.step_counter = v3::NextStepBadgeNumber(g_app->studio.annotations);
    g_app->studio.MarkPreviewDirty();
    ShowAppToast(L"Annotation gel\u00F6scht (Strg+Z = R\u00FCckg\u00E4ngig)", true, 1800);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void DuplicateSelectedAnnotation(HWND hwnd) {
    if (!g_app) return;
    int idx = g_app->studio.selected_ann_idx;
    if (idx < 0 || idx >= static_cast<int>(g_app->studio.annotations.size())) return;
    PushRegionHistory();
    v3::AnnotationItem copy = g_app->studio.annotations[static_cast<size_t>(idx)];
    copy.id = g_app->studio.next_ann_id++;
    if (copy.kind == v3::AnnotationKind::StepBadge) {
        copy.step_number = g_app->studio.step_counter++;
    }
    v3::MoveAnnotation(copy, 18.0f, 18.0f);
    g_app->studio.annotations.push_back(std::move(copy));
    g_app->studio.selected_ann_idx = static_cast<int>(g_app->studio.annotations.size()) - 1;
    g_app->studio.MarkPreviewDirty();
    ShowAppToast(L"Annotation dupliziert (Strg+D)", true, 1600);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void HandleStudioContextCmd(HWND hwnd, int cmd) {
    if (!g_app || cmd == v3::SCMD_NONE) return;
    auto& st = g_app->studio;
    switch (cmd) {
    case v3::SCMD_COLOR_PICKER_TOGGLE:
        st.color_picker_open = !st.color_picker_open;
        if (st.color_picker_open) st.SyncHsvFromColor();
        break;
    case v3::SCMD_QUICK_PIPETTE:
        st.active_tool = v3::StudioTool::Eyedropper;
        st.color_picker_open = false;
        break;
    case v3::SCMD_COPY_HEX: {
        const uint32_t col = st.has_hovered_pixel && st.active_tool == v3::StudioTool::Eyedropper
            ? st.hovered_pixel_argb : st.active_color_argb;
        const std::string hx = v3::FormatHexRgb(col);
        const std::wstring hxw(hx.begin(), hx.end());
        if (v3::CopyTextToClipboardW(hwnd, hxw)) {
            ShowAppToast(L"\u2713 Farbcode kopiert: " + hxw, true, 2000);
        }
        break;
    }
    case v3::SCMD_SIDEBAR_TOGGLE:
        st.sidebar_collapsed = !st.sidebar_collapsed;
        break;
    case v3::SCMD_ZOOM_RESET:
        st.view = v3::EditorView{};
        break;
    case v3::SCMD_REDACT_BLACKOUT: SetRedactStyle(hwnd, 0); return;
    case v3::SCMD_REDACT_PIXELATE: SetRedactStyle(hwnd, 1); return;
    case v3::SCMD_REDACT_BLUR: SetRedactStyle(hwnd, 2); return;
    case v3::SCMD_REDACT_SMARTFILL: SetRedactStyle(hwnd, 3); return;
    case v3::SCMD_SMARTFILL_AUTO: st.smartfill_use_pipette = false; break;
    case v3::SCMD_SMARTFILL_PIPETTE: st.smartfill_use_pipette = true; break;
    case v3::SCMD_ARROW_STRAIGHT: st.arrow_style = v3::ArrowStyle::Straight; break;
    case v3::SCMD_ARROW_CURVED: st.arrow_style = v3::ArrowStyle::Curved; break;
    case v3::SCMD_ARROW_DOUBLE: st.arrow_style = v3::ArrowStyle::DoubleHead; break;
    case v3::SCMD_ARROW_LINE: st.arrow_style = v3::ArrowStyle::Line; break;
    case v3::SCMD_ARROW_CALLOUT: st.arrow_style = v3::ArrowStyle::Callout; break;
    case v3::SCMD_TOGGLE_SHADOW: st.drop_shadow = !st.drop_shadow; break;
    case v3::SCMD_SHAPE_RECT: st.shape_style = v3::ShapeStyle::Rect; break;
    case v3::SCMD_SHAPE_ROUNDED: st.shape_style = v3::ShapeStyle::RoundedRect; break;
    case v3::SCMD_SHAPE_ELLIPSE: st.shape_style = v3::ShapeStyle::Ellipse; break;
    case v3::SCMD_SHAPE_SPOTLIGHT: st.shape_style = v3::ShapeStyle::Spotlight; break;
    case v3::SCMD_TOGGLE_FILLED: st.shape_filled = !st.shape_filled; break;
    case v3::SCMD_STROKE_2: st.stroke_width = 2.0f; break;
    case v3::SCMD_STROKE_4: st.stroke_width = 4.0f; break;
    case v3::SCMD_STROKE_6:
        if (st.active_tool == v3::StudioTool::Highlighter) st.highlighter_width = 8.0f;
        else st.stroke_width = 6.0f;
        break;
    case v3::SCMD_STROKE_10:
        if (st.active_tool == v3::StudioTool::Highlighter) st.highlighter_width = 14.0f;
        else st.stroke_width = 10.0f;
        break;
    case v3::SCMD_STROKE_16: st.highlighter_width = 20.0f; break;
    case v3::SCMD_OPACITY_40:
        if (st.active_tool == v3::StudioTool::Highlighter) st.highlighter_opacity = 102;
        else if (st.active_tool == v3::StudioTool::Fill) st.fill_opacity = 102;
        else st.pen_opacity = 102;
        break;
    case v3::SCMD_OPACITY_75:
        if (st.active_tool == v3::StudioTool::Highlighter) st.highlighter_opacity = 191;
        else if (st.active_tool == v3::StudioTool::Fill) st.fill_opacity = 191;
        else st.pen_opacity = 191;
        break;
    case v3::SCMD_OPACITY_100:
        if (st.active_tool == v3::StudioTool::Highlighter) st.highlighter_opacity = 255;
        else if (st.active_tool == v3::StudioTool::Fill) st.fill_opacity = 255;
        else st.pen_opacity = 255;
        break;
    case v3::SCMD_FONT_16: st.font_size = 16; break;
    case v3::SCMD_FONT_22: st.font_size = 22; break;
    case v3::SCMD_FONT_30: st.font_size = 30; break;
    case v3::SCMD_TOGGLE_TEXT_PILL: st.text_bg_pill = !st.text_bg_pill; break;
    case v3::SCMD_STEP_RESET:
        st.step_counter = 1;
        ShowAppToast(L"Schritt-Z\u00E4hler auf \u2460 zur\u00FCckgesetzt", true, 1600);
        break;
    case v3::SCMD_FILL_FLOOD: st.fill_box_mode = false; break;
    case v3::SCMD_FILL_BOX: st.fill_box_mode = true; break;
    case v3::SCMD_TOL_8: st.fill_tolerance = 8; break;
    case v3::SCMD_TOL_20: st.fill_tolerance = 20; break;
    case v3::SCMD_TOL_36: st.fill_tolerance = 36; break;
    case v3::SCMD_TOL_54: st.fill_tolerance = 54; break;
    case v3::SCMD_CROP_APPLY: {
        v3::CropRect clamped{};
        if (v3::ValidateCropRect(st.crop_draft, g_app->img_w, g_app->img_h, clamped)) {
            PushRegionHistory();
            st.crop = clamped;
            st.crop_draft = v3::CropRect{};
            st.MarkPreviewDirty();
            ShowAppToast(L"\u2713 Zuschneiden aktiv: " + std::to_wstring(clamped.w) + L"\u00D7" + std::to_wstring(clamped.h) + L" px", true, 2400);
        }
        break;
    }
    case v3::SCMD_CROP_RESET:
        if (st.crop.active || st.crop_draft.active) {
            PushRegionHistory();
            st.crop = v3::CropRect{};
            st.crop_draft = v3::CropRect{};
            st.MarkPreviewDirty();
            ShowAppToast(L"Zuschneiden zur\u00FCckgesetzt", true, 1800);
        }
        break;
    case v3::SCMD_SEL_DUPLICATE: DuplicateSelectedAnnotation(hwnd); return;
    case v3::SCMD_SEL_DELETE: DeleteSelectedAnnotation(hwnd); return;
    case v3::SCMD_FILTER_ALL: st.layer_filter = 0; st.layers_scroll = 0; break;
    case v3::SCMD_FILTER_MASKS: st.layer_filter = 1; st.layers_scroll = 0; break;
    case v3::SCMD_FILTER_VECTORS: st.layer_filter = 2; st.layers_scroll = 0; break;
    default: break;
    }
    InvalidateRect(hwnd, nullptr, FALSE);
}

void CopyRedactedToClipboard(HWND hwnd) {
    if (!g_app) return;
    ClearComparePeek(hwnd);
    ExportDoubts doubts = ExportDoubts::None;
    if (!ResolveExportDoubts(hwnd, L"kopieren", doubts)) {
        ShowAppToast(L"Kopieren abgebrochen \u2014 Zweifelsf\u00E4lle sind noch offen", false);
        return;
    }
    std::vector<uint8_t> burned;
    if (!RenderCurrentBurned(burned)) {
        ShowAppToast(L"Kein Bild zum Kopieren vorhanden", false);
        return;
    }
    std::wstring err;
    const bool ok = v2::CopyBgraToClipboard(hwnd, burned, g_last_export_w, g_last_export_h, err);
    InferenceEngine::SecureZeroAndVerify(burned);
    if (ok) {
        if (auto* s = g_app->session_tray.ActiveSlot()) s->exported = true;
        ShowAppToast(L"\u2713 In Zwischenablage kopiert \u2014 " + ExportPrivacyClaim(doubts) + L" (F10)",
                     doubts != ExportDoubts::Kept);
    } else {
        ShowAppToast(L"Kopieren fehlgeschlagen: " + err, false, 4200);
    }
}

void QuickSaveAction(HWND hwnd) {
    if (!g_app) return;
    ClearComparePeek(hwnd);
    if (g_app->raw_zeroed || g_app->raw_bgra.empty() || g_app->img_w <= 0 || g_app->img_h <= 0) {
        ShowAppToast(L"Kein Bild zum Speichern vorhanden", false);
        return;
    }
    ExportDoubts doubts = ExportDoubts::None;
    if (!ResolveExportDoubts(hwnd, L"speichern", doubts)) {
        ShowAppToast(L"Schnellspeichern abgebrochen \u2014 Zweifelsf\u00E4lle sind noch offen", false);
        return;
    }
    std::vector<uint8_t> burned;
    if (!RenderCurrentBurned(burned)) {
        ShowAppToast(L"Schnellspeichern fehlgeschlagen (Render)", false, 4000);
        return;
    }
    SYSTEMTIME st{};
    GetLocalTime(&st);
    const v2::PatternTime pt{st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond};
    const std::wstring stem_pattern = v2::ExpandNamingPattern(g_app->quick_save_pattern, pt, 1);
    const std::wstring dir = v2::QuickSaveDirectory();
    const std::wstring path = v2::MakeUniquePngPath(dir, stem_pattern);
    // Write to a private temp name and rename: MoveFileW fails instead of
    // replacing a file that appeared after the unique-name check.
    const std::wstring temp_path = path.empty()
        ? std::wstring()
        : (path + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp");
    bool ok = false;
    if (!temp_path.empty() && v2::SaveBgraToPng(burned, g_last_export_w, g_last_export_h, temp_path)) {
        ok = MoveFileW(temp_path.c_str(), path.c_str()) != FALSE;
        if (!ok) DeleteFileW(temp_path.c_str());
    }
    InferenceEngine::SecureZeroAndVerify(burned);
    if (!ok) {
        ShowAppToast(L"Schnellspeichern fehlgeschlagen: " + dir, false, 4200);
        return;
    }
    // Same learn-on-commit as the dialog save, but the editor keeps the image
    // (the Pro workflow stays non-destructive until RAM is wiped).
    bool profile_written = true;
    if (HasPendingUserLearningEdits()) {
        int nrx = 0;
        bool upd = false;
        // The result says whether the profile took the step: a learning that stayed in
        // RAM must not look like one that was stored.
        profile_written = g_app->engine.CommitUserLearningAndSave(
            g_app->initial_regions, g_app->regions, g_app->last_tokens, nrx, upd);
        g_app->initial_regions = g_app->regions;
        g_app->has_uncommitted_learning = false;
    }
    g_app->last_saved_path = path;
    if (auto* s = g_app->session_tray.ActiveSlot()) s->exported = true;
    ShowAppToast(L"\u2713 Gespeichert: " + FileNameOnly(path) + L" \u2014 " + ExportPrivacyClaim(doubts) + L" (F11)",
                 doubts != ExportDoubts::Kept);
    if (!profile_written) {
        // The file is saved; the corrections are not. The banner says that, the toast
        // stays what it is about: the file.
        g_app->last_learn_banner = ui::Str(ui::UiKey::LearningNotWrittenPlain);
        g_app->last_banner_is_success = false;
        InvalidateRect(hwnd, nullptr, FALSE);
    }
}

void AutoMaskSensitiveZones(HWND hwnd) {
    if (!g_app) return;
    if (g_app->raw_zeroed || g_app->raw_bgra.empty() || g_app->img_w <= 0 || g_app->img_h <= 0) {
        ShowAppToast(L"Kein Bild f\u00FCr die Auto-Maske vorhanden", false);
        return;
    }
    PushRegionHistory();
    v2::Rect taskbar_img{};
    bool has_taskbar = false;
    if (g_app->img_from_screen) {
        APPBARDATA abd{};
        abd.cbSize = sizeof(abd);
        if (SHAppBarMessage(ABM_GETTASKBARPOS, &abd)) {
            taskbar_img.x = static_cast<int>(abd.rc.left) - g_app->img_screen_x;
            taskbar_img.y = static_cast<int>(abd.rc.top) - g_app->img_screen_y;
            taskbar_img.w = static_cast<int>(abd.rc.right - abd.rc.left);
            taskbar_img.h = static_cast<int>(abd.rc.bottom - abd.rc.top);
            has_taskbar = true;
        }
    }
    const auto zones = v2::DetectAutoMaskZones(
        g_app->last_tokens,
        g_app->img_w,
        g_app->img_h,
        has_taskbar ? &taskbar_img : nullptr
    );
    int max_id = -1;
    for (const auto& r : g_app->regions) max_id = std::max(max_id, r.id);
    int added = 0;
    for (const auto& zone : zones) {
        bool covered = false;
        for (const auto& r : g_app->regions) {
            if (r.action != "REDACT") continue;
            const int ix = std::min(zone.rect.right(), r.x + r.w) - std::max(zone.rect.x, r.x);
            const int iy = std::min(zone.rect.bottom(), r.y + r.h) - std::max(zone.rect.y, r.y);
            if (ix > 0 && iy > 0 && static_cast<long long>(ix) * iy * 10 >= static_cast<long long>(zone.rect.w) * zone.rect.h * 9) {
                covered = true;
                break;
            }
        }
        if (covered) continue;
        PS_Region nr{};
        nr.id = ++max_id;
        nr.x = zone.rect.x;
        nr.y = zone.rect.y;
        nr.w = zone.rect.w;
        nr.h = zone.rect.h;
        nr.text = "<Auto-Maske>";
        nr.data_type = "MANUAL_REDACTION";
        nr.confidence = 1.0f;
        nr.action = "REDACT";
        nr.user_overridden = true;
        nr.redaction_style = "BLACKOUT";
        nr.reason = "Auto-Maske (Taskleiste/Adresszeile), lokal erkannt";
        g_app->regions.push_back(nr);
        ++added;
    }
    if (added > 0) {
        g_app->studio.MarkPreviewDirty();
        g_app->has_uncommitted_learning = true;
        g_app->last_learn_banner.clear();
        ShowAppToast(L"\u2713 Auto-Maske: " + std::to_wstring(added) +
                         L" Zone(n) geschw\u00E4rzt \u2014 R\u00FCckg\u00E4ngig: Strg+Z",
                     true, 3400);
    } else {
        ShowAppToast(L"Auto-Maske: keine weiteren typischen Zonen erkannt", false, 2600);
    }
    InvalidateRect(hwnd, nullptr, FALSE);
}

// -------------------------------------------------------------------------
// Quick-save naming scheme dialog (right-click the Schnellspeichern button)
// -------------------------------------------------------------------------

struct QuickNameDlgState {
    bool done = false;
    bool accepted = false;
    std::wstring pattern;
};

constexpr int kQuickNameEditId = 9001;

LRESULT CALLBACK QuickNameDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<QuickNameDlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        if (st != nullptr || lParam == 0) return -1;
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        st = reinterpret_cast<QuickNameDlgState*>(cs->lpCreateParams);
        if (!st) return -1;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        HINSTANCE hi = GetModuleHandleW(nullptr);
        HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
        auto child = [&](const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id) {
            HWND c = CreateWindowExW(
                (wcscmp(cls, L"EDIT") == 0) ? WS_EX_CLIENTEDGE : 0,
                cls, text, WS_CHILD | WS_VISIBLE | style,
                x, y, w, h, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hi, nullptr
            );
            if (c && font) SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
            return c;
        };
        child(L"STATIC", L"Namensschema f\u00FCr Schnellspeichern (F11):", SS_LEFT, 18, 14, 464, 20, 0);
        HWND edit = child(L"EDIT", st->pattern.c_str(), ES_AUTOHSCROLL | WS_TABSTOP, 18, 38, 464, 26, kQuickNameEditId);
        child(L"STATIC",
              L"%Y Jahr \u2022 %m Monat \u2022 %d Tag \u2022 %H:%M:%S Zeit \u2022 %n Nummer. Leerzeichen werden zu _.",
              SS_LEFT, 18, 70, 464, 34, 0);
        child(L"BUTTON", L"Speichern", BS_DEFPUSHBUTTON | WS_TABSTOP, 246, 112, 112, 30, IDOK);
        child(L"BUTTON", L"Abbrechen", BS_PUSHBUTTON | WS_TABSTOP, 370, 112, 112, 30, IDCANCEL);
        if (edit) SetFocus(edit);
        return 0;
    }
    case WM_COMMAND: {
        if (!st) return 0;
        if (LOWORD(wParam) == IDOK) {
            wchar_t buf[256] = {0};
            GetDlgItemTextW(hwnd, kQuickNameEditId, buf, 256);
            std::wstring pattern = buf;
            for (wchar_t& c : pattern) {
                if (c == L' ' || c == L'\t') c = L'_';
            }
            st->pattern = v2::SanitizeFileStem(pattern);
            st->accepted = true;
            st->done = true;
            return 0;
        }
        if (LOWORD(wParam) == IDCANCEL) {
            st->done = true;
            return 0;
        }
        return 0;
    }
    case WM_CLOSE:
        if (st) st->done = true;
        return 0;
    case WM_DESTROY:
        if (st) st->done = true;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void RunQuickNameDialog(HWND owner_hwnd) {
    if (!g_app) return;
    static bool reg = false;
    if (!reg) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = QuickNameDlgProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"PrivateShotQuickName";
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        RegisterClassW(&wc);
        reg = true;
    }
    QuickNameDlgState st;
    st.pattern = g_app->quick_save_pattern;
    RECT orc{};
    GetWindowRect(owner_hwnd, &orc);
    const int dlg_w = 520, dlg_h = 196;
    const int x = orc.left + (orc.right - orc.left - dlg_w) / 2;
    const int y = orc.top + (orc.bottom - orc.top - dlg_h) / 2;
    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
        L"PrivateShotQuickName",
        L"Namensschema \u2014 Schnellspeichern",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        x, y, dlg_w, dlg_h,
        owner_hwnd, nullptr, GetModuleHandleW(nullptr), &st
    );
    if (!dlg) return;
    EnableWindow(owner_hwnd, FALSE);
    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(owner_hwnd, TRUE);
    SetForegroundWindow(owner_hwnd);
    if (IsWindow(dlg)) DestroyWindow(dlg);
    if (st.accepted && !st.pattern.empty()) {
        g_app->quick_save_pattern = st.pattern;
        SaveUiPreferences();
        ShowAppToast(L"\u2713 Namensschema gespeichert: " + st.pattern, true, 2600);
    }
}

} // namespace

#endif // PRIVATESHOT_WIN32_STUDIO_ACTIONS_H
