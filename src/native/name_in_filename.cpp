#include "name_in_filename.h"

#include "privateshot_inference.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace privateshot {

namespace {

// A pixel differs from the background by more than this and counts as ink.
constexpr int kInkDelta = 40;
// A separator bar is a horizontal stroke; a letter stem is at most a few pixels wide.
constexpr int kMinBarPx = 4;
// How far below the baseline a descender may reach.
constexpr int kDescenderRows = 4;
// Safety margin on a side that no separator anchors (the OCR box is an estimate).
constexpr int kUnanchoredMarginPx = 2;

struct RowRun {
    int start = 0;
    int end = 0;
};

// The maximal runs of ink in one row.
std::vector<RowRun> RunsOfRow(const std::vector<uint8_t>& ink, int width, int row) {
    std::vector<RowRun> runs;
    const uint8_t* line = ink.data() + static_cast<size_t>(row) * width;
    int start = -1;
    for (int x = 0; x < width; ++x) {
        if (line[x]) {
            if (start < 0) start = x;
            continue;
        }
        if (start >= 0) {
            runs.push_back({start, x - 1});
            start = -1;
        }
    }
    if (start >= 0) runs.push_back({start, width - 1});
    return runs;
}

bool ColumnHasInkAbove(const std::vector<uint8_t>& ink, int width, int height, int column, int baseline) {
    for (int row = 0; row < baseline; ++row) {
        if (ink[static_cast<size_t>(row) * width + column]) return true;
    }
    return false;
}

// The row the letters stand on.
//
// The row with the most ink is not it: the x-height band can carry more pixels than
// the baseline, and a wide underscore row can carry more than both. What separates
// the baseline is the number of separate strokes in the row - a line of letters is
// many small runs, a descender row is a handful.
int BaselineRow(const std::vector<uint8_t>& ink, int width, int height) {
    std::vector<int> runs_per_row(height, 0);
    int maximum = 0;
    for (int row = 0; row < height; ++row) {
        runs_per_row[row] = static_cast<int>(RunsOfRow(ink, width, row).size());
        maximum = std::max(maximum, runs_per_row[row]);
    }
    if (maximum <= 0) return -1;
    const int threshold = std::max(2, (maximum + 1) / 2);
    int baseline = -1;
    for (int row = 0; row < height; ++row) {
        if (runs_per_row[row] >= threshold) baseline = row;
    }
    if (baseline < 0) {
        int best = 0;
        int best_count = -1;
        for (int row = 0; row < height; ++row) {
            int count = 0;
            for (int x = 0; x < width; ++x) {
                if (ink[static_cast<size_t>(row) * width + x]) ++count;
            }
            if (count > best_count) {
                best_count = count;
                best = row;
            }
        }
        baseline = best;
    }
    return baseline;
}

// Merge overlapping bars - an underscore is two pixels thick and shows up twice.
std::vector<std::pair<int, int>> MergeBars(std::vector<std::pair<int, int>> bars) {
    std::sort(bars.begin(), bars.end());
    std::vector<std::pair<int, int>> merged;
    for (const auto& bar : bars) {
        if (!merged.empty() && bar.first <= merged.back().second + 1) {
            merged.back().second = std::max(merged.back().second, bar.second);
            continue;
        }
        merged.push_back(bar);
    }
    return merged;
}

} // namespace

std::vector<FileNamePart> SplitFileNameParts(const std::string& text) {
    std::vector<FileNamePart> parts;
    size_t cursor = 0;
    while (cursor <= text.size()) {
        const size_t pos = text.find('_', cursor);
        const bool last = (pos == std::string::npos);
        const size_t end = last ? text.size() : pos;
        std::string chunk = text.substr(cursor, end - cursor);
        const int begin = static_cast<int>(cursor);
        if (last) {
            // The last chunk may carry the file extension - it is never part of a name.
            const size_t dot = chunk.rfind('.');
            if (dot != std::string::npos && dot > 0) {
                const size_t len = chunk.size() - dot - 1;
                bool alnum = len >= 1 && len <= 5;
                for (size_t i = dot + 1; alnum && i < chunk.size(); ++i) {
                    if (!std::isalnum(static_cast<unsigned char>(chunk[i]))) alnum = false;
                }
                if (alnum) chunk = chunk.substr(0, dot);
            }
            parts.push_back({chunk, begin, begin + static_cast<int>(chunk.size())});
            break;
        }
        parts.push_back({chunk, begin, begin + static_cast<int>(chunk.size())});
        cursor = pos + 1;
    }
    return parts;
}

bool DetectFileNameName(const std::string& text, NameShapeTest is_name_shape, FileNameName& out) {
    if (!is_name_shape) return false;
    if (text.find('_') == std::string::npos) return false;
    const std::vector<FileNamePart> parts = SplitFileNameParts(text);
    if (parts.size() < 2) return false;
    std::vector<int> run;
    std::vector<int> best;
    for (size_t i = 0; i <= parts.size(); ++i) {
        const bool shaped = (i < parts.size()) && is_name_shape(parts[i].text);
        if (shaped) {
            run.push_back(static_cast<int>(i));
            continue;
        }
        if (run.size() >= 2 && run.size() > best.size()) best = run;
        run.clear();
    }
    if (best.empty()) return false;
    out.start = parts[static_cast<size_t>(best.front())].start;
    out.end = parts[static_cast<size_t>(best.back())].end;
    return out.end > out.start;
}

std::vector<std::pair<int, int>> FindSeparatorBars(
    const uint8_t* bgra, int img_w, int img_h, int x, int y, int w, int h) {
    std::vector<std::pair<int, int>> bars;
    if (!bgra || img_w <= 0 || img_h <= 0) return bars;
    const int x0 = std::max(0, x);
    const int y0 = std::max(0, y);
    const int x1 = std::min(img_w, x + w);
    const int y1 = std::min(img_h, y + h);
    const int width = x1 - x0;
    const int height = y1 - y0;
    if (width < kMinBarPx || height < 4) return bars;

    // The background: the median colour of the box, one histogram per channel.
    int hist[3][256] = {};
    const size_t pixels = static_cast<size_t>(width) * static_cast<size_t>(height);
    for (size_t i = 0; i < pixels; ++i) {
        const uint8_t* p = bgra + (static_cast<size_t>(y0) * img_w + x0) * 4 + i * 4;
        ++hist[0][p[0]];
        ++hist[1][p[1]];
        ++hist[2][p[2]];
    }
    int bg[3] = {0, 0, 0};
    for (int c = 0; c < 3; ++c) {
        int seen = 0;
        for (int v = 0; v < 256; ++v) {
            seen += hist[c][v];
            if (seen * 2 >= static_cast<int>(pixels)) {
                bg[c] = v;
                break;
            }
        }
    }

    std::vector<uint8_t> ink(pixels, 0);
    for (int row = 0; row < height; ++row) {
        for (int col = 0; col < width; ++col) {
            const uint8_t* p = bgra + (static_cast<size_t>(y0 + row) * img_w + x0 + col) * 4;
            const int delta = std::max(std::max(std::abs(p[0] - bg[0]), std::abs(p[1] - bg[1])),
                                       std::abs(p[2] - bg[2]));
            if (delta > kInkDelta) ink[static_cast<size_t>(row) * width + col] = 1;
        }
    }

    const int baseline = BaselineRow(ink, width, height);
    if (baseline < 0 || baseline + 1 >= height) return bars;
    const int band_end = std::min(height, baseline + 1 + kDescenderRows);
    for (int row = baseline + 1; row < band_end; ++row) {
        for (const RowRun& run : RunsOfRow(ink, width, row)) {
            // Inside the run, keep the columns that are free of ink above: that is
            // the separator, while the rest of the run belongs to a descender.
            int start = -1;
            for (int col = run.start; col <= run.end + 1; ++col) {
                const bool free_col =
                    (col <= run.end) && !ColumnHasInkAbove(ink, width, height, col, baseline);
                if (free_col) {
                    if (start < 0) start = col;
                    continue;
                }
                if (start >= 0) {
                    if (col - start >= kMinBarPx) {
                        bars.push_back({x0 + start, x0 + col - 1});
                    }
                    start = -1;
                }
            }
        }
    }
    return MergeBars(bars);
}

bool FileNamePixelRange(
    const std::string& text,
    const FileNameName& name,
    const std::vector<std::pair<int, int>>& bars,
    int token_x,
    int token_w,
    int& left,
    int& right) {
    std::vector<int> separators;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '_') separators.push_back(static_cast<int>(i));
    }
    if (separators.size() != bars.size()) return false;
    int links = token_x;
    int rechts = token_x + token_w;
    bool anchored_left = false;
    bool anchored_right = false;
    for (size_t i = 0; i < separators.size(); ++i) {
        if (separators[i] < name.start) {
            links = bars[i].second + 1;
            anchored_left = true;
        }
        if (separators[i] >= name.end) {
            rechts = bars[i].first - 1;
            anchored_right = true;
            break;
        }
    }
    if (!anchored_left) links -= kUnanchoredMarginPx;
    if (!anchored_right) rechts += kUnanchoredMarginPx;
    if (rechts <= links) return false;
    left = links;
    right = rechts;
    return true;
}

namespace {

// The rule is proved with the engine's own name shape, not with a stand-in: the
// document words ('Bewerbung', 'Kundenliste') are exactly what keeps the rule from
// turning every file name into a name.
using privateshot::IsNameShapeWord;

} // namespace

int RunFileNameNameSelfTest() {
    // The rule: the name inside a file name, the extension cut off.
    FileNameName name;
    if (!DetectFileNameName("Bewerbung_Anna-Lena_Fuchs.pdf", &IsNameShapeWord, name)) return 1;
    if (name.start != 10 || name.end != 25) return 2;
    if (!DetectFileNameName("Anna-Lena_Fuchs_Bewerbung.pdf", &IsNameShapeWord, name)) return 3;
    if (name.start != 0 || name.end != 15) return 4;
    if (DetectFileNameName("Vertrieb_Q4_2026.xlsx", &IsNameShapeWord, name)) return 5;
    if (DetectFileNameName("Anna-Lena Fuchs", &IsNameShapeWord, name)) return 6;

    // The geometry: a text line, an underscore below it and a descender under a letter.
    const int img_w = 60;
    const int img_h = 12;
    std::vector<uint8_t> pixels(static_cast<size_t>(img_w) * img_h * 4, 255);
    auto setze = [&](int row, int col) {
        uint8_t* p = pixels.data() + (static_cast<size_t>(row) * img_w + col) * 4;
        p[0] = p[1] = p[2] = 20;
    };
    for (int start = 4; start < 28; start += 4) {
        for (int row = 3; row < 5; ++row) {
            for (int col = start; col < start + 2; ++col) setze(row, col);
        }
    }
    for (int col = 44; col < 56; col += 4) {
        for (int row = 3; row < 5; ++row) {
            for (int c = col; c < col + 2; ++c) setze(row, c);
        }
    }
    for (int col = 30; col < 38; ++col) setze(5, col);   // the underscore
    for (int row = 3; row < 6; ++row) {
        for (int col = 6; col < 9; ++col) setze(row, col);   // the 'g' with its descender
    }
    const std::vector<std::pair<int, int>> bars = FindSeparatorBars(pixels.data(), img_w, img_h, 0, 0, img_w, img_h);
    if (bars.size() != 1 || bars[0].first != 30 || bars[0].second != 37) return 7;

    // The position: the name sits between the separators.
    FileNameName platz;
    if (!DetectFileNameName("Bewerbung_Anna-Lena_Fuchs.pdf", &IsNameShapeWord, platz)) return 8;
    int left = 0;
    int right = 0;
    if (!FileNamePixelRange("Bewerbung_Anna-Lena_Fuchs.pdf", platz,
                            {{10, 17}, {88, 95}}, 0, 200, left, right)) return 9;
    if (left != 18 || right != 202) return 10;
    if (FileNamePixelRange("Bewerbung_Anna-Lena_Fuchs.pdf", platz, {{10, 17}}, 0, 200, left, right)) return 11;
    return 0;
}

} // namespace privateshot
