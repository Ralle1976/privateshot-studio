// The second reading of a bar-anchored segment box — the native mirror of
// src/pipeline/segment_reread.py, for the ONNX fallback path of the engine.
//
// The page reading fuses and destroys parts of a file name: a part comes back as
// '/nja' where the picture shows 'Anja'. A text rule on that destroyed text cannot
// close the gap - a document name without a person looks the same. What the gap
// needs is a better READING: the crop between the measured separator bars is read
// again on its own, with its own background and its own baseline, once at its own
// size and once at twice its size, and the unchanged file-name rule runs over
// those readings.
//
// This file is a STEP, not a private method of the name rule: the crop reader is
// injected, so future rules (label/value, card glue) call the same step
// (extension hook B-3), and the whole file stays pure C++ — no Windows headers —
// so its selftest builds with g++ on a Linux node.
#ifndef PRIVATESHOT_SEGMENT_REREAD_H
#define PRIVATESHOT_SEGMENT_REREAD_H

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace privateshot::reread {

using Bars = std::vector<std::pair<int, int>>;

// The boxes between the measured separator bars, as (left, right) pixel edges.
// The bars are the only anchors a word box has: with as many bars measured as the
// text carries underscores, every part of the word sits in exactly one box -
// which is what makes a second reading of a single part possible at all.
std::vector<std::pair<int, int>> SegmentBoxes(int token_x, int token_w, const Bars& bars);

// One isolated crop: the box between two bars, two rows of context above and
// below, a margin of the crop's own median background, optionally resampled.
// Returns false for a degenerate box (the reading is empty, not a guess).
bool BuildIsolatedCrop(const std::vector<uint8_t>& bgra, int img_w, int img_h,
                       int left, int right, int token_y, int token_h, float scale,
                       std::vector<uint8_t>& out, int& out_w, int& out_h);

// The engine-side reader: one reading of one crop. The injected reader gets the
// padded crop and returns its text ("" when it reads nothing).
using CropReader = std::function<std::string(const std::vector<uint8_t>& crop, int w, int h)>;

// Two readings per box (its own size, twice its size) in box order.
// A box whose crop is degenerate carries two empty readings.
std::vector<std::array<std::string, 2>> ReadSegmentCrops(
    const std::vector<uint8_t>& bgra, int img_w, int img_h,
    const Bars& boxes, int token_y, int token_h, const CropReader& reader);

// The unchanged file-name rule over the second readings: a run of at least two
// consecutive name-shaped parts is the name; the region stays anchored at the
// measured boxes. The page part stands wherever the isolated reading confirms it;
// only a contradiction sends the part to the two readings. Document words read
// the same at every scale and can never become a name here.
// `is_name_shape` is the caller's test - the engine owns the word shapes
// (extension hook B-3 hands its own rule's test in the same way).
struct RereadName {
    int x = 0;
    int y = 0;
    int w = 1;
    int h = 1;
    std::string text;
};

bool RereadFileNameName(const std::vector<std::string>& page_parts,
                        const std::vector<std::array<std::string, 2>>& readings,
                        const Bars& boxes, int token_y, int token_h,
                        bool (*is_name_shape)(const std::string&),
                        RereadName& out);

// The selftest: rendered separator-bar scenes, the box geometry, the crop
// builder and the rule with stub readings. 0 = all checks pass.
int RunSegmentRereadSelfTest();

} // namespace privateshot::reread

#endif // PRIVATESHOT_SEGMENT_REREAD_H