#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>
#include "privateshot_inference.h"
#include "annotation_ops.h"

namespace privateshot {
namespace guard {

enum class GuardFileKind { IMAGE = 0, PDF = 1, MSG = 2, EML = 3 };
enum class GuardItemStatus { OPEN = 0, REDACTED_REPLACED = 1, IGNORED = 2, DELETED = 3, ERROR_STATE = 4, COPY_CREATED = 5 };

// What "redact" writes: by default a redacted copy beside the original; replacing the original is opt-in
enum class GuardReplaceMode { COPY_BESIDE = 0, REPLACE_ORIGINAL = 1 };

enum class GuardFilterMode {
    CONTEXT_GDPR = 0,
    HARD_PII_ONLY = 1,
    ALL_FINDINGS = 2
};

struct GuardDriveInfo {
    std::wstring root_path;
    std::wstring label;
    bool is_fixed = true;
};

struct GuardPageHit {
    int page_index = 0;
    std::wstring page_label;
    int width = 0;
    int height = 0;
    int redact_count = 0;
    int review_count = 0;
    std::vector<PS_Region> regions;
};

struct GuardFinding {
    uint64_t uid = 0;
    std::wstring file_path;
    std::wstring file_name;
    GuardFileKind kind = GuardFileKind::IMAGE;
    GuardItemStatus status = GuardItemStatus::OPEN;
    uint64_t file_size = 0;
    FILETIME ft_create{};
    FILETIME ft_write{};
    // FNV-1a over the file bytes at scan time; a redaction is refused when the file no longer matches (0 = unknown)
    uint64_t content_fp = 0;
    // Pages or attachments beyond the scan limits: they were never checked and must not be destroyed with the original
    int pages_not_checked = 0;
    // false when content exists that a redacted export cannot carry over (unsupported attachments, unreadable pages)
    bool export_complete = true;
    // The pages of the file: the pages of a PDF; the text pages and attachments of a mail; the pictures
    // of an image - one for a photo, one per picture of a multi-page TIFF or an animated GIF
    int total_pages = 1;
    int total_redact = 0;
    int total_review = 0;
    std::wstring summary;
    std::vector<GuardPageHit> pages;
    bool from_live_watch = false;
    bool has_hard_pii = false;
    bool has_doc_keywords = false;
    bool has_whole_file_context = false;
    int name_count = 0;
    int hard_pii_count = 0;
    std::wstring result_path; // redacted copy written for this finding (status COPY_CREATED)
};

struct GuardProgress {
    bool scanning = false;
    bool live_watching = false;
    uint64_t files_checked = 0;
    uint64_t files_flagged = 0;
    std::wstring current_path;
};

class FileGuardController {
public:
    FileGuardController();
    ~FileGuardController();

    void Initialize(InferenceEngine* eng, HWND notify_hwnd, UINT notify_msg, unsigned category_mask);
    void SetCategoryMask(unsigned category_mask);
    void Shutdown();

    static std::vector<GuardDriveInfo> ListAvailableDrives();

    std::vector<std::wstring> GetWatchedRoots() const;
    void AddWatchedRoot(const std::wstring& path);
    void RemoveWatchedRoot(const std::wstring& path);
    void ClearWatchedRoots();

    GuardFilterMode GetFilterMode() const;
    void SetFilterMode(GuardFilterMode mode);
    static bool MatchesFilterMode(const GuardFinding& f, GuardFilterMode mode);

    GuardReplaceMode GetReplaceMode() const;
    void SetReplaceMode(GuardReplaceMode mode);

    std::vector<std::wstring> GetExcludedFolders() const;
    bool AddExcludedFolder(const std::wstring& folder_path);
    void RemoveExcludedFolder(const std::wstring& folder_path);
    void ClearExcludedFolders();

    bool IsLiveWatchEnabled() const;
    void SetLiveWatchEnabled(bool enabled);

    void StartScanAllRoots();
    void StartScanSingleFolder(const std::wstring& folder_path);
    void StopScan();

    GuardProgress GetProgress() const;
    std::vector<GuardFinding> GetFindingsSnapshot() const;

    bool LoadFindingPageForEditor(
        uint64_t finding_uid,
        int page_index,
        std::vector<uint8_t>& out_bgra,
        int& out_w,
        int& out_h,
        std::vector<PS_Token>& out_tokens,
        std::vector<PS_Region>& out_regions,
        std::wstring& out_error
    );

    // Writes the redacted result: a copy beside the original, or the original itself in replace mode. Refused when the
    // file changed since the scan, and whenever pages or attachments were left unchecked but the original should go.
    // An image with several pictures leaves as a PDF copy with a page for each, never in place of the original.
    bool RedactAndReplaceFinding(
        uint64_t finding_uid,
        int edited_page_index,
        const std::vector<PS_Region>* edited_regions,
        bool delete_original_mail,
        std::wstring& out_result_path,
        std::wstring& out_error,
        bool force_copy = false,            // always write a copy, even in replace mode
        bool redact_review_regions = false, // redact undecided (yellow) boxes instead of leaving them readable
        const std::vector<v3::AnnotationItem>* edited_annotations = nullptr,
        const v3::CropRect* edited_crop = nullptr
    );

    bool DeleteFinding(uint64_t finding_uid, bool secure_zero_wipe, std::wstring& out_error);
    void IgnoreFinding(uint64_t finding_uid);
    void IgnoreFindingsMatchingFilter(GuardFilterMode mode);
    void ClearResolvedFindings();

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

int RunFileGuardSelfTest();

} // namespace guard
} // namespace privateshot
