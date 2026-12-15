#include "redaction_ops_verify.h"
#include "redaction_ops_pixel_ops.h"
#include "redaction_ops_smartfill.h"
#include "redaction_ops_box.h"

#include <algorithm>
#include <string>
#include <vector>

namespace privateshot {
namespace v2 {

int MaxLocalGradient(const std::vector<uint8_t>& bgra, int img_w, int img_h, const Box& box) {
    Box b;
    if (!ClipBox(box, img_w, img_h, b)) return 0;
    int worst = 0;
    for (int y = b.y; y < b.y + b.h; ++y) {
        for (int x = b.x; x < b.x + b.w; ++x) {
            const uint8_t* p = bgra.data() + (static_cast<size_t>(y) * img_w + x) * 4;
            if (x + 1 < b.x + b.w) {
                const uint8_t* q = p + 4;
                worst = std::max({worst, std::abs(p[0] - q[0]), std::abs(p[1] - q[1]), std::abs(p[2] - q[2])});
            }
            if (y + 1 < b.y + b.h) {
                const uint8_t* q = p + static_cast<size_t>(img_w) * 4;
                worst = std::max({worst, std::abs(p[0] - q[0]), std::abs(p[1] - q[1]), std::abs(p[2] - q[2])});
            }
        }
    }
    return worst;
}

namespace {

// Which box a pixel answers to. The export burns its boxes one after another, so a pixel
// carries the effect of the last box over it and the boxes before it no longer reach it.
class PixelOwners {
public:
    PixelOwners(int img_w, int img_h, const std::vector<Box>& boxes) : img_w_(img_w) {
        if (boxes.empty()) return;  // nothing was burned over anything: every pixel is owned
        owner_.assign(static_cast<size_t>(img_w) * static_cast<size_t>(img_h), kNoOwner);
        for (size_t k = 0; k < boxes.size(); ++k) {
            Box b;
            if (!ClipBox(boxes[k], img_w, img_h, b)) continue;
            for (int y = b.y; y < b.y + b.h; ++y) {
                int* row = owner_.data() + static_cast<size_t>(y) * img_w_ + b.x;
                std::fill(row, row + b.w, static_cast<int>(k));
            }
        }
    }

    // `k` counts the way the raster was built.
    bool Owns(int k, int x, int y) const {
        return owner_.empty() || owner_[static_cast<size_t>(y) * img_w_ + x] == k;
    }

private:
    static constexpr int kNoOwner = -1;
    int img_w_;
    std::vector<int> owner_;
};

int BgrDelta(const uint8_t* p, const uint8_t* q) {
    return std::max({std::abs(p[0] - q[0]), std::abs(p[1] - q[1]), std::abs(p[2] - q[2])});
}

// The checks of one box over the pixels it still owns. `k` is the box's index as `owners`
// knows it, or -1 when the box is judged alone and owns every pixel inside it.
// A block reference and a blur neighbour pair count only where both pixels are owned: a
// pixel a later box burned into the same block is neither a contrast of this box nor its
// block colour.
bool VerifyOwnedPixels(const std::vector<uint8_t>& src, const std::vector<uint8_t>& out,
                       int img_w, int img_h, const Box& b, const PixelOwners& owners, int k,
                       std::string& why) {
    const uint8_t* base = out.data();
    const size_t stride = static_cast<size_t>(img_w) * 4;
    auto at = [&](int x, int y) { return base + static_cast<size_t>(y) * stride + static_cast<size_t>(x) * 4; };
    auto owns = [&](int x, int y) { return owners.Owns(k, x, y); };

    if (b.style == RedactionStyle::Blackout) {
        for (int y = b.y; y < b.y + b.h; ++y) {
            for (int x = b.x; x < b.x + b.w; ++x) {
                if (!owns(x, y)) continue;
                const uint8_t* p = at(x, y);
                if (p[0] != 0 || p[1] != 0 || p[2] != 0 || p[3] != 255) {
                    why = "blackout pixel is not exactly opaque black";
                    return false;
                }
            }
        }
        return true;
    }

    if (b.style == RedactionStyle::SmartFill) {
        uint8_t exp_b = 0, exp_g = 0, exp_r = 0;
        if (b.fill_argb != 0) {
            exp_r = static_cast<uint8_t>((b.fill_argb >> 16) & 0xFFu);
            exp_g = static_cast<uint8_t>((b.fill_argb >> 8) & 0xFFu);
            exp_b = static_cast<uint8_t>(b.fill_argb & 0xFFu);
        } else if (src.size() >= static_cast<size_t>(img_w) * static_cast<size_t>(img_h) * 4) {
            const uint32_t expected = SampleSmartFillBorderArgb(src, img_w, img_h, b);
            exp_r = static_cast<uint8_t>((expected >> 16) & 0xFFu);
            exp_g = static_cast<uint8_t>((expected >> 8) & 0xFFu);
            exp_b = static_cast<uint8_t>(expected & 0xFFu);
        } else {
            // No source at hand: the first pixel the box still owns is the target colour.
            bool found = false;
            for (int y = b.y; y < b.y + b.h && !found; ++y) {
                for (int x = b.x; x < b.x + b.w; ++x) {
                    if (!owns(x, y)) continue;
                    const uint8_t* first = at(x, y);
                    exp_b = first[0]; exp_g = first[1]; exp_r = first[2];
                    found = true;
                    break;
                }
            }
            if (!found) return true;
        }
        for (int y = b.y; y < b.y + b.h; ++y) {
            for (int x = b.x; x < b.x + b.w; ++x) {
                if (!owns(x, y)) continue;
                const uint8_t* p = at(x, y);
                if (p[0] != exp_b || p[1] != exp_g || p[2] != exp_r || p[3] != 255) {
                    why = "smartfill pixel does not match constant opaque target color";
                    return false;
                }
            }
        }
        return true;
    }

    if (b.style == RedactionStyle::Pixelate) {
        const int block = PixelateBlockSize(b.strength);
        for (int by = b.y; by < b.y + b.h; by += block) {
            const int ey = std::min(by + block, b.y + b.h);
            for (int bx = b.x; bx < b.x + b.w; bx += block) {
                const int ex = std::min(bx + block, b.x + b.w);
                const uint8_t* first = nullptr;
                for (int y = by; y < ey && first == nullptr; ++y) {
                    for (int x = bx; x < ex; ++x) {
                        if (!owns(x, y)) continue;
                        first = at(x, y);
                        break;
                    }
                }
                for (int y = by; y < ey; ++y) {
                    for (int x = bx; x < ex; ++x) {
                        if (!owns(x, y)) continue;
                        const uint8_t* p = at(x, y);
                        if (p[0] != first[0] || p[1] != first[1] || p[2] != first[2]) {
                            why = "pixelate block is not constant";
                            return false;
                        }
                    }
                }
            }
        }
        return true;
    }

    // Blur: no readable local contrast between two pixels of this box, and both opaque.
    int worst = 0;
    for (int y = b.y; y < b.y + b.h; ++y) {
        for (int x = b.x; x < b.x + b.w; ++x) {
            if (!owns(x, y)) continue;
            const uint8_t* p = at(x, y);
            if (x + 1 < b.x + b.w && owns(x + 1, y)) worst = std::max(worst, BgrDelta(p, p + 4));
            if (y + 1 < b.y + b.h && owns(x, y + 1)) worst = std::max(worst, BgrDelta(p, p + stride));
        }
    }
    if (worst > kMaxBlurGradient) {
        why = "blur box still carries local contrast (" + std::to_string(worst) + ")";
        return false;
    }
    for (int y = b.y; y < b.y + b.h; ++y) {
        for (int x = b.x; x < b.x + b.w; ++x) {
            if (owns(x, y) && at(x, y)[3] != 255) {
                why = "blur output is not opaque";
                return false;
            }
        }
    }
    return true;
}

bool BufferTooSmall(const std::vector<uint8_t>& out, int img_w, int img_h, std::string& why) {
    if (img_w <= 0 || img_h <= 0) {
        why = "invalid image size";
        return true;
    }
    if (out.size() < static_cast<size_t>(img_w) * img_h * 4) {
        why = "output buffer too small";
        return true;
    }
    return false;
}

} // namespace

bool VerifyBurnedBox(const std::vector<uint8_t>& src,
                     const std::vector<uint8_t>& out,
                     int img_w, int img_h,
                     const Box& box,
                     std::string& why) {
    why.clear();
    if (BufferTooSmall(out, img_w, img_h, why)) return false;
    Box b;
    if (!ClipBox(box, img_w, img_h, b)) {
        why = "box has no visible pixels";
        return false;
    }
    return VerifyOwnedPixels(src, out, img_w, img_h, b, PixelOwners(img_w, img_h, {}), 0, why);
}

std::vector<BoxVerdict> VerifyBurnedBoxes(const std::vector<uint8_t>& src,
                                          const std::vector<uint8_t>& out,
                                          int img_w, int img_h,
                                          const std::vector<Box>& boxes) {
    std::vector<BoxVerdict> verdicts(boxes.size());
    std::string why;
    if (BufferTooSmall(out, img_w, img_h, why)) {
        for (BoxVerdict& v : verdicts) v.why = why;
        return verdicts;
    }
    const PixelOwners owners(img_w, img_h, boxes);
    for (size_t k = 0; k < boxes.size(); ++k) {
        BoxVerdict& v = verdicts[k];
        Box b;
        if (!ClipBox(boxes[k], img_w, img_h, b)) {
            v.why = "box has no visible pixels";
            continue;
        }
        size_t owned = 0;
        for (int y = b.y; y < b.y + b.h; ++y) {
            for (int x = b.x; x < b.x + b.w; ++x) {
                if (owners.Owns(static_cast<int>(k), x, y)) ++owned;
            }
        }
        v.owned = static_cast<float>(static_cast<double>(owned) / (static_cast<double>(b.w) * b.h));
        v.ok = VerifyOwnedPixels(src, out, img_w, img_h, b, owners, static_cast<int>(k), v.why);
    }
    return verdicts;
}

} // namespace v2
} // namespace privateshot
