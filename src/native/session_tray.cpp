#include "session_tray.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace privateshot {
namespace tray {

TrayBudget ComputeTrayBudget(uint64_t avail_phys_bytes, int max_slots, size_t hard_cap_bytes) {
    if (avail_phys_bytes < kTrayLowRamFloorBytes || max_slots <= 1 || hard_cap_bytes == 0) {
        return TrayBudget{ 0, 1 };
    }
    const uint64_t phys_share = (avail_phys_bytes / 100ull) * 15ull;
    const uint64_t capped = std::min<uint64_t>(static_cast<uint64_t>(hard_cap_bytes), phys_share);
    return TrayBudget{ static_cast<size_t>(capped), std::max(1, max_slots) };
}

uint64_t QuerySystemAvailPhysBytes() {
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (!GlobalMemoryStatusEx(&ms)) return 0ull;
    return static_cast<uint64_t>(ms.ullAvailPhys);
}

std::wstring MakeDefaultSlotLabel(const std::wstring& kind_tag) {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t buf[64]{};
    const wchar_t* tag = kind_tag.empty() ? L"Aufnahme" : kind_tag.c_str();
    swprintf_s(buf, L"%02u:%02u \u2022 %ls", st.wHour, st.wMinute, tag);
    return std::wstring(buf);
}

bool SecureZeroSlot(
    SessionSlot& slot,
    const std::function<void(const SessionSlot&)>& pre_release_probe
) {
    const bool z_raw = InferenceEngine::SecureZeroAndVerify(slot.raw_bgra);
    const bool z_thm = InferenceEngine::SecureZeroAndVerify(slot.thumb_bgra);
    if (pre_release_probe) {
        pre_release_probe(slot);
    }
    std::vector<uint8_t>().swap(slot.raw_bgra);
    std::vector<uint8_t>().swap(slot.thumb_bgra);
    slot.last_tokens.clear();
    slot.regions.clear();
    slot.initial_regions.clear();
    slot.annotations.clear();
    slot.history.Reset();
    slot.last_learn_banner.clear();
    slot.last_saved_path.clear();
    slot.img_w = 0;
    slot.img_h = 0;
    slot.guard_edit_uid = 0;
    slot.guard_edit_page = 0;
    slot.exported = false;
    return z_raw && z_thm;
}

bool BuildRedactedThumbnailBGRA(
    const std::vector<uint8_t>& redacted_bgra,
    int src_w,
    int src_h,
    int thumb_w,
    int thumb_h,
    std::vector<uint8_t>& out_thumb
) {
    out_thumb.clear();
    if (src_w <= 0 || src_h <= 0 || thumb_w <= 0 || thumb_h <= 0) return false;
    const size_t expected = static_cast<size_t>(src_w) * static_cast<size_t>(src_h) * 4ull;
    if (redacted_bgra.size() < expected) return false;

    out_thumb.assign(static_cast<size_t>(thumb_w) * static_cast<size_t>(thumb_h) * 4ull, 0);
    // Dark slate background well matching canvas_well (#0E1014 -> BGRA 0x14, 0x10, 0x0E, 0xFF)
    for (size_t p = 0; p < out_thumb.size(); p += 4) {
        out_thumb[p + 0] = 20;
        out_thumb[p + 1] = 16;
        out_thumb[p + 2] = 14;
        out_thumb[p + 3] = 255;
    }

    const double sx_ratio = static_cast<double>(thumb_w) / static_cast<double>(src_w);
    const double sy_ratio = static_cast<double>(thumb_h) / static_cast<double>(src_h);
    const double scale = std::min(sx_ratio, sy_ratio);
    const int draw_w = std::max(1, static_cast<int>(std::lround(static_cast<double>(src_w) * scale)));
    const int draw_h = std::max(1, static_cast<int>(std::lround(static_cast<double>(src_h) * scale)));
    const int off_x = std::max(0, (thumb_w - draw_w) / 2);
    const int off_y = std::max(0, (thumb_h - draw_h) / 2);

    // Sample pixel centers inside each destination cell so masked areas keep solid mask tone
    // without averaging clean edge pixels across box boundaries.
    for (int dy = 0; dy < draw_h; ++dy) {
        const int ty = off_y + dy;
        if (ty >= thumb_h) break;
        const int sy = std::min(src_h - 1, std::max(0, ((dy * 2 + 1) * src_h) / (draw_h * 2)));
        const uint8_t* src_row = redacted_bgra.data() + static_cast<size_t>(sy) * static_cast<size_t>(src_w) * 4ull;
        uint8_t* dst_row = out_thumb.data() + static_cast<size_t>(ty) * static_cast<size_t>(thumb_w) * 4ull;
        for (int dx = 0; dx < draw_w; ++dx) {
            const int tx = off_x + dx;
            if (tx >= thumb_w) break;
            const int sx = std::min(src_w - 1, std::max(0, ((dx * 2 + 1) * src_w) / (draw_w * 2)));
            const size_t si = static_cast<size_t>(sx) * 4ull;
            const size_t di = static_cast<size_t>(tx) * 4ull;
            dst_row[di + 0] = src_row[si + 0];
            dst_row[di + 1] = src_row[si + 1];
            dst_row[di + 2] = src_row[si + 2];
            dst_row[di + 3] = 255;
        }
    }
    return true;
}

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
) {
    out_thumb.clear();
    if (raw_bgra.empty() || img_w <= 0 || img_h <= 0) return false;
    std::vector<uint8_t> burned;
    int bw = 0;
    int bh = 0;
    if (!v3::RenderFinalStudioExport(raw_bgra, img_w, img_h, regions, annotations, crop, burned, bw, bh)) {
        InferenceEngine::SecureZeroAndVerify(burned);
        return false;
    }
    const bool ok = BuildRedactedThumbnailBGRA(burned, bw, bh, thumb_w, thumb_h, out_thumb);
    InferenceEngine::SecureZeroAndVerify(burned);
    std::vector<uint8_t>().swap(burned);
    return ok;
}

SessionTray::~SessionTray() {
    WipeAll();
}

void SessionTray::SetBudgetOverrideForTest(const TrayBudget* override_budget) {
    if (override_budget) {
        has_test_budget_ = true;
        test_budget_ = *override_budget;
    } else {
        has_test_budget_ = false;
    }
}

void SessionTray::SetZeroProbeForTest(std::function<void(const SessionSlot&)> probe) {
    zero_probe_ = std::move(probe);
}

TrayBudget SessionTray::CurrentBudget() const {
    if (has_test_budget_) return test_budget_;
    return ComputeTrayBudget(QuerySystemAvailPhysBytes());
}

uint64_t SessionTray::ActiveId() const noexcept {
    if (active_idx_ < 0 || active_idx_ >= static_cast<int>(slots_.size())) return 0;
    return slots_[static_cast<size_t>(active_idx_)].id;
}

int SessionTray::FindSlotIndex(uint64_t id) const noexcept {
    if (id == 0) return -1;
    for (size_t i = 0; i < slots_.size(); ++i) {
        if (slots_[i].id == id) return static_cast<int>(i);
    }
    return -1;
}

SessionSlot* SessionTray::ActiveSlot() noexcept {
    return (active_idx_ < 0 || active_idx_ >= static_cast<int>(slots_.size())) ? nullptr : &slots_[static_cast<size_t>(active_idx_)];
}

const SessionSlot* SessionTray::ActiveSlot() const noexcept {
    return (active_idx_ < 0 || active_idx_ >= static_cast<int>(slots_.size())) ? nullptr : &slots_[static_cast<size_t>(active_idx_)];
}

SessionSlot* SessionTray::SlotAt(int index) noexcept {
    return (index < 0 || index >= static_cast<int>(slots_.size())) ? nullptr : &slots_[static_cast<size_t>(index)];
}

const SessionSlot* SessionTray::SlotAt(int index) const noexcept {
    return (index < 0 || index >= static_cast<int>(slots_.size())) ? nullptr : &slots_[static_cast<size_t>(index)];
}

size_t SessionTray::TotalStoredBytes() const noexcept {
    size_t sum = 0;
    for (const auto& s : slots_) sum += s.ApproxBytes();
    return sum;
}

size_t SessionTray::TotalActiveBytes(size_t extra_checked_out_bytes) const noexcept {
    return TotalStoredBytes() + extra_checked_out_bytes;
}

bool SessionTray::EvictOldestCandidate() {
    if (slots_.empty()) return false;
    int victim = -1;
    // Prefer oldest already-exported slot first so unexported work survives longer.
    for (size_t i = 0; i < slots_.size(); ++i) {
        if (slots_[i].exported) {
            victim = static_cast<int>(i);
            break;
        }
    }
    if (victim < 0) victim = 0;

    if (!SecureZeroSlot(slots_[static_cast<size_t>(victim)], zero_probe_)) {
        ++zero_verify_failures_;
    }
    ++evicted_count_;
    slots_.erase(slots_.begin() + victim);
    if (slots_.empty()) {
        active_idx_ = -1;
    } else if (active_idx_ == victim) {
        active_idx_ = std::min(victim, static_cast<int>(slots_.size()) - 1);
    } else if (active_idx_ > victim) {
        --active_idx_;
    }
    return true;
}

uint64_t SessionTray::PushOrStash(SessionSlot&& slot) {
    const TrayBudget budget = CurrentBudget();
    const size_t new_bytes = slot.ApproxBytes();

    while (!slots_.empty() &&
           (static_cast<int>(slots_.size()) >= budget.max_slots ||
            TotalStoredBytes() + new_bytes > budget.max_bytes)) {
        if (!EvictOldestCandidate()) break;
    }

    if (slot.id == 0) slot.id = next_id_++;
    else if (slot.id >= next_id_) next_id_ = slot.id + 1;

    if (slot.label.empty()) slot.label = MakeDefaultSlotLabel(L"Aufnahme");
    const uint64_t assigned = slot.id;
    slots_.push_back(std::move(slot));
    active_idx_ = static_cast<int>(slots_.size()) - 1;
    return assigned;
}

bool SessionTray::ActivateSlot(uint64_t id) noexcept {
    const int idx = FindSlotIndex(id);
    if (idx < 0) return false;
    active_idx_ = idx;
    return true;
}

bool SessionTray::CloseSlot(uint64_t id) {
    const int idx = FindSlotIndex(id);
    if (idx < 0) return false;
    if (!SecureZeroSlot(slots_[static_cast<size_t>(idx)], zero_probe_)) {
        ++zero_verify_failures_;
    }
    slots_.erase(slots_.begin() + idx);
    if (slots_.empty()) {
        active_idx_ = -1;
    } else if (active_idx_ == idx) {
        active_idx_ = std::min(idx, static_cast<int>(slots_.size()) - 1);
    } else if (active_idx_ > idx) {
        --active_idx_;
    }
    return true;
}

void SessionTray::WipeAll() {
    for (auto& s : slots_) {
        if (!SecureZeroSlot(s, zero_probe_)) {
            ++zero_verify_failures_;
        }
    }
    slots_.clear();
    active_idx_ = -1;
}

std::vector<v3::TraySlotView> SessionTray::BuildLayoutViews(int active_redacts, int active_reviews) const {
    std::vector<v3::TraySlotView> out;
    out.reserve(slots_.size());
    for (size_t i = 0; i < slots_.size(); ++i) {
        const auto& s = slots_[i];
        v3::TraySlotView v{};
        v.id = s.id; v.label = s.label;
        v.thumb_bgra = s.thumb_bgra.empty() ? nullptr : &s.thumb_bgra;
        v.thumb_w = s.thumb_w; v.thumb_h = s.thumb_h;
        v.exported = s.exported; v.active = (static_cast<int>(i) == active_idx_);
        if (v.active && active_redacts >= 0 && active_reviews >= 0) {
            v.redact_count = active_redacts;
            v.review_count = active_reviews;
        } else {
            for (const auto& r : s.regions) {
                if (r.action == "REDACT") ++v.redact_count;
                else if (r.action == "REVIEW") ++v.review_count;
            }
        }
        out.push_back(std::move(v));
    }
    return out;
}

int FindNextReviewIndex(const std::vector<PS_Region>& regions, int current_idx, bool backwards) {
    const int n = static_cast<int>(regions.size());
    if (n <= 0) return -1;
    const int start = backwards
        ? ((current_idx < 0 || current_idx >= n) ? (n - 1) : (current_idx + n - 1) % n)
        : ((current_idx < 0 || current_idx >= n) ? 0 : (current_idx + 1) % n);
    for (int step = 0; step < n; ++step) {
        const int idx = backwards ? (start + n - step) % n : (start + step) % n;
        if (regions[static_cast<size_t>(idx)].action == "REVIEW") return idx;
    }
    return -1;
}

bool IsValidReviewIndex(const std::vector<PS_Region>& regions, int idx) {
    return idx >= 0 && idx < static_cast<int>(regions.size()) &&
           regions[static_cast<size_t>(idx)].action == "REVIEW";
}

} // namespace tray
} // namespace privateshot
