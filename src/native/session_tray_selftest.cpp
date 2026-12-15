#include "session_tray_selftest.h"
#include "session_tray.h"

#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

namespace privateshot {
namespace tray {
namespace {

bool AllBytesZero(const std::vector<uint8_t>& buf) {
    for (uint8_t b : buf) {
        if (b != 0) return false;
    }
    return true;
}

SessionSlot MakeTestSlot(int w, int h, uint8_t r, uint8_t g, uint8_t b, bool exported = false) {
    SessionSlot s{};
    s.img_w = w;
    s.img_h = h;
    s.exported = exported;
    s.label = L"14:22 \u2022 Test";
    s.raw_bgra.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4ull);
    for (size_t i = 0; i < s.raw_bgra.size(); i += 4) {
        s.raw_bgra[i + 0] = b;
        s.raw_bgra[i + 1] = g;
        s.raw_bgra[i + 2] = r;
        s.raw_bgra[i + 3] = 255;
    }
    s.thumb_w = kTrayThumbW;
    s.thumb_h = kTrayThumbH;
    s.thumb_bgra.assign(static_cast<size_t>(kTrayThumbW) * kTrayThumbH * 4ull, 0x33u);
    return s;
}

} // namespace

int RunSessionTraySelfTest() {
    int fails = 0;
    auto check = [&](bool ok, const char* what) {
        if (ok) {
            std::cout << "[PASS] " << what << "\n";
        } else {
            std::cerr << "[FAIL] " << what << "\n";
            ++fails;
        }
    };

    // G1: RAM Budget calculation (16 GiB normal vs 384 MiB low-RAM vs 1024 MiB 15%)
    {
        const TrayBudget b16 = ComputeTrayBudget(16ull * 1024ull * 1024ull * 1024ull);
        check(b16.max_slots == 5 && b16.max_bytes == kTrayHardCapBytes,
              "G1: 16 GiB RAM yields 5 slots / 256 MiB cap");

        const TrayBudget blow = ComputeTrayBudget(384ull * 1024ull * 1024ull);
        check(blow.max_slots == 1 && blow.max_bytes == 0,
              "G1: 384 MiB (<512 MiB) drops deterministically to 1-slot 0 B mode");

        const TrayBudget b1g = ComputeTrayBudget(1024ull * 1024ull * 1024ull);
        const size_t expected_15 = (1024ull * 1024ull * 1024ull / 100ull) * 15ull;
        check(b1g.max_slots == 5 && b1g.max_bytes == expected_15,
              "G1: 1024 MiB RAM caps at 15% physical memory");
    }

    // G1 + G2: Oversized single image & exported-first eviction with byte-level zero probe
    {
        SessionTray tray;
        const TrayBudget tight{ 96u * 1024u, 5 }; // 96 KiB budget: holds 4x22.75 KiB slots, 5th triggers eviction
        tray.SetBudgetOverrideForTest(&tight);

        size_t probed_zero_raw = 0;
        size_t probed_zero_thm = 0;
        bool all_probed_zero = true;
        uint64_t evicted_id = 0;
        tray.SetZeroProbeForTest([&](const SessionSlot& dead) {
            if (!AllBytesZero(dead.raw_bgra) || !AllBytesZero(dead.thumb_bgra)) {
                all_probed_zero = false;
            }
            if (evicted_id == 0) evicted_id = dead.id;
            probed_zero_raw += dead.raw_bgra.size();
            probed_zero_thm += dead.thumb_bgra.size();
        });

        const uint64_t id1 = tray.PushOrStash(MakeTestSlot(40, 40, 10, 20, 30, false));
        const uint64_t id2 = tray.PushOrStash(MakeTestSlot(40, 40, 40, 50, 60, true));  // oldest exported!
        const uint64_t id3 = tray.PushOrStash(MakeTestSlot(40, 40, 70, 80, 90, false));
        const uint64_t id4 = tray.PushOrStash(MakeTestSlot(40, 40, 15, 25, 35, true));
        const uint64_t id5 = tray.PushOrStash(MakeTestSlot(40, 40, 55, 65, 75, false));
        check(tray.Count() == 4 && evicted_id == id2 && all_probed_zero && probed_zero_raw > 0,
              "G2: Budget overflow evicts oldest exported slot first with verified zeroing");
        check(tray.FindSlotIndex(id1) >= 0 && tray.FindSlotIndex(id3) >= 0 &&
              tray.FindSlotIndex(id4) >= 0 && tray.FindSlotIndex(id5) >= 0 &&
              tray.FindSlotIndex(id2) < 0,
              "G2: Unexported older slot survives ahead of exported slot");

        // Oversized single image (> 64 KiB budget): empties prior slots cleanly & stays usable alone
        const uint64_t id_big = tray.PushOrStash(MakeTestSlot(200, 120, 99, 88, 77, false));
        check(tray.Count() == 1 && tray.ActiveId() == id_big && all_probed_zero &&
              tray.ZeroVerifyFailures() == 0,
              "G1/G2: Oversized single image clears older slots safely and remains active alone");
        (void)probed_zero_thm;
    }

    // G3: Redacted-only thumbnail pixel verification (zero bright PII leakage)
    {
        const int w = 320, h = 160;
        // Bright red source pixels simulating visible PII under redaction zone
        SessionSlot s = MakeTestSlot(w, h, 250, 24, 24, false);
        PS_Region red{};
        red.id = 1;
        red.x = 64;
        red.y = 32;
        red.w = 192;
        red.h = 96;
        red.data_type = "EMAIL";
        red.action = "REDACT";
        red.confidence = 0.99f;
        s.regions.push_back(red);

        std::vector<uint8_t> thumb;
        const bool built = BuildRedactedSlotThumbnail(
            s.raw_bgra, w, h, s.regions, s.annotations, s.crop,
            kTrayThumbW, kTrayThumbH, thumb
        );
        // Sample center of thumbnail where PII box maps (normalized center [0.5, 0.5])
        int leaked_pixels = 0;
        for (int ty = kTrayThumbH / 2 - 4; ty <= kTrayThumbH / 2 + 4; ++ty) {
            for (int tx = kTrayThumbW / 2 - 8; tx <= kTrayThumbW / 2 + 8; ++tx) {
                const size_t idx = (static_cast<size_t>(ty) * kTrayThumbW + tx) * 4ull;
                if (thumb[idx + 0] > 5 || thumb[idx + 1] > 5 || thumb[idx + 2] > 5) {
                    ++leaked_pixels;
                }
            }
        }
        check(built && leaked_pixels == 0,
              "G3: Redacted-only thumbnail contains zero unredacted PII pixels in masked interior");
    }

    // G4: Lossless slot round-trip preserving regions, annotations, crop, history, view
    {
        SessionTray tray;
        const TrayBudget normal{ 64u * 1024u * 1024u, 5 };
        tray.SetBudgetOverrideForTest(&normal);

        SessionSlot s1 = MakeTestSlot(200, 120, 12, 34, 56, false);
        s1.label = L"09:15 \u2022 Monitor";
        s1.crop = { 10, 10, 160, 90, true };
        s1.view = { 42.0f, -18.0f, 1.5f };
        PS_Region r1{};
        r1.id = 0; r1.x = 20; r1.y = 20; r1.w = 60; r1.h = 18;
        r1.text = "a@b.de"; r1.data_type = "EMAIL";
        r1.confidence = 0.99f; r1.action = "REDACT"; r1.user_overridden = true;
        s1.regions.push_back(r1);
        v3::AnnotationItem a1{};
        a1.id = 77;
        a1.kind = v3::AnnotationKind::Arrow;
        a1.x1 = 15.0f; a1.y1 = 15.0f; a1.x2 = 90.0f; a1.y2 = 60.0f;
        s1.annotations.push_back(a1);
        v3::StudioSnapshot snap1{ s1.regions, {}, v3::CropRect{} };
        v3::StudioSnapshot snap2{ s1.regions, s1.annotations, s1.crop };
        s1.history.Record(snap1);
        s1.history.Record(snap2);

        SessionSlot s2 = MakeTestSlot(160, 100, 88, 99, 11, false);
        s2.label = L"09:16 \u2022 Datei";

        const uint64_t id1 = tray.PushOrStash(std::move(s1));
        const uint64_t id2 = tray.PushOrStash(std::move(s2));
        check(tray.ActivateSlot(id1) && tray.ActiveId() == id1, "G4: ActivateSlot switches back to Slot 1");
        const SessionSlot* cur = tray.ActiveSlot();
        check(cur != nullptr && cur->img_w == 200 && cur->regions.size() == 1 &&
              cur->annotations.size() == 1 && cur->annotations[0].id == 77 &&
              cur->crop.active && cur->crop.w == 160 &&
              cur->history.undo_depth() == 2 && cur->view.scale == 1.5f &&
              cur->raw_bgra[0] == 56 && cur->raw_bgra[1] == 34 && cur->raw_bgra[2] == 12,
              "G4: Slot 1 -> Slot 2 -> Slot 1 round-trip is 100% lossless");
        (void)id2;
    }

    // G5: CloseSlot + WipeAll zero every remaining byte
    {
        SessionTray tray;
        size_t zero_calls = 0;
        bool wipe_clean = true;
        tray.SetZeroProbeForTest([&](const SessionSlot& dead) {
            ++zero_calls;
            if (!AllBytesZero(dead.raw_bgra) || !AllBytesZero(dead.thumb_bgra)) wipe_clean = false;
        });
        const uint64_t id1 = tray.PushOrStash(MakeTestSlot(64, 64, 1, 2, 3));
        const uint64_t id2 = tray.PushOrStash(MakeTestSlot(64, 64, 4, 5, 6));
        const uint64_t id3 = tray.PushOrStash(MakeTestSlot(64, 64, 7, 8, 9));
        check(tray.CloseSlot(id2) && tray.Count() == 2 && tray.ActiveId() == id3,
              "G5: CloseSlot removes target slot cleanly without breaking active slot");
        tray.WipeAll();
        check(tray.Empty() && tray.Count() == 0 && zero_calls == 3 && wipe_clean &&
              tray.ZeroVerifyFailures() == 0,
              "G5: WipeAll zeroes raw + thumb buffers across every slot and leaves Count() == 0");
        (void)id1;
    }

    // G6: Rapid Doubt Review forward/backward navigation & state resolution
    {
        std::vector<PS_Region> regs(5);
        regs[0].action = "SAFE";
        regs[1].action = "REVIEW";
        regs[2].action = "REDACT";
        regs[3].action = "REVIEW";
        regs[4].action = "REVIEW";

        const int f0 = FindNextReviewIndex(regs, -1, false);
        const int f1 = FindNextReviewIndex(regs, f0, false);
        const int f2 = FindNextReviewIndex(regs, f1, false);
        const int f3 = FindNextReviewIndex(regs, f2, false);
        const int b1 = FindNextReviewIndex(regs, 1, true);
        regs[1].action = "REDACT";
        regs[3].action = "SAFE";
        const int after_resolve = FindNextReviewIndex(regs, 1, false);
        regs[4].action = "REDACT";
        const int none_left = FindNextReviewIndex(regs, 4, false);

        check(f0 == 1 && f1 == 3 && f2 == 4 && f3 == 1 && b1 == 4 &&
              after_resolve == 4 && none_left == -1 &&
              !IsValidReviewIndex(regs, 1) && !IsValidReviewIndex(regs, 99),
              "G6: Rapid Doubt Review cycles forward/backward with wrap-around and skips decided items");
    }

    if (fails == 0) {
        std::cout << "[PASS] All Session-Tray & Rapid-Review self-tests (G1..G6) passed.\n";
        return 0;
    }
    std::cerr << "[FAIL] " << fails << " Session-Tray self-test(s) failed.\n";
    return 1;
}

} // namespace tray
} // namespace privateshot
