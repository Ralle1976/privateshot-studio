#include "export_policy.h"

namespace privateshot {
namespace v2 {

int CountOpenDoubts(const std::vector<PS_Region>& regions) {
    int open = 0;
    for (const auto& r : regions) {
        if (r.action == "REVIEW") ++open;
    }
    return open;
}

int PromoteOpenDoubtsToRedact(std::vector<PS_Region>& regions) {
    int promoted = 0;
    for (auto& r : regions) {
        if (r.action != "REVIEW") continue;
        r.action = "REDACT";
        r.user_overridden = true;
        ++promoted;
    }
    return promoted;
}

} // namespace v2
} // namespace privateshot
