#pragma once

// Wave 22: RAM-bounded Multi-Capture Session-Tray, lossless slot switching,
// GDPR-safe redacted-only thumbnails, explicit RtlSecureZeroMemory eviction,
// and Keyboard-First Rapid Doubt Review navigation helpers.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "studio_ui.h"

namespace privateshot {
namespace tray {

inline constexpr size_t kTrayHardCapBytes = 256ull * 1024ull * 1024ull;     // 256 MiB
inline constexpr uint64_t kTrayLowRamFloorBytes = 512ull * 1024ull * 1024ull; // 512 MiB
inline constexpr int kTrayDefaultMaxSlots = 5;
inline constexpr int kTrayThumbW = 96;
inline constexpr int kTrayThumbH = 44;

struct TrayBudget {
    size_t max_bytes = 0;
    int max_slots = 1;
};

// Computes bounded RAM budget from physical memory available at capture/open time.
// Drops deterministically to 1-slot immediate-zero mode when avail_phys < 512 MiB.
TrayBudget ComputeTrayBudget(
    uint64_t avail_phys_bytes,
    int max_slots = kTrayDefaultMaxSlots,
    size_t hard_cap_bytes = kTrayHardCapBytes
);

// Queries GlobalMemoryStatusEx().ullAvailPhys (returns 0 on API failure).
uint64_t QuerySystemAvailPhysBytes();

// Formats a safe, path-free slot label such as L"14:22 \u2022 Monitor" or L"14:22 \u2022 Datei".
std::wstring MakeDefaultSlotLabel(const std::wstring& kind_tag);

struct SessionSlot {
    uint64_t id = 0;
    std::wstring label;
    std::vector<uint8_t> raw_bgra;
    std::vector<uint8_t> thumb_bgra; // MUST hold already-redacted preview pixels ONLY
    int img_w = 0;
    int img_h = 0;
    int thumb_w = kTrayThumbW;
    int thumb_h = kTrayThumbH;
    int img_screen_x = 0;
    int img_screen_y = 0;
    bool img_from_screen = false;
    std::vector<PS_Token> last_tokens;
    std::vector<PS_Region> regions;
    std::vector<PS_Region> initial_regions;
    std::vector<v3::AnnotationItem> annotations;
    v3::CropRect crop{};
    v3::StudioHistory history;
    v3::EditorView view{};
    int redact_style = 0;
    double last_ms = 0.0;
    std::wstring last_learn_banner;
    bool last_banner_is_success = false;
    bool has_uncommitted_learning = false;
    uint64_t guard_edit_uid = 0;
    int guard_edit_page = 0;
    std::wstring last_saved_path;
    bool exported = false;

    size_t ApproxBytes() const noexcept {
        return raw_bgra.size() + thumb_bgra.size();
    }
};

// Zeroes both raw_bgra and thumb_bgra with RtlSecureZeroMemory, verifies every byte == 0x00,
// clears vector contents/capacity, and resets slot dimensions.
bool SecureZeroSlot(
    SessionSlot& slot,
    const std::function<void(const SessionSlot&)>& pre_release_probe = nullptr
);

// Downscales an ALREADY-REDACTED BGRA buffer (such as RenderFinalStudioExport or
// EnsureStudioPreviewBuffer output) into a letterboxed dark-well thumbnail.
// NEVER pass unredacted raw_bgra here.
bool BuildRedactedThumbnailBGRA(
    const std::vector<uint8_t>& redacted_bgra,
    int src_w,
    int src_h,
    int thumb_w,
    int thumb_h,
    std::vector<uint8_t>& out_thumb
);

// Runs the immutable 3-stage Stage-1..3 export burn on (raw_bgra, regions, annotations, crop),
// downsamples ONLY the burned result into out_thumb, and immediately zeroes the intermediate copy.
bool BuildRedactedSlotThumbnail(
    const std::vector<uint8_t>& raw_bgra,
    int img_w,
    int img_h,
    const std::vector<PS_Region>& regions,
    const std::vector<v3::AnnotationItem>& annotations,
    const v3::CropRect& crop,
    int thumb_w,
    int thumb_h,
    std::vector<uint8_t>& out_thumb
);

class SessionTray {
public:
    SessionTray() = default;
    ~SessionTray();

    SessionTray(const SessionTray&) = delete;
    SessionTray& operator=(const SessionTray&) = delete;

    void SetBudgetOverrideForTest(const TrayBudget* override_budget);
    void SetZeroProbeForTest(std::function<void(const SessionSlot&)> probe);

    TrayBudget CurrentBudget() const;

    // Inserts slot (assigns monotonically increasing id) and makes it active.
    // Evicts oldest exported slot first, then oldest slot, using SecureZeroSlot until
    // slot count & RAM budget fit (or empties all older slots if single slot exceeds budget).
    uint64_t PushOrStash(SessionSlot&& slot);

    int Count() const noexcept { return static_cast<int>(slots_.size()); }
    bool Empty() const noexcept { return slots_.empty(); }
    int ActiveIndex() const noexcept { return active_idx_; }
    uint64_t ActiveId() const noexcept;

    int FindSlotIndex(uint64_t id) const noexcept;
    SessionSlot* ActiveSlot() noexcept;
    const SessionSlot* ActiveSlot() const noexcept;
    SessionSlot* SlotAt(int index) noexcept;
    const SessionSlot* SlotAt(int index) const noexcept;

    bool ActivateSlot(uint64_t id) noexcept;

    // Zeroes and removes the slot with the given id. If it was active, activates an adjacent
    // remaining slot (or sets active_idx_ = -1 when tray becomes empty).
    bool CloseSlot(uint64_t id);

    // Zeroes and clears all slots immediately.
    void WipeAll();

    size_t TotalStoredBytes() const noexcept;
    size_t TotalActiveBytes(size_t extra_checked_out_bytes) const noexcept;

    int EvictedCount() const noexcept { return evicted_count_; }
    int ZeroVerifyFailures() const noexcept { return zero_verify_failures_; }

    // Builds lightweight read-only filmstrip views for ComputeStudioLayout / PaintStudioSessionTray.
    // Pass active_redacts/active_reviews if the active slot's regions are checked out in AppState.
    std::vector<v3::TraySlotView> BuildLayoutViews(
        int active_redacts = -1,
        int active_reviews = -1
    ) const;

private:
    bool EvictOldestCandidate();

    std::vector<SessionSlot> slots_;
    int active_idx_ = -1;
    uint64_t next_id_ = 1;
    bool has_test_budget_ = false;
    TrayBudget test_budget_{};
    std::function<void(const SessionSlot&)> zero_probe_;
    int evicted_count_ = 0;
    int zero_verify_failures_ = 0;
};

// Returns index of the next (or previous) region with action == "REVIEW", wrapping around.
// Returns -1 when no REVIEW region exists.
int FindNextReviewIndex(
    const std::vector<PS_Region>& regions,
    int current_idx,
    bool backwards = false
);

bool IsValidReviewIndex(const std::vector<PS_Region>& regions, int idx);

} // namespace tray
} // namespace privateshot
