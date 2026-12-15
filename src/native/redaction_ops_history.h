#pragma once

// Snapshot-based undo/redo for the editor region list.

#include "redaction_ops_types.h"
#include "privateshot_inference.h"

#include <vector>

namespace privateshot {
namespace v2 {

class EditorHistory {
public:
    void Record(const std::vector<PS_Region>& current);
    bool Undo(std::vector<PS_Region>& current);
    bool Redo(std::vector<PS_Region>& current);
    void Reset();
    bool can_undo() const { return !undo_.empty(); }
    bool can_redo() const { return !redo_.empty(); }
    size_t undo_depth() const { return undo_.size(); }
    size_t redo_depth() const { return redo_.size(); }

private:
    static constexpr size_t kLimit = 40;
    std::vector<std::vector<PS_Region>> undo_;
    std::vector<std::vector<PS_Region>> redo_;
};

} // namespace v2
} // namespace privateshot