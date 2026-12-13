// Standalone benchmark driver for the PrivateShot native engine (no GUI).
// Usage: bench_eval.exe <jobs.tsv>
//   each line: <mode>\t<input>\t<output.json>
//   mode "img": load PNG/JPG via GDI+ -> ExtractTokensFromBGRA (Windows.Media.Ocr) -> ClassifyTokens
//   mode "tok": read token TSV (x y w h line block text) -> ClassifyTokens
//   mode "tok@<mask>[@<mask>]": like tok, then ApplyCategoryPolicy with each layer mask in turn
//   mode "need": read token TSV -> ClassifyTokens -> AssessDeepScanNeed (automatic deep-scan trigger decision)
//   mode "learn": read token TSV + "<input>.marks" (one manual box per line: comma-separated token ids)
//                 -> LearnFromUserRegionsAndSave. Requires PRIVATESHOT_HEURISTICS_PATH (never touches the real AppData DB).
//   mode "export": load PNG -> v3::RenderFinalStudioExport over the regions of "<output>.regions"
//                 (one per line: x y w h data_type style) -> writes <output.png> and "<output>.json"
//                 with the burned boxes exactly as the export saw them.
// Output JSON contains tokens + regions. User heuristics (AppData) are NOT loaded (deterministic).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <chrono>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "annotation_ops.h"
#include "privateshot_inference.h"
#include "name_in_filename.h"

using namespace privateshot;

static std::wstring Utf8ToW(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

static std::string JsonEsc(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o.push_back('\\'); o.push_back((char)c); }
        else if (c < 0x20) { char b[8]; snprintf(b, sizeof(b), "\\u%04x", c); o += b; }
        else o.push_back((char)c);
    }
    return o;
}

static bool LoadImageBGRA(const std::wstring& path, std::vector<uint8_t>& out, int& w, int& h) {
    Gdiplus::Bitmap bmp(path.c_str());
    if (bmp.GetLastStatus() != Gdiplus::Ok) return false;
    w = (int)bmp.GetWidth();
    h = (int)bmp.GetHeight();
    Gdiplus::Rect rc(0, 0, w, h);
    Gdiplus::BitmapData bd;
    if (bmp.LockBits(&rc, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) != Gdiplus::Ok) return false;
    out.resize((size_t)w * h * 4);
    for (int y = 0; y < h; ++y) {
        memcpy(out.data() + (size_t)y * w * 4, (uint8_t*)bd.Scan0 + (size_t)y * bd.Stride, (size_t)w * 4);
    }
    bmp.UnlockBits(&bd);
    return true;
}

// The measured separator bars of a token, written as "l:r;l:r".
//
// A malformed field is a MEASUREMENT error and has to end the run with the
// measurement's exit code - std::stoi would throw on "12:" and abort the
// process with exit code 3, which is neither a finding nor a measurement.
static bool ParseSepBars(const std::string& feld, std::vector<std::pair<int, int>>& out, std::string& fehler) {
    if (feld.empty()) { fehler = "leeres Trennerfeld"; return false; }
    size_t q = 0;
    while (true) {
        const size_t semi = feld.find(';', q);
        const std::string one = feld.substr(q, semi == std::string::npos ? std::string::npos : semi - q);
        const size_t colon = one.find(':');
        if (colon == std::string::npos || colon == 0 || colon + 1 >= one.size()) {
            fehler = "Trennerpaar 'links:rechts' erwartet";
            return false;
        }
        for (size_t i = 0; i < one.size(); ++i) {
            if (i != colon && (one[i] < '0' || one[i] > '9')) {
                fehler = "nur Ziffern im Trennerpaar erlaubt";
                return false;
            }
        }
        const long links = std::strtol(one.substr(0, colon).c_str(), nullptr, 10);
        const long rechts = std::strtol(one.substr(colon + 1).c_str(), nullptr, 10);
        if (links < 0 || rechts > 1000000) { fehler = "Trenner ausserhalb des Bildbereichs"; return false; }
        if (links >= rechts) { fehler = "das linke Ende muss kleiner sein als das rechte"; return false; }
        out.emplace_back((int)links, (int)rechts);
        if (semi == std::string::npos) break;
        q = semi + 1;
        if (q >= feld.size()) { fehler = "leeres Trennerpaar am Ende"; return false; }
    }
    return true;
}

static bool LoadTokTsv(const std::string& path, std::vector<PS_Token>& toks, std::string& fehler) {
    std::ifstream ifs(path, std::ios::binary);
    std::string line;
    while (std::getline(ifs, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        std::vector<std::string> f;
        size_t p = 0;
        for (int k = 0; k < 6; ++k) {
            size_t q = line.find('\t', p);
            if (q == std::string::npos) break;
            f.push_back(line.substr(p, q - p));
            p = q + 1;
        }
        if (f.size() < 6) continue;
        PS_Token t{};
        t.id = (int)toks.size();
        t.x = std::stoi(f[0]); t.y = std::stoi(f[1]); t.w = std::stoi(f[2]); t.h = std::stoi(f[3]);
        t.line_id = std::stoi(f[4]); t.block_id = std::stoi(f[5]);
        t.text = line.substr(p);
        // An optional 7th field carries the measured separator bars as "l:r;l:r", so
        // the sub-token geometry can be driven headlessly: the bars come from pixels
        // in the image modes and cannot be reconstructed from a token file.
        const size_t bar_pos = t.text.rfind('\t');
        if (bar_pos != std::string::npos) {
            const std::string bars = t.text.substr(bar_pos + 1);
            // Only digits, colons and semicolons make it a bar list. Any other
            // character means the field belongs to the text and stays there.
            if (!bars.empty() && bars.find_first_not_of("0123456789:;") == std::string::npos) {
                std::vector<std::pair<int, int>> gemessen;
                if (!ParseSepBars(bars, gemessen, fehler)) return false;
                t.sep_bars = gemessen;
                t.text = t.text.substr(0, bar_pos);
            }
        }
        t.confidence = 0.96f;
        toks.push_back(t);
    }
    return true;
}

// One region per line: x y w h data_type style - the fields of the box as the
// editor holds it. A malformed line is a measurement error, never a skipped
// region: a gate over fewer boxes than it wrote would judge a geometry that
// never existed.
static bool LoadExportRegions(const std::string& path, std::vector<PS_Region>& regs, std::string& fehler) {
    std::ifstream f(path, std::ios::binary);
    if (!f) { fehler = "cannot open " + path; return false; }
    std::string line;
    int nr = 0;
    while (std::getline(f, line)) {
        ++nr;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        std::istringstream ls(line);
        long v[4] = {0, 0, 0, 0};
        for (int k = 0; k < 4; ++k) {
            std::string feld;
            if (!(ls >> feld) || feld.find_first_not_of("-0123456789") != std::string::npos) {
                fehler = "line " + std::to_string(nr) + ": expected x y w h";
                return false;
            }
            v[k] = std::strtol(feld.c_str(), nullptr, 10);
            if (v[k] < -100000 || v[k] > 1000000) { fehler = "line " + std::to_string(nr) + ": value out of range"; return false; }
        }
        PS_Region r{};
        if (!(ls >> r.data_type >> r.redaction_style)) {
            fehler = "line " + std::to_string(nr) + ": expected data_type and style";
            return false;
        }
        std::string rest;
        if (ls >> rest) { fehler = "line " + std::to_string(nr) + ": unexpected field " + rest; return false; }
        if (v[2] <= 0 || v[3] <= 0) { fehler = "line " + std::to_string(nr) + ": empty box"; return false; }
        r.id = (int)regs.size();
        r.x = (int)v[0]; r.y = (int)v[1]; r.w = (int)v[2]; r.h = (int)v[3];
        r.action = "REDACT"; r.confidence = 1.0f; r.user_overridden = true;
        regs.push_back(r);
    }
    return true;
}

static bool SaveBgraPng(const std::wstring& path, const std::vector<uint8_t>& bgra, int w, int h) {
    // The Bitmap wraps the caller's rows without copying them, so it lives inside this call.
    Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppARGB, const_cast<uint8_t*>(bgra.data()));
    if (bmp.GetLastStatus() != Gdiplus::Ok) return false;
    UINT anzahl = 0, groesse = 0;
    if (Gdiplus::GetImageEncodersSize(&anzahl, &groesse) != Gdiplus::Ok || groesse == 0) return false;
    std::vector<uint8_t> puffer(groesse);
    auto* formate = reinterpret_cast<Gdiplus::ImageCodecInfo*>(puffer.data());
    if (Gdiplus::GetImageEncoders(anzahl, groesse, formate) != Gdiplus::Ok) return false;
    for (UINT i = 0; i < anzahl; ++i) {
        if (formate[i].MimeType != nullptr && wcscmp(formate[i].MimeType, L"image/png") == 0) {
            return bmp.Save(path.c_str(), &formate[i].Clsid, nullptr) == Gdiplus::Ok;
        }
    }
    return false;
}

int main(int argc, char** argv) {
    if (argc < 2) { std::cerr << "usage: bench_eval jobs.tsv\n"; return 1; }
    InferenceEngine eng;
    // Heuristics are loaded only on request and only from an isolated file (never from the real AppData DB)
    wchar_t iso_p[MAX_PATH], load_f[8];
    bool load_heur = GetEnvironmentVariableW(L"PRIVATESHOT_BENCH_LOAD_HEURISTICS", load_f, 8) > 0 &&
                     GetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", iso_p, MAX_PATH) > 0;
    if (!eng.InitializeFromEmbeddedResources(8, load_heur)) { std::cerr << "init failed\n"; return 2; }
    std::cerr << "ner_loaded=" << eng.GetResourceInfo().ner_mbert_loaded << "\n";
    // The file-name rule's own table used to run only from the GUI app's --selftest,
    // so a headless node never proved it. Every bench run proves it now.
    if (privateshot::RunFileNameNameSelfTest() != 0) { std::cerr << "file-name self-test failed\n"; return 4; }
    std::ifstream jobs(argv[1], std::ios::binary);
    // A job list that cannot be opened used to end the run with exit 0 and no output at
    // all. A measurement that never happened is not a clean result.
    if (!jobs) { std::cerr << "job list unreadable: " << argv[1] << "\n"; return 2; }
    std::string line;
    while (std::getline(jobs, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        size_t a = line.find('\t'), b = line.find('\t', a + 1);
        if (a == std::string::npos || b == std::string::npos) continue;
        std::string mode = line.substr(0, a), in = line.substr(a + 1, b - a - 1), out = line.substr(b + 1);
        // The layer mask belongs to "tok" alone. Without this check 'img@63' is not an image job
        // but a PNG handed to the token reader, which ends the process instead of the job.
        if (mode != "learn" && mode != "img" && mode != "s1dump_img" && mode != "s1dump_tok" && mode != "tok" &&
            mode != "need" && mode != "export" && mode.rfind("tok@", 0) != 0) {
            std::cerr << "unknown mode '" << mode << "', line skipped: " << line << "\n";
            continue;
        }
        std::vector<PS_Token> toks;
        if (mode == "learn") {
            wchar_t envp[MAX_PATH];
            if (GetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", envp, MAX_PATH) == 0) {
                std::cerr << "learn mode refused: PRIVATESHOT_HEURISTICS_PATH is not set\n";
                return 3;
            }
            std::string fehler;
            if (!LoadTokTsv(in, toks, fehler)) {
                std::cerr << "token file invalid: " << fehler << "\n";
                return 2;
            }
            std::vector<PS_Region> marks;
            std::ifstream mf(in + ".marks", std::ios::binary);
            std::string ml;
            while (std::getline(mf, ml)) {
                if (!ml.empty() && ml.back() == '\r') ml.pop_back();
                if (ml.empty()) continue;
                PS_Region r{};
                std::stringstream ss(ml);
                std::string item;
                int x1 = INT_MAX, y1 = INT_MAX, x2 = 0, y2 = 0;
                while (std::getline(ss, item, ',')) {
                    int ti = std::stoi(item);
                    if (ti < 0 || ti >= (int)toks.size()) continue;
                    r.token_ids.push_back(ti);
                    x1 = std::min(x1, toks[ti].x); y1 = std::min(y1, toks[ti].y);
                    x2 = std::max(x2, toks[ti].x2()); y2 = std::max(y2, toks[ti].y2());
                }
                if (r.token_ids.empty()) continue;
                r.id = (int)marks.size(); r.x = x1; r.y = y1; r.w = x2 - x1; r.h = y2 - y1;
                r.data_type = "MANUAL_REDACTION"; r.action = "REDACT"; r.confidence = 1.0f;
                r.reason = "Manuell markiert"; r.user_overridden = true;
                marks.push_back(r);
            }
            int new_rx = 0; bool updated = false;
            bool ok = eng.LearnFromUserRegionsAndSave(marks, toks, new_rx, updated);
            std::ofstream o(Utf8ToW(out), std::ios::binary);
            o << "{\"ok\":" << (ok ? "true" : "false") << ",\"marks\":" << marks.size() << ",\"new_rules\":" << new_rx
              << ",\"rules_updated\":" << (updated ? "true" : "false") << "}\n";
            std::cerr << "learned " << out << " marks=" << marks.size() << " new_rules=" << new_rx << "\n";
            continue;
        }
        if (mode == "export") {
            std::vector<uint8_t> bgra; int w = 0, h = 0;
            if (!LoadImageBGRA(Utf8ToW(in), bgra, w, h)) { std::cerr << "load fail " << in << "\n"; return 2; }
            std::vector<PS_Region> regs;
            std::string fehler;
            if (!LoadExportRegions(out + ".regions", regs, fehler)) {
                std::cerr << "region file invalid: " << fehler << "\n";
                return 2;
            }
            const std::vector<v2::Box> boxes = v2::BuildEffectBoxes(regs, w, h, bgra);
            std::vector<uint8_t> exported; int ow = 0, oh = 0;
            const bool ok = v3::RenderFinalStudioExport(bgra, w, h, regs, {}, v3::CropRect{}, exported, ow, oh) &&
                            SaveBgraPng(Utf8ToW(out), exported, ow, oh);
            std::ofstream o(Utf8ToW(out + ".json"), std::ios::binary);
            o << "{\"ok\":" << (ok ? "true" : "false") << ",\"w\":" << w << ",\"h\":" << h << ",\"out_w\":" << ow
              << ",\"out_h\":" << oh << ",\"boxes\":[";
            for (size_t i = 0; i < boxes.size(); ++i) {
                const auto& b = boxes[i];
                std::string why;
                const bool verify = ok && v2::VerifyBurnedBox(bgra, exported, w, h, b, why);
                o << (i ? "," : "") << "{\"x\":" << b.x << ",\"y\":" << b.y << ",\"w\":" << b.w << ",\"h\":" << b.h
                  << ",\"style\":\"" << v2::StyleToken(b.style) << "\",\"verify\":" << (verify ? "true" : "false")
                  << ",\"why\":\"" << JsonEsc(why) << "\"}";
            }
            o << "]}\n";
            if (!ok) { std::cerr << "export failed " << out << "\n"; return 2; }
            std::cerr << "export " << out << " boxes=" << boxes.size() << "\n";
            continue;
        }
        auto t0 = std::chrono::steady_clock::now();
        if (mode == "img" || mode == "s1dump_img") {
            std::vector<uint8_t> bgra; int w = 0, h = 0;
            if (!LoadImageBGRA(Utf8ToW(in), bgra, w, h)) { std::cerr << "load fail " << in << "\n"; continue; }
            toks = eng.ExtractTokensFromBGRA(bgra, w, h);
        } else {
            std::string fehler;
            if (!LoadTokTsv(in, toks, fehler)) {
                std::cerr << "token file invalid: " << fehler << "\n";
                return 2;
            }
        }
        auto t1 = std::chrono::steady_clock::now();
        if (mode == "s1dump_img" || mode == "s1dump_tok") {
            auto samples = eng.ExtractS1Candidates(toks);
            auto t2 = std::chrono::steady_clock::now();
            std::ofstream o(Utf8ToW(out), std::ios::binary);
            o << "{\"ocr_ms\":" << std::chrono::duration<double, std::milli>(t1 - t0).count()
              << ",\"cls_ms\":" << std::chrono::duration<double, std::milli>(t2 - t1).count() << ",\"samples\":[";
            for (size_t i = 0; i < samples.size(); ++i) {
                const auto& s = samples[i];
                if (i) o << ",";
                o << "{\"x\":" << s.x << ",\"y\":" << s.y << ",\"w\":" << s.w << ",\"h\":" << s.h
                  << ",\"text\":\"" << JsonEsc(s.text) << "\",\"stage_kind\":\"" << JsonEsc(s.stage_kind)
                  << "\",\"raw_per\":" << s.raw_per << ",\"orgloc\":" << s.orgloc
                  << ",\"z0\":" << s.z0 << ",\"z_delta\":" << s.z_delta << ",\"prob\":" << s.prob
                  << ",\"phi\":[";
                for (int j = 0; j < 24; ++j) {
                    if (j) o << ",";
                    o << s.phi[j];
                }
                o << "]}";
            }
            o << "]}\n";
            std::cerr << "s1dump " << out << " toks=" << toks.size() << " samples=" << samples.size() << "\n";
            continue;
        }
        // The IP layer is gated in the detector itself, so the job mask decides it before the tokens
        // are classified - the same way the app switches the layer on.
        unsigned job_mask = 0;
        bool has_mask = false;
        if (mode.rfind("tok@", 0) == 0) {
            std::stringstream ms(mode.substr(4));
            std::string item;
            if (std::getline(ms, item, '@')) {
                job_mask = static_cast<unsigned>(std::stoul(item));
                has_mask = true;
            }
        }
        eng.SetIpProtectionEnabled(has_mask && (job_mask & PS_CAT_IP) != 0);
        auto regs = eng.ClassifyTokens(toks);
        if (has_mask) {
            std::stringstream ms(mode.substr(4));
            std::string item;
            while (std::getline(ms, item, '@')) InferenceEngine::ApplyCategoryPolicy(regs, static_cast<unsigned>(std::stoul(item)));
        }
        if (mode == "need") {
            PS_DeepScanNeed need = eng.AssessDeepScanNeed(toks, regs);
            std::ofstream o(Utf8ToW(out), std::ios::binary);
            o << "{\"review_regions\":" << need.review_regions << ",\"open_number_runs\":" << need.open_number_runs
              << ",\"model_available\":" << (need.model_available ? "true" : "false")
              << ",\"would_start\":" << ((need.review_regions > 0 || need.open_number_runs > 0) ? "true" : "false") << "}\n";
            continue;
        }
        auto t2 = std::chrono::steady_clock::now();
        std::ofstream o(Utf8ToW(out), std::ios::binary);
        o << "{\"ocr_ms\":" << std::chrono::duration<double, std::milli>(t1 - t0).count()
          << ",\"cls_ms\":" << std::chrono::duration<double, std::milli>(t2 - t1).count() << ",\"tokens\":[";
        for (size_t i = 0; i < toks.size(); ++i) {
            const auto& t = toks[i];
            if (i) o << ",";
            o << "[" << t.x << "," << t.y << "," << t.w << "," << t.h << "," << t.line_id << "," << t.block_id << ",\"" << JsonEsc(t.text) << "\"]";
        }
        o << "],\"regions\":[";
        for (size_t i = 0; i < regs.size(); ++i) {
            const auto& r = regs[i];
            if (i) o << ",";
            o << "{\"x\":" << r.x << ",\"y\":" << r.y << ",\"w\":" << r.w << ",\"h\":" << r.h
              << ",\"text\":\"" << JsonEsc(r.text) << "\",\"type\":\"" << r.data_type
              << "\",\"data_type\":\"" << r.data_type << "\",\"action\":\"" << r.action
              << "\",\"conf\":" << r.confidence << ",\"confidence\":" << r.confidence
              << ",\"reason\":\"" << JsonEsc(r.reason) << "\",\"tok\":[";
            for (size_t k = 0; k < r.token_ids.size(); ++k) { if (k) o << ","; o << r.token_ids[k]; }
            o << "]}";
        }
        o << "]}\n";
        std::cerr << "done " << out << " toks=" << toks.size() << " regs=" << regs.size() << "\n";
    }
    return 0;
}
