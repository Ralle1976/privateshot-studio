#include "redaction_ops_utils.h"

namespace privateshot {
namespace v2 {

int LumaAt(const std::vector<uint8_t>& bgra, int img_w, int x, int y) {
    const uint8_t* p = bgra.data() + (static_cast<size_t>(y) * img_w + x) * 4;
    return (p[0] + p[1] + p[2] + 3) / 3;
}

bool SameRegions(const std::vector<PS_Region>& a, const std::vector<PS_Region>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].id != b[i].id || a[i].x != b[i].x || a[i].y != b[i].y || a[i].w != b[i].w ||
            a[i].h != b[i].h || a[i].action != b[i].action || a[i].data_type != b[i].data_type ||
            a[i].redaction_style != b[i].redaction_style || a[i].fill_argb != b[i].fill_argb) {
            return false;
        }
    }
    return true;
}

} // namespace v2
} // namespace privateshot