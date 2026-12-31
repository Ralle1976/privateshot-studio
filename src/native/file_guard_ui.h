#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "file_guard.h"

namespace privateshot {
namespace guard_ui {

constexpr UINT WM_GUARD_UPDATE = WM_APP + 45;

struct GuardThemePalette {
    uint32_t win_bg = 0;
    uint32_t toolbar_bg = 0;
    uint32_t sidebar_bg = 0;
    uint32_t status_bg = 0;
    uint32_t canvas_well = 0;
    uint32_t canvas_border = 0;
    uint32_t divider = 0;
    uint32_t text_main = 0;
    uint32_t text_sub = 0;
    uint32_t text_muted = 0;
    uint32_t btn_bg = 0;
    uint32_t btn_hover = 0;
    uint32_t btn_disabled = 0;
    uint32_t btn_border = 0;
    uint32_t btn_icon = 0;
    uint32_t primary_bg = 0;
    uint32_t primary_hover = 0;
    uint32_t commit_bg = 0;
    uint32_t commit_hover = 0;
    uint32_t card_bg = 0;
    uint32_t card_hover = 0;
    uint32_t card_border = 0;
    uint32_t banner_bg = 0;
    uint32_t banner_border = 0;
    uint32_t banner_fg = 0;
    uint32_t redact_col = 0;
    uint32_t review_col = 0;
    uint32_t safe_col = 0;
    bool dark_mode = false;
    int cvd_mode = 0;
    bool show_patterns = true;
};

struct OpenInEditorPayload {
    uint64_t finding_uid = 0;
    int page_index = 0;
    privateshot::guard::GuardFileKind kind = privateshot::guard::GuardFileKind::IMAGE;
    std::wstring file_name;
    std::wstring file_path;
    std::wstring page_label;
    std::vector<uint8_t> bgra;
    int width = 0;
    int height = 0;
    std::vector<PS_Token> tokens;
    std::vector<PS_Region> regions;
};

struct DiagPipeUiStatus {
    bool running = false;
    uint64_t handled_requests = 0;
    std::wstring pipe_name;
};

class FileGuardView {
public:
    using OpenEditorFn = std::function<void(OpenInEditorPayload&& payload)>;
    using ToggleDiagPipeFn = std::function<bool(bool enable, std::wstring& out_error)>;
    using QueryDiagPipeStatusFn = std::function<DiagPipeUiStatus()>;

    FileGuardView();
    ~FileGuardView();

    FileGuardView(const FileGuardView&) = delete;
    FileGuardView& operator=(const FileGuardView&) = delete;

    void Initialize(InferenceEngine* eng, HWND main_hwnd, UINT notify_msg, unsigned category_mask, OpenEditorFn open_editor_cb);
    void SetDiagPipeCallbacks(ToggleDiagPipeFn toggle_cb, QueryDiagPipeStatusFn status_cb);
    void Shutdown();
    bool IsInitialized() const { return initialized_; }

    privateshot::guard::FileGuardController* GetController() { return &controller_; }
    const privateshot::guard::FileGuardController* GetController() const { return &controller_; }

    void SetCategoryMask(unsigned category_mask);

    bool IsGuardTabActive() const { return active_tab_is_guard_; }
    void SetGuardTabActive(bool active);
    void ToggleTab();

    // Active editor session linked to a File-Guard finding
    bool HasActiveEditorSession() const { return editor_uid_ != 0; }
    uint64_t ActiveEditorUid() const { return editor_uid_; }
    int ActiveEditorPage() const { return editor_page_; }
    privateshot::guard::GuardFileKind ActiveEditorKind() const { return editor_kind_; }
    const std::wstring& ActiveEditorFileName() const { return editor_file_name_; }
    const std::wstring& ActiveEditorPageLabel() const { return editor_page_label_; }
    void ClearActiveEditorSession();

    // Executes RedactAndReplaceFinding for the currently open editor page (asks copy vs. replace, and mail deletion)
    bool CommitEditorSessionAndReplace(
        HWND hwnd,
        const std::vector<PS_Region>& edited_regions,
        std::wstring& out_saved_path,
        const std::vector<v3::AnnotationItem>* edited_annotations = nullptr,
        const v3::CropRect* edited_crop = nullptr
    );
    // How the last CommitEditorSessionAndReplace ended, for the message in the main window
    bool LastCommitWroteCopy() const { return last_commit_copy_; }
    bool LastCommitDeletedOriginal() const { return last_commit_original_deleted_; }

    // Refresh snapshot from FileGuardController (called on WM_GUARD_UPDATE, timer, or tab switch)
    void RefreshFromController(bool reload_drives = false);

    int GetOpenFindingsCount() const { return cached_open_count_; }
    bool IsScanning() const { return cached_progress_.scanning; }
    bool IsLiveWatching() const { return cached_progress_.live_watching; }
    uint64_t GetFilesChecked() const { return cached_progress_.files_checked; }

    // Renders the 3-column Datei-Wächter workspace inside [0, top_y, cw, bottom_y - top_y]
    void Paint(Gdiplus::Graphics& gr, int cw, int top_y, int bottom_y, float ui_scale, const GuardThemePalette& theme);

    // Mouse & Wheel handlers when Datei-Wächter tab is active (returns true if handled / redraw needed)
    bool OnMouseMove(HWND hwnd, float fx, float fy);
    bool OnMouseLeave(HWND hwnd);
    bool OnLButtonDown(HWND hwnd, float fx, float fy, float ui_scale);
    bool OnLButtonUp(HWND hwnd, float fx, float fy);
    bool OnMouseWheel(HWND hwnd, float fx, float fy, int wheel_delta, float ui_scale);
    bool OnKeyDown(HWND hwnd, WPARAM vk);
    bool IsDraggingScrollbar() const { return dragging_mid_scroll_ || dragging_roots_scroll_; }

private:
    struct DriveBtnHit {
        Gdiplus::RectF rect{};
        std::wstring root_path;
        bool active = false;
    };
    struct RootRemoveHit {
        Gdiplus::RectF row_rect{};
        Gdiplus::RectF remove_rect{};
        std::wstring path;
    };
    struct FindingCardHit {
        Gdiplus::RectF rect{};
        uint64_t uid = 0;
    };

    void EnsureValidSelection();
    void EnsureSelectedCardVisible();
    void LoadPreviewForSelection();
    void WipePreviewRam();
    const privateshot::guard::GuardFinding* FindSelected() const;
    int GetNavPageCount(const privateshot::guard::GuardFinding& f) const;
    std::wstring GetPageLabelFor(const privateshot::guard::GuardFinding& f, int page_idx) const;
    std::wstring BuildPreviewFindingsLine(const privateshot::guard::GuardFinding& f) const;

    void ActionBrowseAndAddFolder(HWND hwnd);
    void ActionEditInScreenshotEditor(HWND hwnd);
    void ActionInstantRedactAndReplace(HWND hwnd);
    void ActionOpenDeleteMenu(HWND hwnd);
    void ActionIgnoreSelected(HWND hwnd);
    void ActionIgnoreAllOpen(HWND hwnd);
    void ActionExcludeSelectedFolder(HWND hwnd);
    // Asks what "redact" shall do with a finding and fills the flags for RedactAndReplaceFinding; false on cancel
    bool ConfirmRedactAction(HWND hwnd, const privateshot::guard::GuardFinding& f, bool from_editor,
                             bool& force_copy, bool& redact_review_regions, bool& delete_original_mail);

    privateshot::guard::FileGuardController controller_;
    InferenceEngine* eng_ = nullptr;
    HWND hwnd_ = nullptr;
    unsigned category_mask_ = PS_CAT_ALL;
    OpenEditorFn open_editor_cb_;
    ToggleDiagPipeFn diag_toggle_cb_;
    QueryDiagPipeStatusFn diag_status_cb_;
    bool initialized_ = false;
    bool active_tab_is_guard_ = false;

    // Editor bridge state
    uint64_t editor_uid_ = 0;
    int editor_page_ = 0;
    privateshot::guard::GuardFileKind editor_kind_ = privateshot::guard::GuardFileKind::IMAGE;
    std::wstring editor_file_name_;
    std::wstring editor_page_label_;

    // Cached controller snapshot
    std::vector<privateshot::guard::GuardDriveInfo> drives_;
    std::vector<std::wstring> watched_roots_;
    std::vector<std::wstring> excluded_folders_;
    privateshot::guard::GuardProgress cached_progress_{};
    std::vector<privateshot::guard::GuardFinding> findings_;
    std::vector<size_t> visible_indices_;
    privateshot::guard::GuardFilterMode filter_mode_ = privateshot::guard::GuardFilterMode::CONTEXT_GDPR;
    privateshot::guard::GuardReplaceMode replace_mode_ = privateshot::guard::GuardReplaceMode::COPY_BESIDE;
    bool last_commit_copy_ = false;
    bool last_commit_original_deleted_ = false;
    int open_context_count_ = 0;
    int open_hard_count_ = 0;
    int open_all_count_ = 0;
    int cached_open_count_ = 0;

    // Selection & scroll state
    float last_ui_scale_ = 1.35f;
    uint64_t selected_uid_ = 0;
    int selected_page_ = 0;
    int roots_scroll_ = 0;
    int roots_content_h_ = 0;
    int roots_max_scroll_ = 0;
    int list_scroll_ = 0;
    int list_content_h_ = 0;
    int mid_max_scroll_ = 0;
    bool dragging_mid_scroll_ = false;
    bool dragging_roots_scroll_ = false;
    float drag_scroll_start_fy_ = 0.0f;
    int drag_scroll_start_val_ = 0;

    // Securely managed downscaled preview cache (raw full-res BGRA is zeroed immediately upon scaling!)
    bool preview_blackout_mode_ = false;
    uint64_t preview_uid_ = 0;
    int preview_page_ = -1;
    privateshot::guard::GuardItemStatus preview_status_ = privateshot::guard::GuardItemStatus::OPEN;
    unsigned preview_mask_ = 0;
    // The engine's judgement the regions of the preview were read under (JudgementGeneration).
    uint64_t preview_judgement_ = 0;
    std::vector<uint8_t> preview_bgra_;
    int preview_w_ = 0;
    int preview_h_ = 0;
    int orig_page_w_ = 0;
    int orig_page_h_ = 0;
    std::vector<PS_Region> preview_regions_;
    std::wstring preview_error_;

    // Status feedback banner inside Datei-Wächter
    std::wstring status_banner_;
    bool status_banner_ok_ = true;

    // Hit-test geometry from last Paint()
    Gdiplus::RectF col_left_{};
    Gdiplus::RectF col_mid_{};
    Gdiplus::RectF col_right_{};
    Gdiplus::RectF roots_list_clip_{};
    Gdiplus::RectF roots_scroll_track_rc_{};
    Gdiplus::RectF roots_scroll_thumb_rc_{};
    Gdiplus::RectF mid_list_clip_{};
    Gdiplus::RectF mid_scroll_track_rc_{};
    Gdiplus::RectF mid_scroll_thumb_rc_{};

    std::vector<DriveBtnHit> hit_drives_;
    Gdiplus::RectF hit_refresh_drives_{};
    Gdiplus::RectF hit_add_folder_{};
    std::vector<RootRemoveHit> hit_roots_;
    std::vector<RootRemoveHit> hit_excluded_remove_;
    Gdiplus::RectF hit_live_toggle_{};
    Gdiplus::RectF hit_scan_start_{};
    Gdiplus::RectF hit_scan_stop_{};
    Gdiplus::RectF hit_diag_toggle_{};
    Gdiplus::RectF hit_filter_modes_[3]{};
    Gdiplus::RectF hit_ignore_all_{};
    Gdiplus::RectF hit_clear_resolved_{};
    std::vector<FindingCardHit> hit_findings_;
    Gdiplus::RectF hit_preview_mode_{};
    Gdiplus::RectF hit_page_prev_{};
    Gdiplus::RectF hit_page_next_{};
    Gdiplus::RectF hit_act_edit_{};
    Gdiplus::RectF hit_act_replace_{};
    Gdiplus::RectF hit_act_delete_{};
    Gdiplus::RectF hit_act_ignore_{};
    Gdiplus::RectF hit_act_exclude_folder_{};

    int hover_zone_ = 0;
    int hover_index_ = -1;
    uint64_t hover_uid_ = 0;
};

} // namespace guard_ui
} // namespace privateshot
