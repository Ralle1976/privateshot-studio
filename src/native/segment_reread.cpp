// The second reading of a bar-anchored segment box — native mirror of
// src/pipeline/segment_reread.py for the engine's ONNX fallback path.
// Pure C++ (no Windows headers): the selftest builds with g++ on a Linux node.
#include "segment_reread.h"
#include "name_in_filename.h"


#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <iostream>

namespace privateshot::reread {

namespace {

// Rows of context above and below the word box: the box is the OCR's estimate,
// the glyphs may reach past it, and a neighbouring line must stay out.
constexpr int kKontextY = 2;
// Background margin around the crop: the crop is segmented on its own, so it
// needs a margin of its own background like any other page.
constexpr int kRand = 20;

// The median of one channel over the crop: the crop's own background colour.
uint8_t MedianChannel(const uint8_t* bgra, int img_w,
                      int x0, int y0, int x1, int y1, int channel) {
    const int width = x1 - x0;
    const int height = y1 - y0;
    const size_t pixels = static_cast<size_t>(width) * static_cast<size_t>(height);
    int hist[256] = {0};
    for (int row = 0; row < height; ++row) {
        const uint8_t* line = bgra + (static_cast<size_t>(y0 + row) * img_w + x0) * 4;
        for (int col = 0; col < width; ++col) {
            ++hist[line[col * 4 + channel]];
        }
    }
    int seen = 0;
    for (int v = 0; v < 256; ++v) {
        seen += hist[v];
        if (seen * 2 >= static_cast<int>(pixels)) return static_cast<uint8_t>(v);
    }
    return 0;
}

// A bilinear resample of a 4-byte-per-pixel image — the reference resamples with
// LANCZOS before its second reading at twice the size; the fallback recognizer is
// a different reader anyway, so plain bilinear is the honest native mirror.
std::vector<uint8_t> ResampleBilinear(const std::vector<uint8_t>& src, int w, int h,
                                      int out_w, int out_h) {
    std::vector<uint8_t> dst(static_cast<size_t>(out_w) * out_h * 4, 0);
    const float sx = static_cast<float>(w) / static_cast<float>(out_w);
    const float sy = static_cast<float>(h) / static_cast<float>(out_h);
    for (int y = 0; y < out_h; ++y) {
        const float fy = std::max(0.0f, std::min(static_cast<float>(h - 1), (y + 0.5f) * sy - 0.5f));
        const int y0 = static_cast<int>(fy);
        const int y1 = std::min(h - 1, y0 + 1);
        const float dy = fy - static_cast<float>(y0);
        for (int x = 0; x < out_w; ++x) {
            const float fx = std::max(0.0f, std::min(static_cast<float>(w - 1), (x + 0.5f) * sx - 0.5f));
            const int x0 = static_cast<int>(fx);
            const int x1 = std::min(w - 1, x0 + 1);
            const float dx = fx - static_cast<float>(x0);
            for (int c = 0; c < 4; ++c) {
                const float p00 = src[(static_cast<size_t>(y0) * w + x0) * 4 + c];
                const float p10 = src[(static_cast<size_t>(y0) * w + x1) * 4 + c];
                const float p01 = src[(static_cast<size_t>(y1) * w + x0) * 4 + c];
                const float p11 = src[(static_cast<size_t>(y1) * w + x1) * 4 + c];
                const float top = p00 + (p10 - p00) * dx;
                const float bottom = p01 + (p11 - p01) * dx;
                const float v = top + (bottom - top) * dy;
                dst[(static_cast<size_t>(y) * out_w + x) * 4 + c] = static_cast<uint8_t>(v + 0.5f);
            }
        }
    }
    return dst;
}

// The file-name rule's word cleaner: readings come from the fallback recognizer,
// whose alphabet is printable ASCII (33..126), so the ASCII set is exact here.
std::string CleanWordAscii(const std::string& s) {
    static const char* kStrip = " \t\r\n.,:;!?()[]{}\"'<>|/+*#~";
    size_t b = 0;
    size_t e = s.size();
    while (b < e && std::strchr(kStrip, s[b])) ++b;
    while (e > b && std::strchr(kStrip, s[e - 1])) --e;
    return s.substr(b, e - b);
}

// The reference's ohne_endung: the extension behind the last dot goes when the
// stem is not empty and the extension is 1-5 alphanumeric characters.
std::string OhneEndung(const std::string& s) {
    const size_t dot = s.rfind('.');
    if (dot == std::string::npos || dot == 0) return s;
    const size_t len = s.size() - dot - 1;
    if (len < 1 || len > 5) return s;
    for (size_t i = dot + 1; i < s.size(); ++i) {
        if (!std::isalnum(static_cast<unsigned char>(s[i]))) return s;
    }
    return s.substr(0, dot);
}

} // namespace

std::vector<std::pair<int, int>> SegmentBoxes(int token_x, int token_w, const Bars& bars) {
    std::vector<int> edges;
    edges.push_back(token_x);
    for (const auto& bar : bars) {
        edges.push_back(bar.first);
        edges.push_back(bar.second + 1);
    }
    edges.push_back(token_x + token_w);
    std::vector<std::pair<int, int>> boxes;
    for (size_t i = 0; i + 1 < edges.size(); i += 2) {
        if (edges[i + 1] > edges[i]) boxes.push_back({edges[i], edges[i + 1]});
    }
    return boxes;
}

bool BuildIsolatedCrop(const std::vector<uint8_t>& bgra, int img_w, int img_h,
                       int left, int right, int token_y, int token_h, float scale,
                       std::vector<uint8_t>& out, int& out_w, int& out_h) {
    out.clear();
    out_w = 0;
    out_h = 0;
    if (bgra.empty() || img_w <= 0 || img_h <= 0) return false;
    const int x0 = std::max(0, left);
    const int y0 = std::max(0, token_y - kKontextY);
    const int x1 = std::min(img_w, right);
    const int y1 = std::min(img_h, token_y + token_h + kKontextY);
    if (x1 - x0 < 2 || y1 - y0 < 2) return false;
    const int crop_w = x1 - x0;
    const int crop_h = y1 - y0;
    int pw = crop_w + 2 * kRand;
    int ph = crop_h + 2 * kRand;
    if (scale != 1.0f) {
        pw = std::max(1, static_cast<int>(std::lround(static_cast<float>(pw) * scale)));
        ph = std::max(1, static_cast<int>(std::lround(static_cast<float>(ph) * scale)));
    }

    // The padded page: the crop's own median background, the crop pasted in the
    // middle. Resample AFTER pasting, so the margin stays the margin at 2x.
    std::vector<uint8_t> page(static_cast<size_t>(crop_w) * crop_h * 4);
    for (int row = 0; row < crop_h; ++row) {
        const uint8_t* src = bgra.data() + (static_cast<size_t>(y0 + row) * img_w + x0) * 4;
        std::memcpy(page.data() + static_cast<size_t>(row) * crop_w * 4, src,
                    static_cast<size_t>(crop_w) * 4);
    }
    uint8_t bg[4] = {0, 0, 0, 255};
    for (int c = 0; c < 3; ++c) {
        bg[c] = MedianChannel(page.data(), crop_w, 0, 0, crop_w, crop_h, c);
    }
    std::vector<uint8_t> padded(static_cast<size_t>(crop_w + 2 * kRand) * (crop_h + 2 * kRand) * 4);
    int padded_w = crop_w + 2 * kRand;
    int padded_h = crop_h + 2 * kRand;
    for (int row = 0; row < padded_h; ++row) {
        uint8_t* line = padded.data() + static_cast<size_t>(row) * padded_w * 4;
        for (int col = 0; col < padded_w; ++col) {
            line[col * 4 + 0] = bg[0];
            line[col * 4 + 1] = bg[1];
            line[col * 4 + 2] = bg[2];
            line[col * 4 + 3] = 255;
        }
    }
    for (int row = 0; row < crop_h; ++row) {
        std::memcpy(padded.data() + (static_cast<size_t>(row + kRand) * padded_w + kRand) * 4,
                    page.data() + static_cast<size_t>(row) * crop_w * 4,
                    static_cast<size_t>(crop_w) * 4);
    }

    if (scale != 1.0f) {
        out = ResampleBilinear(padded, padded_w, padded_h, pw, ph);
    } else {
        out = std::move(padded);
    }
    out_w = pw;
    out_h = ph;
    return true;
}

std::vector<std::array<std::string, 2>> ReadSegmentCrops(
    const std::vector<uint8_t>& bgra, int img_w, int img_h,
    const Bars& boxes, int token_y, int token_h, const CropReader& reader) {
    std::vector<std::array<std::string, 2>> readings(boxes.size());
    if (!reader) return readings;
    for (size_t i = 0; i < boxes.size(); ++i) {
        for (int scale_idx = 0; scale_idx < 2; ++scale_idx) {
            const float scale = (scale_idx == 0) ? 1.0f : 2.0f;
            std::vector<uint8_t> crop;
            int cw = 0;
            int ch = 0;
            if (!BuildIsolatedCrop(bgra, img_w, img_h, boxes[i].first, boxes[i].second,
                                   token_y, token_h, scale, crop, cw, ch)) {
                continue;
            }
            readings[i][scale_idx] = reader(crop, cw, ch);
            // The crop never reaches the disk and never outlives the reading:
            // the RAM law nulls buffers before they are released.
            if (!crop.empty()) {
                std::fill(crop.begin(), crop.end(), static_cast<uint8_t>(0));
            }
        }
    }
    return readings;
}

bool RereadFileNameName(const std::vector<std::string>& page_parts,
                        const std::vector<std::array<std::string, 2>>& readings,
                        const Bars& boxes, int token_y, int token_h,
                        bool (*is_name_shape)(const std::string&),
                        RereadName& out) {
    if (!is_name_shape) return false;
    if (boxes.empty() || boxes.size() != page_parts.size()) return false;
    if (readings.size() != boxes.size()) return false;

    // The page reading stands wherever the isolated reading confirms it; only a
    // contradiction sends the part to its two readings, and the first name-shaped
    // one wins - else the first reading of the crop, cleaned.
    std::vector<std::string> texts(page_parts.size());
    for (size_t i = 0; i < page_parts.size(); ++i) {
        const std::string seite = CleanWordAscii(page_parts[i]);
        const std::string erst = OhneEndung(CleanWordAscii(readings[i][0]));
        if (erst == seite) {
            texts[i] = seite;
            continue;
        }
        std::string gewaehlt;
        for (const std::string& roh : {readings[i][0], readings[i][1]}) {
            const std::string kandidat = OhneEndung(CleanWordAscii(roh));
            if (is_name_shape(kandidat)) {
                gewaehlt = kandidat;
                break;
            }
        }
        if (gewaehlt.empty()) gewaehlt = erst;
        texts[i] = gewaehlt;
    }

    // The unchanged rule: a run of at least two consecutive name-shaped parts.
    std::vector<int> run;
    std::vector<int> best;
    for (size_t i = 0; i <= texts.size(); ++i) {
        const bool shaped = (i < texts.size()) && is_name_shape(texts[i]);
        if (shaped) {
            run.push_back(static_cast<int>(i));
            continue;
        }
        if (run.size() >= 2 && run.size() > best.size()) best = run;
        run.clear();
    }
    if (best.empty()) return false;
    out.x = boxes[static_cast<size_t>(best.front())].first;
    out.y = token_y;
    out.w = boxes[static_cast<size_t>(best.back())].second - out.x;
    out.h = token_h;
    out.text.clear();
    for (size_t k = 0; k < best.size(); ++k) {
        if (k > 0) out.text += '_';
        out.text += texts[static_cast<size_t>(best[k])];
    }
    return out.w > 0;
}

// --------------------------------------------------------------------------- the selftest

namespace {

// The word shapes for the selftest, mirroring the reference's name-shape test
// (name_heuristics.is_name_shape_word) on the words the checks use: TitleCase
// with hyphen support - every hyphen piece starts upper ('Anna-Lena' shaped,
// 'Anni-lna' not) - and the abstract-suffix blocklist ('Bewerbung', 'Qndenliste'
// unshaped). The engine passes its own real test at the call site.
bool StubShape(const std::string& w) {
    if (w.size() < 3) return false;
    if (!std::isupper(static_cast<unsigned char>(w[0]))) return false;
    size_t stueck = 0;
    for (size_t i = 0; i <= w.size(); ++i) {
        const char c = (i < w.size()) ? w[i] : '-';
        if (c == '-') {
            if (i == stueck) return false;
            if (!std::isupper(static_cast<unsigned char>(w[stueck]))) return false;
            stueck = i + 1;
        } else if (i < w.size() && !std::isalpha(static_cast<unsigned char>(c))) {
            return false;
        }
    }
    static const char* const kSuffixe[] = {"ung", "heit", "keit", "schaft", "tion", "liste"};
    for (const char* suf : kSuffixe) {
        const size_t n = std::strlen(suf);
        if (w.size() >= n + 2 && w.compare(w.size() - n, n, suf) == 0) return false;
    }
    return true;
}


// A rendered separator-bar scene: a text line of letter stems, one underscore
// below it and a descender under a letter - the same shape the name rule's own
// selftest draws, measured with the same bar finder.
struct Szene {
    int w = 60;
    int h = 16;  // room for the two context rows above and below the word box
    std::vector<uint8_t> bgra;
    Bars bars;
};

Szene RenderBarScene() {
    Szene s;
    s.bgra.assign(static_cast<size_t>(s.w) * s.h * 4, 255);
    auto setze = [&](int row, int col) {
        uint8_t* p = s.bgra.data() + (static_cast<size_t>(row) * s.w + col) * 4;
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
    for (int col = 30; col < 38; ++col) setze(5, col);  // the underscore
    for (int row = 3; row < 6; ++row) {
        for (int col = 6; col < 9; ++col) setze(row, col);  // the 'g' with its descender
    }
    s.bars = FindSeparatorBars(s.bgra.data(), s.w, s.h, 0, 0, s.w, s.h);
    return s;
}

} // namespace

int RunSegmentRereadSelfTest() {
    // The box geometry: the parts sit between the measured bars.
    const Bars boxen = SegmentBoxes(741, 234, {{820, 826}, {901, 907}});
    if (boxen.size() != 3 || boxen[0] != std::make_pair(741, 820) ||
        boxen[1] != std::make_pair(827, 901) || boxen[2] != std::make_pair(908, 975)) {
        std::cerr << "[FAIL] segment boxes wrong\n";
        return 1;
    }

    // The rendered bar scene: the bar finder and the boxes agree.
    const Szene szene = RenderBarScene();
    if (szene.bars.size() != 1 || szene.bars[0] != std::make_pair(30, 37)) {
        std::cerr << "[FAIL] rendered bar scene measured wrong bars\n";
        return 2;
    }
    const Bars szene_boxen = SegmentBoxes(0, 60, szene.bars);
    if (szene_boxen.size() != 2 || szene_boxen[0] != std::make_pair(0, 30) ||
        szene_boxen[1] != std::make_pair(38, 60)) {
        std::cerr << "[FAIL] scene segment boxes wrong\n";
        return 3;
    }

    // The crop builder: the box, two context rows, a background margin of its own.
    std::vector<uint8_t> crop;
    int cw = 0;
    int ch = 0;
    if (!BuildIsolatedCrop(szene.bgra, szene.w, szene.h, szene_boxen[0].first,
                           szene_boxen[0].second, 2, 12, 1.0f, crop, cw, ch)) {
        std::cerr << "[FAIL] the crop builder refused a proven box\n";
        return 4;
    }
    if (cw != 70 || ch != 56) {
        std::cerr << "[FAIL] crop size wrong: " << cw << "x" << ch << "\n";
        return 5;
    }
    // The margin carries the background (255), the middle carries the picture:
    // the stem at picture row 3, column 4 sits at margin + row, margin + column.
    if (crop[0] != 255 || crop[1] != 255 || crop[2] != 255) {
        std::cerr << "[FAIL] crop margin is not the background\n";
        return 6;
    }
    if (crop[(static_cast<size_t>(20 + 3) * cw + 20 + 4) * 4] == 255) {
        std::cerr << "[FAIL] crop lost the picture rows\n";
        return 7;
    }

    // The 2x reading is the padded page at twice the size.
    std::vector<uint8_t> crop2;
    int cw2 = 0;
    int ch2 = 0;
    BuildIsolatedCrop(szene.bgra, szene.w, szene.h, szene_boxen[0].first,
                      szene_boxen[0].second, 2, 12, 2.0f, crop2, cw2, ch2);
    if (cw2 != 140 || ch2 != 112) {
        std::cerr << "[FAIL] 2x crop size wrong: " << cw2 << "x" << ch2 << "\n";
        return 8;
    }
    // A degenerate box is no reading, not a guess.
    if (BuildIsolatedCrop(szene.bgra, szene.w, szene.h, 40, 39, 2, 12, 1.0f, crop, cw, ch)) {
        std::cerr << "[FAIL] a degenerate box produced a crop\n";
        return 9;
    }

    // The reader hook: two readings per box, its own size first.
    struct ReaderAufruf {
        int w = 0;
        int h = 0;
    };
    std::vector<ReaderAufruf> aufrufe;
    auto leser = [&aufrufe](const std::vector<uint8_t>&, int w, int h) {
        aufrufe.push_back({w, h});
        return std::string();
    };
    const auto lesungen = ReadSegmentCrops(szene.bgra, szene.w, szene.h, szene_boxen,
                                           2, 12, leser);
    if (lesungen.size() != 2 || aufrufe.size() != 4) {
        std::cerr << "[FAIL] reader hook called the wrong number of times\n";
        return 10;
    }
    if (aufrufe[0].w != 70 || aufrufe[1].w != 140) {
        std::cerr << "[FAIL] reader hook scales in the wrong order\n";
        return 11;
    }

    // The rule over stub readings. The destroyed S18 shape: the page reading
    // destroyed 'Anja' and the isolated crop reads it back - the region covers
    // the name, anchored at the measured bars (the Python suite's S18 token).
    {
        const Bars s18_boxen = SegmentBoxes(741, 223, {{822, 828}, {860, 866}});
        if (s18_boxen.size() != 3 || s18_boxen[1].first != 829 || s18_boxen[2].second != 964) {
            std::cerr << "[FAIL] the S18 box geometry drifted\n";
            return 12;
        }
        const std::vector<std::string> teile = {"kJndenliste", "/nja", "Schroedeccw"};
        const std::vector<std::array<std::string, 2>> lesungen_stub = {
            {{"Qndenliste", "Qndenliste"}}, {{"Anja", "/nja"}}, {{"Schroedeccw", "Schroedeccw"}}};
        RereadName region;
        if (!RereadFileNameName(teile, lesungen_stub, s18_boxen, 242, 14, &StubShape, region)) {
            std::cerr << "[FAIL] the second reading closed no destroyed name\n";
            return 13;
        }
        if (region.x != 829 || region.w != 964 - 829 || region.text != "Anja_Schroedeccw" ||
            region.y != 242) {
            std::cerr << "[FAIL] region wrong: x=" << region.x << " w=" << region.w
                      << " text=" << region.text << "\n";
            return 14;
        }
    }

    // The page reading stands where the isolated reading confirms it - even
    // though the crop at twice its size misreads 'Bewerbung' as the name-shaped
    // 'Bewerbunq' ('Anni-lna' at its own size is no TitleCase name either, so
    // the 2x reading 'Anna-Lena' decides). The document word is not claimed;
    // the region starts behind the first bar.
    {
        const std::vector<std::string> teile = {"Bewerbung", "/nnb[ynR", "Fuchs.pdf"};
        const std::vector<std::array<std::string, 2>> lesungen_stub = {
            {{"Bewerbung", "Bewerbunq"}}, {{"Anni-lna", "Anna-Lena"}}, {{"Fuchs.pdf", "Fuchs.pdf"}}};
        RereadName region;
        if (!RereadFileNameName(teile, lesungen_stub, boxen, 166, 14, &StubShape, region)) {
            std::cerr << "[FAIL] the confirmed reading lost the name behind it\n";
            return 15;
        }
        if (region.x != 827 || region.w != 975 - 827 || region.text != "Anna-Lena_Fuchs") {
            std::cerr << "[FAIL] confirmed region wrong: x=" << region.x << " w=" << region.w
                      << " text=" << region.text << "\n";
            return 16;
        }
    }

    // A single name-shaped part is not a name: 'Protokoll_KW45.pdf' stays
    // readable ('Protokol|' cleans to 'Protokol', shaped, but alone).
    {
        const Bars eins = SegmentBoxes(741, 134, {{800, 806}});
        const std::vector<std::string> teile = {"Protokoll", "KW45.pdf"};
        const std::vector<std::array<std::string, 2>> lesungen_stub = {
            {{"Protokol|", "Protokol|"}}, {{"KW45.pdf", "KW45.pdf"}}};
        RereadName region;
        if (RereadFileNameName(teile, lesungen_stub, eins, 204, 14, &StubShape, region)) {
            std::cerr << "[FAIL] one name-shaped part became a name\n";
            return 17;
        }
    }

    // A document word contradicted at BOTH scales ('Bewerbunq') still yields no
    // region: one name-shaped part next to a date part is no run of two.
    {
        const Bars zwei = SegmentBoxes(741, 134, {{800, 806}});
        const std::vector<std::string> teile = {"Bewerbung", "KW45.pdf"};
        const std::vector<std::array<std::string, 2>> lesungen_stub = {
            {{"Bewerbunq", "Bewerbunq"}}, {{"KW45.pdf", "KW45.pdf"}}};
        RereadName region;
        if (RereadFileNameName(teile, lesungen_stub, zwei, 204, 14, &StubShape, region)) {
            std::cerr << "[FAIL] a document word became a name through a misread\n";
            return 18;
        }
    }

    // The guards: a reader who counts wrong and parts whose boxes cannot be
    // placed both leave the word untouched.
    {
        const std::vector<std::string> teile = {"kJndenliste", "/nja", "Schroedeccw"};
        const std::vector<std::array<std::string, 2>> zu_wenig = {
            {{"Anja", "Anja"}}, {{"Schroedeccw", "Schroedeccw"}}};
        RereadName region;
        if (RereadFileNameName(teile, zu_wenig, boxen, 242, 14, &StubShape, region)) {
            std::cerr << "[FAIL] a wrong reading count produced a region\n";
            return 19;
        }
        const Bars zwei = {{822, 828}};
        if (RereadFileNameName(teile, zu_wenig, zwei, 242, 14, &StubShape, region)) {
            std::cerr << "[FAIL] unprovable geometry produced a region\n";
            return 20;
        }
    }

    // A reading wrapped in recognizer garbage ('"Anja"' with quotes) closes the
    // name only because the cleaner strips the leading and trailing marks before
    // the shape test — the same printable-ASCII alphabet the fallback reader
    // prints. Without the cleaner the quoted reading stays unshaped and the
    // name survives.
    {
        const std::vector<std::string> teile = {"Kundenliste", "/nja", "Schroeder.pdf"};
        const std::vector<std::array<std::string, 2>> lesungen_stub = {
            {{"Kundenliste", "Kundenliste"}}, {{"\"Anja\"", "\"Anja\""}}, {{"Schroeder.pdf", "Schroeder.pdf"}}};
        RereadName region;
        if (!RereadFileNameName(teile, lesungen_stub, boxen, 242, 14, &StubShape, region)) {
            std::cerr << "[FAIL] the quoted reading closed no destroyed name\n";
            return 21;
        }
        if (region.x != 827 || region.w != 975 - 827 || region.text != "Anja_Schroeder") {
            std::cerr << "[FAIL] quoted region wrong: x=" << region.x << " w=" << region.w
                      << " text=" << region.text << "\n";
            return 22;
        }
    }

    std::cout << "[PASS] segment reread complete\n";
    return 0;
}

} // namespace privateshot::reread
