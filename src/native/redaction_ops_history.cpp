#include "redaction_ops_history.h"
#include "redaction_ops_style.h"
#include "redaction_ops_utils.h"

#include <vector>

namespace privateshot {
namespace v2 {

void EditorHistory::Record(const std::vector<PS_Region>& current) {
    if (!undo_.empty() && SameRegions(undo_.back(), current)) {
        return;
    }
    undo_.push_back(current);
    if (undo_.size() > kLimit) undo_.erase(undo_.begin());
    redo_.clear();
}

bool EditorHistory::Undo(std::vector<PS_Region>& current) {
    if (undo_.empty()) return false;
    redo_.push_back(current);
    if (redo_.size() > kLimit) redo_.erase(redo_.begin());
    current = undo_.back();
    undo_.pop_back();
    return true;
}

bool EditorHistory::Redo(std::vector<PS_Region>& current) {
    if (redo_.empty()) return false;
    undo_.push_back(current);
    if (undo_.size() > kLimit) undo_.erase(undo_.begin());
    current = redo_.back();
    redo_.pop_back();
    return true;
}

void EditorHistory::Reset() {
    undo_.clear();
    redo_.clear();
}

} // namespace v2
} // namespace privateshot