#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <ole2.h>
#include <shlobj.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <gdiplus.h>

#include "file_guard_ui.h"
#include "export_policy.h"
#include "ui_text.h"
#include "ui_strings.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwctype>

namespace privateshot {
namespace guard_ui {

namespace {

enum HoverZones : int {
    HZ_NONE = 0,
    HZ_REFRESH_DRIVES = 1,
    HZ_ADD_FOLDER = 2,
    HZ_LIVE_TOGGLE = 3,
    HZ_SCAN_START = 4,
    HZ_SCAN_STOP = 5,
    HZ_CLEAR_RESOLVED = 6,
    HZ_PAGE_PREV = 7,
    HZ_PAGE_NEXT = 8,
    HZ_ACT_EDIT = 9,
    HZ_ACT_REPLACE = 10,
    HZ_ACT_DELETE = 11,
    HZ_ACT_IGNORE = 12,
    HZ_DIAG_TOGGLE = 13,
    HZ_IGNORE_ALL = 14,
    HZ_PREVIEW_MODE = 15,
    HZ_MID_SCROLL_THUMB = 16,
    HZ_MID_SCROLL_TRACK = 17,
    HZ_ROOTS_SCROLL_THUMB = 18,
    HZ_ROOTS_SCROLL_TRACK = 19,
    HZ_ACT_EXCLUDE_FOLDER = 20,
    HZ_DRIVE_ITEM = 100,
    HZ_ROOT_REMOVE = 200,
    HZ_FINDING_CARD = 300,
    HZ_FILTER_MODE = 400,
    HZ_EXCLUDED_REMOVE = 500,
};

bool PtInRectF(const Gdiplus::RectF& r, float x, float y) {
    return r.Width > 0.5f && r.Height > 0.5f &&
           x >= r.X && x <= (r.X + r.Width) &&
           y >= r.Y && y <= (r.Y + r.Height);
}

void AddRoundRectPath(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    float d = std::min({r * 2.0f, w, h});
    if (d <= 0.5f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void FillRRect(Gdiplus::Graphics& gr, const Gdiplus::RectF& rc, float r, const Gdiplus::Color& col) {
    if (rc.Width <= 0.5f || rc.Height <= 0.5f) return;
    Gdiplus::GraphicsPath p;
    AddRoundRectPath(p, rc.X, rc.Y, rc.Width, rc.Height, r);
    Gdiplus::SolidBrush br(col);
    gr.FillPath(&br, &p);
}

void DrawRRect(Gdiplus::Graphics& gr, const Gdiplus::RectF& rc, float r, const Gdiplus::Color& col, float pen_w = 1.0f) {
    if (rc.Width <= 0.5f || rc.Height <= 0.5f) return;
    Gdiplus::GraphicsPath p;
    AddRoundRectPath(p, rc.X, rc.Y, rc.Width, rc.Height, r);
    Gdiplus::Pen pen(col, pen_w);
    gr.DrawPath(&pen, &p);
}

Gdiplus::Color AlphaTint(uint32_t argb, BYTE alpha) {
    return Gdiplus::Color(
        alpha,
        static_cast<BYTE>((argb >> 16) & 0xFF),
        static_cast<BYTE>((argb >> 8) & 0xFF),
        static_cast<BYTE>(argb & 0xFF)
    );
}

std::wstring NormPathKey(const std::wstring& in) {
    std::wstring s;
    s.reserve(in.size());
    for (wchar_t ch : in) {
        wchar_t c = (ch == L'/') ? L'\\' : static_cast<wchar_t>(std::towlower(ch));
        s.push_back(c);
    }
    while (s.size() > 2 && s.back() == L'\\') {
        s.pop_back();
    }
    if (s.size() == 3 && s[1] == L':' && s[2] == L'\\') {
        s.pop_back();
    }
    return s;
}

std::wstring FormatFileTimeDE(const FILETIME& ft) {
    if (ft.dwLowDateTime == 0 && ft.dwHighDateTime == 0) {
        return L"\u2014";
    }
    SYSTEMTIME utc{}, loc{};
    if (!FileTimeToSystemTime(&ft, &utc)) return L"\u2014";
    if (!SystemTimeToTzSpecificLocalTime(nullptr, &utc, &loc)) {
        loc = utc;
    }
    wchar_t buf[48];
    swprintf_s(buf, L"%02u.%02u.%04u %02u:%02u", loc.wDay, loc.wMonth, loc.wYear, loc.wHour, loc.wMinute);
    return buf;
}

std::wstring FormatFileSizeCompact(uint64_t bytes) {
    wchar_t buf[48];
    if (bytes < 1024ULL) {
        swprintf_s(buf, L"%llu B", static_cast<unsigned long long>(bytes));
    } else if (bytes < 1024ULL * 1024ULL) {
        swprintf_s(buf, L"%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        swprintf_s(buf, L"%.2f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    }
    return buf;
}

std::wstring ExtractParentFolder(const std::wstring& full_path) {
    size_t pos = full_path.find_last_of(L"\\/");
    if (pos == std::wstring::npos) return L"";
    if (pos == 2 && full_path.size() >= 3 && full_path[1] == L':') {
        return full_path.substr(0, 3);
    }
    return full_path.substr(0, pos);
}

bool IsBareDriveRootPath(const std::wstring& dir) {
    std::wstring s = dir;
    if (s.rfind(L"\\\\?\\", 0) == 0) {
        s = s.substr(4);
    }
    while (s.size() > 2 && (s.back() == L'\\' || s.back() == L'/')) {
        s.pop_back();
    }
    return (s.size() == 2 && std::iswalpha(s[0]) && s[1] == L':');
}

std::wstring ExtractLeafName(const std::wstring& path) {
    if (path.empty()) return L"";
    std::wstring s = path;
    while (s.size() > 3 && (s.back() == L'\\' || s.back() == L'/')) {
        s.pop_back();
    }
    size_t pos = s.find_last_of(L"\\/");
    if (pos == std::wstring::npos || pos + 1 >= s.size()) return s;
    return s.substr(pos + 1);
}

const wchar_t* FilterModeDisplayNameDE(privateshot::guard::GuardFilterMode mode) {
    switch (mode) {
    case privateshot::guard::GuardFilterMode::CONTEXT_GDPR:  return L"DSGVO-Kontext";
    case privateshot::guard::GuardFilterMode::HARD_PII_ONLY: return L"Harte Daten";
    default:                                                 return L"Alle";
    }
}

const wchar_t* FindingContextBadge(
    const privateshot::guard::GuardFinding& f,
    const GuardThemePalette& t,
    uint32_t& out_col,
    bool& out_muted
) {
    out_muted = false;
    if (f.has_hard_pii && f.name_count > 0) {
        out_col = t.primary_bg;
        return L"Ganzdatei-DSGVO";
    }
    if (f.has_hard_pii) {
        out_col = t.redact_col;
        return L"Bank/Kontakt";
    }
    if (f.has_doc_keywords) {
        out_col = t.review_col;
        return L"Beleg-Kontext";
    }
    if (f.has_whole_file_context) {
        out_col = t.primary_bg;
        return L"DSGVO-Kontext";
    }
    out_col = t.text_muted;
    out_muted = true;
    return L"Nur Einzelname";
}

const wchar_t* KindBadgeLabel(privateshot::guard::GuardFileKind k) {
    switch (k) {
    case privateshot::guard::GuardFileKind::PDF: return L"PDF";
    case privateshot::guard::GuardFileKind::MSG: return L"OUTLOOK .MSG";
    case privateshot::guard::GuardFileKind::EML: return L".EML";
    default: return L"BILD";
    }
}

const wchar_t* KindLongLabel(privateshot::guard::GuardFileKind k) {
    switch (k) {
    case privateshot::guard::GuardFileKind::PDF: return L"PDF-Dokument";
    case privateshot::guard::GuardFileKind::MSG: return L"Outlook-Nachricht (.msg)";
    case privateshot::guard::GuardFileKind::EML: return L"E-Mail-Nachricht (.eml)";
    default: return L"Bilddatei";
    }
}

uint32_t KindBadgeColor(privateshot::guard::GuardFileKind k, const GuardThemePalette& t) {
    switch (k) {
    case privateshot::guard::GuardFileKind::PDF:
        return t.dark_mode ? 0xFFF87171 : 0xFFB91C1C;
    case privateshot::guard::GuardFileKind::MSG:
        return t.dark_mode ? 0xFF60A5FA : 0xFF1E3A5F;
    case privateshot::guard::GuardFileKind::EML:
        return t.dark_mode ? 0xFF38BDF8 : 0xFF0F766E;
    default:
        return t.primary_bg;
    }
}

const wchar_t* StatusBadgeLabel(privateshot::guard::GuardItemStatus st) {
    switch (st) {
    case privateshot::guard::GuardItemStatus::REDACTED_REPLACED: return L"\u2713 Ersetzt";
    case privateshot::guard::GuardItemStatus::COPY_CREATED:      return L"Kopie erstellt";
    case privateshot::guard::GuardItemStatus::IGNORED:           return L"Ignoriert";
    case privateshot::guard::GuardItemStatus::DELETED:           return L"Gel\u00F6scht";
    case privateshot::guard::GuardItemStatus::ERROR_STATE:       return L"Fehler";
    default:                                                     return L"Offen";
    }
}

uint32_t StatusBadgeColor(const privateshot::guard::GuardFinding& f, const GuardThemePalette& t) {
    switch (f.status) {
    case privateshot::guard::GuardItemStatus::REDACTED_REPLACED: return t.safe_col;
    case privateshot::guard::GuardItemStatus::COPY_CREATED:      return t.safe_col;
    case privateshot::guard::GuardItemStatus::IGNORED:           return t.text_muted;
    case privateshot::guard::GuardItemStatus::DELETED:           return t.text_muted;
    case privateshot::guard::GuardItemStatus::ERROR_STATE:       return t.redact_col;
    default:
        return (f.total_redact > 0) ? t.redact_col : t.review_col;
    }
}

// What a redacted copy of this finding cannot carry over; empty when every page and attachment was checked
std::wstring TruncationNote(const privateshot::guard::GuardFinding& f) {
    if (f.pages_not_checked <= 0 && f.export_complete) return std::wstring();
    return L"\u26A0 Nicht gepr\u00FCft: " + std::to_wstring(f.pages_not_checked) +
           L" Seite(n) / Anh\u00E4nge (z. B. Anh\u00E4nge, die weder Bild noch PDF sind, oder Seiten \u00FCber das Pr\u00FCflimit). "
           L"Diese Inhalte fehlen in der geschw\u00E4rzten Fassung.";
}

void ZeroStringContents(std::string& s) {
    if (!s.empty()) {
        RtlSecureZeroMemory(&s[0], s.size());
        s.clear();
    }
}

void TruncateRegionTextInPlace(std::string& s, size_t max_codepoints) {
    if (s.empty()) return;
    size_t i = 0;
    size_t cp_count = 0;
    while (i < s.size() && cp_count < max_codepoints) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        size_t adv = 1;
        if ((c & 0x80) == 0) adv = 1;
        else if ((c & 0xE0) == 0xC0) adv = 2;
        else if ((c & 0xF0) == 0xE0) adv = 3;
        else if ((c & 0xF8) == 0xF0) adv = 4;
        if (i + adv > s.size()) break;
        i += adv;
        ++cp_count;
    }
    if (i < s.size()) {
        std::string shortened = s.substr(0, i) + "\xE2\x80\xA6";
        ZeroStringContents(s);
        s = std::move(shortened);
    }
}

std::wstring Utf8ToWideClean(const std::string& s) {
    if (s.empty()) return L"";
    int wlen = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (wlen <= 0) return L"";
    std::wstring w(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &w[0], wlen);
    std::wstring out;
    out.reserve(w.size());
    bool prev_space = false;
    for (wchar_t ch : w) {
        if (ch == L'\r' || ch == L'\n' || ch == L'\t' || ch == L' ') {
            if (!prev_space && !out.empty()) {
                out.push_back(L' ');
                prev_space = true;
            }
        } else if (ch >= 0x20) {
            out.push_back(ch);
            prev_space = false;
        }
    }
    while (!out.empty() && out.back() == L' ') out.pop_back();
    if (!w.empty()) {
        RtlSecureZeroMemory(&w[0], w.size() * sizeof(wchar_t));
    }
    return out;
}

const wchar_t* RegionTypeShortDE(const std::string& dt) {
    if (dt == "FULL_NAME") return L"Name";
    if (dt == "AMBIGUOUS_NAME") return L"Name?";
    if (dt == "EMAIL") return L"E-Mail";
    if (dt == "PHONE_NUMBER") return L"Telefon";
    if (dt == "IBAN_ACCOUNT") return L"IBAN";
    if (dt == "CREDIT_CARD") return L"Kreditkarte";
    if (dt == "SSN_TAX_ID") return L"Steuer-ID";
    if (dt == "API_KEY_SECRET") return L"Secret";
    if (dt == "STREET_ADDRESS") return L"Adresse";
    if (dt == "DATE_OF_BIRTH") return L"Geburtsdatum";
    if (dt == "CUSTOM_PATTERN_REGEX") return L"Code-Muster";
    if (dt == "MANUAL_REDACTION" || dt == "LEARNED_MANUAL_BOX") return L"Manuell";
    return L"PII";
}

void DrawShieldIcon(Gdiplus::Graphics& gr, float cx, float cy, float sz, const Gdiplus::Color& col) {
    float r = sz * 0.5f;
    Gdiplus::Pen pen(col, std::max(1.6f, sz * 0.11f));
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    pen.SetLineCap(Gdiplus::LineCapRound, Gdiplus::LineCapRound, Gdiplus::DashCapRound);
    Gdiplus::PointF pts[6] = {
        {cx, cy - r * 0.92f},
        {cx + r * 0.82f, cy - r * 0.54f},
        {cx + r * 0.70f, cy + r * 0.30f},
        {cx, cy + r * 0.92f},
        {cx - r * 0.70f, cy + r * 0.30f},
        {cx - r * 0.82f, cy - r * 0.54f}
    };
    gr.DrawPolygon(&pen, pts, 6);
    gr.DrawLine(&pen, cx - r * 0.32f, cy + r * 0.02f, cx - r * 0.06f, cy + r * 0.30f);
    gr.DrawLine(&pen, cx - r * 0.06f, cy + r * 0.30f, cx + r * 0.38f, cy - r * 0.24f);
}

void DrawFolderPlusIcon(Gdiplus::Graphics& gr, float cx, float cy, float sz, const Gdiplus::Color& col) {
    float r = sz * 0.5f;
    Gdiplus::Pen pen(col, std::max(1.5f, sz * 0.11f));
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    pen.SetLineCap(Gdiplus::LineCapRound, Gdiplus::LineCapRound, Gdiplus::DashCapRound);
    Gdiplus::PointF pts[6] = {
        {cx - r * 0.88f, cy - r * 0.62f},
        {cx - r * 0.18f, cy - r * 0.62f},
        {cx + r * 0.06f, cy - r * 0.36f},
        {cx + r * 0.88f, cy - r * 0.36f},
        {cx + r * 0.88f, cy + r * 0.68f},
        {cx - r * 0.88f, cy + r * 0.68f}
    };
    gr.DrawPolygon(&pen, pts, 6);
    gr.DrawLine(&pen, cx, cy - r * 0.06f, cx, cy + r * 0.42f);
    gr.DrawLine(&pen, cx - r * 0.24f, cy + r * 0.18f, cx + r * 0.24f, cy + r * 0.18f);
}

} // namespace

FileGuardView::FileGuardView() = default;

FileGuardView::~FileGuardView() {
    Shutdown();
}

void FileGuardView::Initialize(
    InferenceEngine* eng,
    HWND main_hwnd,
    UINT notify_msg,
    unsigned category_mask,
    OpenEditorFn open_editor_cb
) {
    eng_ = eng;
    hwnd_ = main_hwnd;
    category_mask_ = category_mask;
    open_editor_cb_ = std::move(open_editor_cb);
    if (!eng_ || !hwnd_) return;

    controller_.Initialize(eng_, hwnd_, notify_msg, category_mask_);
    initialized_ = true;
    RefreshFromController(true);
}

void FileGuardView::SetDiagPipeCallbacks(ToggleDiagPipeFn toggle_cb, QueryDiagPipeStatusFn status_cb) {
    diag_toggle_cb_ = std::move(toggle_cb);
    diag_status_cb_ = std::move(status_cb);
}

void FileGuardView::Shutdown() {
    WipePreviewRam();
    if (initialized_) {
        controller_.Shutdown();
        initialized_ = false;
    }
    ClearActiveEditorSession();
}

void FileGuardView::SetCategoryMask(unsigned category_mask) {
    const unsigned prev_mask = category_mask_;
    category_mask_ = category_mask;
    if (!initialized_) return;
    controller_.SetCategoryMask(category_mask_);
    // The regions of the preview were read under the judgement of then. The IP layer is gated
    // in the detector - switched on, there is no parked verdict to restore, the literal was
    // never found - and a learning step, a merged pack or a reset changes what the detector
    // says. Parking and restoring cannot stand in for that reading: the preview is dropped
    // and, with the tab open, read again. One of the six layers only parks and restores.
    const bool ip_layer_changed = ((prev_mask ^ category_mask_) & PS_CAT_IP) != 0;
    const bool judgement_moved = eng_ != nullptr && preview_judgement_ != eng_->JudgementGeneration();
    if (ip_layer_changed || judgement_moved) {
        WipePreviewRam();
        if (active_tab_is_guard_) LoadPreviewForSelection();
        return;
    }
    if (!preview_regions_.empty()) {
        InferenceEngine::ApplyCategoryPolicy(preview_regions_, category_mask_);
        preview_mask_ = category_mask_;
    }
}

void FileGuardView::SetGuardTabActive(bool active) {
    if (active_tab_is_guard_ == active) return;
    active_tab_is_guard_ = active;
    hover_zone_ = HZ_NONE;
    hover_index_ = -1;
    hover_uid_ = 0;
    if (dragging_mid_scroll_ || dragging_roots_scroll_) {
        dragging_mid_scroll_ = false;
        dragging_roots_scroll_ = false;
        ReleaseCapture();
    }
    if (active_tab_is_guard_) {
        RefreshFromController(drives_.empty());
    } else {
        // Free preview pixels whenever user leaves the Guard tab
        WipePreviewRam();
    }
}

void FileGuardView::ToggleTab() {
    SetGuardTabActive(!active_tab_is_guard_);
}

void FileGuardView::ClearActiveEditorSession() {
    editor_uid_ = 0;
    editor_page_ = 0;
    editor_kind_ = privateshot::guard::GuardFileKind::IMAGE;
    editor_file_name_.clear();
    editor_page_label_.clear();
}

bool FileGuardView::ConfirmRedactAction(
    HWND hwnd,
    const privateshot::guard::GuardFinding& f,
    bool from_editor,
    bool& force_copy,
    bool& redact_review_regions,
    bool& delete_original_mail
) {
    using privateshot::guard::GuardFileKind;
    using privateshot::guard::GuardReplaceMode;

    const bool is_mail = (f.kind == GuardFileKind::MSG || f.kind == GuardFileKind::EML);
    const bool truncated = (f.pages_not_checked > 0 || !f.export_complete);
    const std::wstring trunc_note = TruncationNote(f);
    // A file with several pictures leaves as a PDF with a page for each, never in place of the original
    const bool multi_frame = (f.kind == GuardFileKind::IMAGE && f.total_pages > 1);
    const std::wstring pictures_note = multi_frame
        ? privateshot::ui::Str(privateshot::ui::UiKey::GuardMultiFrameNote, privateshot::ui::Num(f.total_pages))
        : std::wstring();
    force_copy = false;
    redact_review_regions = false;
    delete_original_mail = false;

    std::wstring doubts_note;
    if (f.total_review > 0 && from_editor) {
        // The user decided the edited page; nobody looked at the other pages, so their yellow boxes are redacted
        redact_review_regions = true;
        doubts_note = L"\n\u2022 Gelbe Pr\u00FCfk\u00E4sten auf den \u00FCbrigen Seiten werden vorsorglich geschw\u00E4rzt.";
    } else if (f.total_review > 0) {
        std::wstring q = L"In \u201E" + f.file_name + L"\u201C sind " + std::to_wstring(f.total_review) +
            L" Pr\u00FCfk\u00E4sten (gelb) noch nicht entschieden.\n\n"
            L"Ja\t= Pr\u00FCfk\u00E4sten vorsorglich schw\u00E4rzen\n"
            L"Nein\t= so \u00FCbernehmen, Pr\u00FCfk\u00E4sten bleiben lesbar\n"
            L"Abbrechen\t= zur\u00FCck";
        int ans = MessageBoxW(hwnd, q.c_str(), L"PrivateShot Datei-W\u00E4chter \u2014 Offene Pr\u00FCfk\u00E4sten",
                              MB_YESNOCANCEL | MB_ICONQUESTION | MB_DEFBUTTON1);
        if (ans == IDCANCEL) return false;
        redact_review_regions = (ans == IDYES);
    }

    if (is_mail) {
        force_copy = true;
        const wchar_t* title = L"PrivateShot Datei-W\u00E4chter \u2014 E-Mail geschw\u00E4rzt exportieren";
        if (truncated) {
            std::wstring q =
                L"Die E-Mail \u201E" + f.file_name + L"\u201C wird als flachgeschriebenes PDF "
                L"(\u201E<Stammname>_geschwaerzt.pdf\u201C) gespeichert.\n\n" + trunc_note +
                L"\n\nOK\t= Geschw\u00E4rzte PDF-Kopie erstellen, Original-Mail behalten\n"
                L"Abbrechen\t= zur\u00FCck";
            return MessageBoxW(hwnd, q.c_str(), title, MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON1) == IDOK;
        }
        std::wstring q =
            L"Die E-Mail \u201E" + f.file_name +
            L"\u201C wird samt Anh\u00E4ngen als flachgeschriebenes PDF (\u201E<Stammname>_geschwaerzt.pdf\u201C) "
            L"mit Original-Zeitstempel gespeichert.\n\n"
            L"Soll die ungeschw\u00E4rzte Original-Mail (." + std::wstring(f.kind == GuardFileKind::MSG ? L"msg" : L"eml") +
            L") danach gel\u00F6scht werden?\n\n"
            L"Ja\t= Geschw\u00E4rztes PDF erstellen & ungeschw\u00E4rzte Original-Mail l\u00F6schen\n"
            L"Nein\t= Geschw\u00E4rztes PDF erstellen, Original-Mail behalten\n"
            L"Abbrechen\t= Vorgang abbrechen";
        int ans = MessageBoxW(hwnd, q.c_str(), title, MB_YESNOCANCEL | MB_ICONQUESTION | MB_DEFBUTTON2);
        if (ans == IDCANCEL) return false;
        delete_original_mail = (ans == IDYES);
        return true;
    }

    const bool replace_mode = (controller_.GetReplaceMode() == GuardReplaceMode::REPLACE_ORIGINAL);
    if (replace_mode && !truncated && !multi_frame) {
        std::wstring q =
            L"M\u00F6chtest du die Originaldatei \u201E" + f.file_name +
            L"\u201C jetzt unwiderruflich geschw\u00E4rzt ersetzen?\n\n"
            L"\u2022 Die vorhandene Datei wird \u00FCberschrieben, ohne Sicherung.\n"
            L"\u2022 Erstellungs- und \u00C4nderungsdatum bleiben 1:1 erhalten.\n"
            L"\u2022 Rohbild im Arbeitsspeicher wird sofort mit 0x00 genullt." + doubts_note;
        return MessageBoxW(hwnd, q.c_str(), L"PrivateShot Datei-W\u00E4chter \u2014 Originaldatei geschw\u00E4rzt ersetzen",
                           MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES;
    }

    force_copy = true;
    std::wstring q =
        L"Von \u201E" + f.file_name +
        L"\u201C wird eine geschw\u00E4rzte Kopie (\u201E<Name>_geschwaerzt\u201C) im selben Ordner erstellt.\n\n"
        L"\u2022 Das Original bleibt unver\u00E4ndert und enth\u00E4lt weiterhin personenbezogene Daten.\n"
        L"\u2022 Eine vorhandene Datei wird nicht \u00FCberschrieben." + doubts_note +
        (pictures_note.empty() ? std::wstring() : (L"\n\n" + pictures_note)) +
        (trunc_note.empty() ? std::wstring() : (L"\n\n" + trunc_note)) + L"\n\nKopie jetzt erstellen?";
    return MessageBoxW(hwnd, q.c_str(), L"PrivateShot Datei-W\u00E4chter \u2014 Geschw\u00E4rzte Kopie erstellen",
                       MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON1) == IDYES;
}

bool FileGuardView::CommitEditorSessionAndReplace(
    HWND hwnd,
    const std::vector<PS_Region>& edited_regions,
    std::wstring& out_saved_path,
    const std::vector<v3::AnnotationItem>* edited_annotations,
    const v3::CropRect* edited_crop
) {
    if (!initialized_ || editor_uid_ == 0) return false;

    privateshot::guard::GuardFinding f;
    bool found = false;
    for (const auto& cand : findings_) {
        if (cand.uid == editor_uid_) {
            f = cand;
            found = true;
        }
    }
    if (!found) return false;

    bool force_copy = false;
    bool redact_review_regions = false;
    bool delete_orig_mail = false;
    if (!ConfirmRedactAction(hwnd, f, true, force_copy, redact_review_regions, delete_orig_mail)) return false;

    HCURSOR old_cur = SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32514))); // IDC_WAIT
    std::wstring res_path, err;
    uint64_t target_uid = editor_uid_;
    int target_page = editor_page_;
    bool ok = controller_.RedactAndReplaceFinding(
        target_uid,
        target_page,
        &edited_regions,
        delete_orig_mail,
        res_path,
        err,
        force_copy,
        redact_review_regions,
        edited_annotations,
        edited_crop
    );
    SetCursor(old_cur);

    if (!ok) {
        std::wstring msg = L"Die Datei konnte nicht gespeichert werden:\n\n" +
                           (err.empty() ? L"Unbekannter Dateizugriffsfehler (evtl. in anderem Programm ge\u00F6ffnet)." : err);
        MessageBoxW(hwnd, msg.c_str(), L"PrivateShot Datei-W\u00E4chter \u2014 Fehler", MB_OK | MB_ICONERROR);
        return false;
    }

    const bool is_mail = (f.kind == privateshot::guard::GuardFileKind::MSG ||
                          f.kind == privateshot::guard::GuardFileKind::EML);
    out_saved_path = res_path;
    selected_uid_ = target_uid;
    last_commit_copy_ = force_copy || is_mail;
    last_commit_original_deleted_ = delete_orig_mail;
    // The page the user decided on in the editor keeps their decision - a yellow box
    // that is still open there stays readable in the export. The banner must then not
    // claim the opposite.
    const bool doubts_kept = v2::CountOpenDoubts(edited_regions) > 0;
    const std::wstring claim = doubts_kept
        ? L" \u2014 Zweifelsf\u00E4lle bleiben sichtbar"
        : L" geschw\u00E4rzt";
    ClearActiveEditorSession();
    WipePreviewRam();
    status_banner_ = last_commit_copy_
        ? (delete_orig_mail
            ? (doubts_kept
                ? L"\u26A0 PDF erstellt, Original-Mail gel\u00F6scht" + claim + L": "
                : L"\u2713 Geschw\u00E4rztes PDF erstellt, Original-Mail gel\u00F6scht: ")
            : (doubts_kept
                ? L"\u26A0 Kopie erstellt (Original unver\u00E4ndert)" + claim + L": "
                : L"\u2713 Geschw\u00E4rzte Kopie erstellt (Original unver\u00E4ndert): "))
        : (doubts_kept
            ? L"\u26A0 Ersetzt" + claim + L" (Zeitstempel behalten): "
            : L"\u2713 Geschw\u00E4rzt ersetzt (Zeitstempel behalten): ");
    status_banner_ += res_path;
    status_banner_ok_ = !doubts_kept;
    SetGuardTabActive(true);
    RefreshFromController(false);
    return true;
}

void FileGuardView::WipePreviewRam() {
    if (!preview_bgra_.empty()) {
        InferenceEngine::SecureZeroAndVerify(preview_bgra_);
        preview_bgra_.clear();
    }
    for (auto& r : preview_regions_) {
        ZeroStringContents(r.text);
    }
    preview_regions_.clear();
    preview_w_ = 0;
    preview_h_ = 0;
    orig_page_w_ = 0;
    orig_page_h_ = 0;
    preview_uid_ = 0;
    preview_page_ = -1;
    preview_error_.clear();
}

const privateshot::guard::GuardFinding* FileGuardView::FindSelected() const {
    if (selected_uid_ == 0) return nullptr;
    for (size_t idx : visible_indices_) {
        if (idx < findings_.size() && findings_[idx].uid == selected_uid_) {
            return &findings_[idx];
        }
    }
    return nullptr;
}

int FileGuardView::GetNavPageCount(const privateshot::guard::GuardFinding& f) const {
    int max_idx_plus_one = 1;
    for (const auto& p : f.pages) {
        if (p.page_index + 1 > max_idx_plus_one) {
            max_idx_plus_one = p.page_index + 1;
        }
    }
    return std::max({1, f.total_pages, static_cast<int>(f.pages.size()), max_idx_plus_one});
}

std::wstring FileGuardView::GetPageLabelFor(const privateshot::guard::GuardFinding& f, int page_idx) const {
    for (const auto& p : f.pages) {
        if (p.page_index == page_idx && !p.page_label.empty()) {
            return p.page_label;
        }
    }
    if (page_idx >= 0 && page_idx < static_cast<int>(f.pages.size()) && !f.pages[static_cast<size_t>(page_idx)].page_label.empty()) {
        return f.pages[static_cast<size_t>(page_idx)].page_label;
    }
    wchar_t b[48];
    swprintf_s(b, L"Seite %d", page_idx + 1);
    return b;
}

void FileGuardView::EnsureValidSelection() {
    visible_indices_.clear();
    visible_indices_.reserve(findings_.size());
    for (size_t i = 0; i < findings_.size(); ++i) {
        if (privateshot::guard::FileGuardController::MatchesFilterMode(findings_[i], filter_mode_)) {
            visible_indices_.push_back(i);
        }
    }

    if (visible_indices_.empty()) {
        selected_uid_ = 0;
        selected_page_ = 0;
        WipePreviewRam();
        return;
    }
    const auto* sel = FindSelected();
    if (!sel) {
        // Prefer first OPEN visible finding, otherwise first visible item
        selected_uid_ = findings_[visible_indices_[0]].uid;
        for (size_t idx : visible_indices_) {
            if (findings_[idx].status == privateshot::guard::GuardItemStatus::OPEN) {
                selected_uid_ = findings_[idx].uid;
                break;
            }
        }
        sel = FindSelected();
        selected_page_ = (sel && !sel->pages.empty()) ? std::max(0, sel->pages[0].page_index) : 0;
    }
    if (sel) {
        int nav_cnt = GetNavPageCount(*sel);
        selected_page_ = std::max(0, std::min(selected_page_, nav_cnt - 1));
    }
}

void FileGuardView::EnsureSelectedCardVisible() {
    if (visible_indices_.empty() || selected_uid_ == 0) return;
    int sel_pos = -1;
    for (size_t i = 0; i < visible_indices_.size(); ++i) {
        size_t idx = visible_indices_[i];
        if (idx < findings_.size() && findings_[idx].uid == selected_uid_) {
            sel_pos = static_cast<int>(i);
            break;
        }
    }
    if (sel_pos < 0) return;

    float s = std::max(0.90f, last_ui_scale_);
    float card_h = 88.0f * s;
    float card_step = card_h + 7.0f * s;
    float view_h = (mid_list_clip_.Height > 40.0f) ? mid_list_clip_.Height : (420.0f * s);

    int total_h = static_cast<int>(visible_indices_.size()) * static_cast<int>(std::ceil(card_step)) + 6;
    int max_ls = std::max(0, total_h - static_cast<int>(view_h));

    float item_top = static_cast<float>(sel_pos) * card_step;
    float item_bot = item_top + card_h + 4.0f * s;
    if (item_top < static_cast<float>(list_scroll_)) {
        list_scroll_ = static_cast<int>(std::floor(item_top));
    } else if (item_bot > static_cast<float>(list_scroll_) + view_h) {
        list_scroll_ = static_cast<int>(std::ceil(item_bot - view_h));
    }
    list_scroll_ = std::max(0, std::min(max_ls, list_scroll_));
}

std::wstring FileGuardView::BuildPreviewFindingsLine(const privateshot::guard::GuardFinding& f) const {
    if (f.status == privateshot::guard::GuardItemStatus::REDACTED_REPLACED) {
        return L"\u2713 Bereits geschw\u00E4rzt ersetzt \u2014 erkannte Fundstellen wurden mit #000000 unkenntlich gemacht.";
    }
    if (f.status == privateshot::guard::GuardItemStatus::DELETED) {
        return L"Datei wurde gel\u00F6scht.";
    }
    const bool copy_created = (f.status == privateshot::guard::GuardItemStatus::COPY_CREATED);

    std::wstring out;
    int count = 0;
    auto append_for_action = [&](const char* target_action, bool is_review) {
        for (const auto& r : preview_regions_) {
            if (r.action != target_action) continue;
            std::wstring wt = Utf8ToWideClean(r.text);
            if (wt.empty()) wt = L"<Bereich>";
            if (count > 0) out += L" \u2022 ";
            out += L"\u201E" + wt + L"\u201C (";
            out += RegionTypeShortDE(r.data_type);
            if (is_review) out += L", Pr\u00FCfen";
            out += L")";
            RtlSecureZeroMemory(&wt[0], wt.size() * sizeof(wchar_t));
            ++count;
        }
    };
    append_for_action("REDACT", false);
    append_for_action("REVIEW", true);

    if (count == 0) {
        if (!preview_error_.empty()) return L"Keine Vorschau-Daten verf\u00FCgbar.";
        return copy_created ? L"\u2713 Kopie erstellt \u2013 Original unver\u00E4ndert, keine aktiven Markierungen auf dieser Seite."
                            : L"Gefunden: Keine aktiven Markierungen auf dieser Seite.";
    }
    return copy_created ? (L"Original (unver\u00E4ndert, Kopie erstellt) \u2013 Gefunden: " + out) : (L"Gefunden: " + out);
}

void FileGuardView::LoadPreviewForSelection() {
    if (!initialized_ || !active_tab_is_guard_) return;

    const auto* sel = FindSelected();
    if (!sel) {
        WipePreviewRam();
        return;
    }

    // Asked before the page is read: a judgement that moves while the page is read leaves the
    // number behind, and the next call reads again.
    const uint64_t judgement = eng_ ? eng_->JudgementGeneration() : 0;

    if (sel->status == privateshot::guard::GuardItemStatus::DELETED) {
        WipePreviewRam();
        preview_uid_ = sel->uid;
        preview_page_ = selected_page_;
        preview_status_ = sel->status;
        preview_mask_ = category_mask_;
        preview_judgement_ = judgement;
        preview_error_ = L"Diese Datei wurde bereits gel\u00F6scht.";
        return;
    }

    if (preview_uid_ == sel->uid &&
        preview_page_ == selected_page_ &&
        preview_status_ == sel->status &&
        preview_mask_ == category_mask_ &&
        preview_judgement_ == judgement &&
        (!preview_bgra_.empty() || !preview_error_.empty())) {
        return;
    }

    WipePreviewRam();
    preview_uid_ = sel->uid;
    preview_page_ = selected_page_;
    preview_status_ = sel->status;
    preview_mask_ = category_mask_;
    preview_judgement_ = judgement;

    std::vector<uint8_t> raw_bgra;
    int full_w = 0, full_h = 0;
    std::vector<PS_Token> tmp_tokens;
    std::vector<PS_Region> raw_regions;
    std::wstring err;

    bool ok = controller_.LoadFindingPageForEditor(
        sel->uid,
        selected_page_,
        raw_bgra,
        full_w,
        full_h,
        tmp_tokens,
        raw_regions,
        err
    );

    // Immediately scrub all full-page OCR tokens in RAM
    for (auto& tk : tmp_tokens) {
        ZeroStringContents(tk.text);
    }
    tmp_tokens.clear();

    if (ok && !raw_bgra.empty() && full_w > 0 && full_h > 0) {
        orig_page_w_ = full_w;
        orig_page_h_ = full_h;
        for (auto& r : raw_regions) {
            TruncateRegionTextInPlace(r.text, 40);
        }
        InferenceEngine::ApplyCategoryPolicy(raw_regions, category_mask_);

        const int max_pw = 960;
        const int max_ph = 760;
        float sc = std::min({1.0f, static_cast<float>(max_pw) / static_cast<float>(full_w),
                             static_cast<float>(max_ph) / static_cast<float>(full_h)});
        preview_w_ = std::max(1, static_cast<int>(std::round(static_cast<float>(full_w) * sc)));
        preview_h_ = std::max(1, static_cast<int>(std::round(static_cast<float>(full_h) * sc)));
        preview_bgra_.assign(static_cast<size_t>(preview_w_) * static_cast<size_t>(preview_h_) * 4, 255);

        {
            // Keep the downscaled preview readable so the user can inspect hits/false alarms on their own file;
            // WipePreviewRam() zeroes preview_bgra_ + preview_regions_ immediately upon selection/tab change or close!
            Gdiplus::Bitmap srcBmp(full_w, full_h, full_w * 4, PixelFormat32bppARGB, raw_bgra.data());
            Gdiplus::Bitmap dstBmp(preview_w_, preview_h_, preview_w_ * 4, PixelFormat32bppARGB, preview_bgra_.data());
            Gdiplus::Graphics g(&dstBmp);
            g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBilinear);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.DrawImage(&srcBmp, Gdiplus::Rect(0, 0, preview_w_, preview_h_), 0, 0, full_w, full_h, Gdiplus::UnitPixel);
        }
        preview_regions_ = std::move(raw_regions);
    } else {
        for (auto& r : raw_regions) {
            ZeroStringContents(r.text);
        }
        raw_regions.clear();
        preview_error_ = err.empty()
            ? L"Vorschau f\u00FCr diese Seite nicht verf\u00FCgbar."
            : err;
    }

    // MANDATORY: Zero and verify full-resolution raw BGRA buffer immediately!
    if (!raw_bgra.empty()) {
        InferenceEngine::SecureZeroAndVerify(raw_bgra);
    }
}

void FileGuardView::RefreshFromController(bool reload_drives) {
    if (!initialized_) return;
    if (reload_drives || drives_.empty()) {
        drives_ = privateshot::guard::FileGuardController::ListAvailableDrives();
    }
    watched_roots_ = controller_.GetWatchedRoots();
    excluded_folders_ = controller_.GetExcludedFolders();
    filter_mode_ = controller_.GetFilterMode();
    replace_mode_ = controller_.GetReplaceMode();
    cached_progress_ = controller_.GetProgress();
    findings_ = controller_.GetFindingsSnapshot();

    int open_ctx = 0;
    int open_hard = 0;
    int open_all = 0;
    for (const auto& f : findings_) {
        if (f.status != privateshot::guard::GuardItemStatus::OPEN) continue;
        if (privateshot::guard::FileGuardController::MatchesFilterMode(
                f, privateshot::guard::GuardFilterMode::CONTEXT_GDPR)) {
            ++open_ctx;
        }
        if (privateshot::guard::FileGuardController::MatchesFilterMode(
                f, privateshot::guard::GuardFilterMode::HARD_PII_ONLY)) {
            ++open_hard;
        }
        if (privateshot::guard::FileGuardController::MatchesFilterMode(
                f, privateshot::guard::GuardFilterMode::ALL_FINDINGS)) {
            ++open_all;
        }
    }
    open_context_count_ = open_ctx;
    open_hard_count_ = open_hard;
    open_all_count_ = open_all;

    switch (filter_mode_) {
    case privateshot::guard::GuardFilterMode::CONTEXT_GDPR:
        cached_open_count_ = open_context_count_;
        break;
    case privateshot::guard::GuardFilterMode::HARD_PII_ONLY:
        cached_open_count_ = open_hard_count_;
        break;
    default:
        cached_open_count_ = open_all_count_;
        break;
    }

    EnsureValidSelection();
    if (active_tab_is_guard_) {
        LoadPreviewForSelection();
    }
}

void FileGuardView::ActionBrowseAndAddFolder(HWND hwnd) {
    if (!initialized_) return;
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    BROWSEINFOW bi{};
    bi.hwndOwner = hwnd;
    bi.lpszTitle = L"Ordner oder Postfach-Ablage f\u00FCr den Datei-W\u00E4chter ausw\u00E4hlen:";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_USENEWUI;
    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    std::wstring chosen;
    if (pidl) {
        wchar_t path_buf[MAX_PATH] = {0};
        if (SHGetPathFromIDListW(pidl, path_buf) && path_buf[0] != 0) {
            chosen = path_buf;
        }
        CoTaskMemFree(pidl);
    }
    if (SUCCEEDED(hr)) {
        CoUninitialize();
    }

    if (!chosen.empty()) {
        controller_.AddWatchedRoot(chosen);
        status_banner_ = L"\u2713 \u00DCberwachter Ordner hinzugef\u00FCgt: " + chosen;
        status_banner_ok_ = true;
        RefreshFromController(false);
    }
}

void FileGuardView::ActionEditInScreenshotEditor(HWND hwnd) {
    if (!initialized_ || !open_editor_cb_) return;
    const auto* sel = FindSelected();
    if (!sel || sel->status == privateshot::guard::GuardItemStatus::DELETED) return;

    HCURSOR old_cur = SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32514)));
    OpenInEditorPayload payload;
    payload.finding_uid = sel->uid;
    payload.page_index = selected_page_;
    payload.kind = sel->kind;
    payload.file_name = sel->file_name;
    payload.file_path = sel->file_path;
    payload.page_label = GetPageLabelFor(*sel, selected_page_);

    std::wstring err;
    bool ok = controller_.LoadFindingPageForEditor(
        sel->uid,
        selected_page_,
        payload.bgra,
        payload.width,
        payload.height,
        payload.tokens,
        payload.regions,
        err
    );
    SetCursor(old_cur);

    if (!ok || payload.bgra.empty() || payload.width <= 0 || payload.height <= 0) {
        if (!payload.bgra.empty()) {
            InferenceEngine::SecureZeroAndVerify(payload.bgra);
        }
        std::wstring msg = L"Seite konnte nicht in den Editor geladen werden:\n\n" +
                           (err.empty() ? L"Datei nicht lesbar oder bereits verschoben." : err);
        MessageBoxW(hwnd, msg.c_str(), L"PrivateShot Datei-W\u00E4chter", MB_OK | MB_ICONWARNING);
        return;
    }

    editor_uid_ = payload.finding_uid;
    editor_page_ = payload.page_index;
    editor_kind_ = payload.kind;
    editor_file_name_ = payload.file_name;
    editor_page_label_ = payload.page_label;

    WipePreviewRam();
    active_tab_is_guard_ = false;
    open_editor_cb_(std::move(payload));
}

void FileGuardView::ActionInstantRedactAndReplace(HWND hwnd) {
    if (!initialized_) return;
    const auto* sel = FindSelected();
    if (!sel || sel->status == privateshot::guard::GuardItemStatus::DELETED) return;
    // The confirmation dialogs pump messages: a scan update can reassign findings_ and invalidate sel
    const privateshot::guard::GuardFinding f = *sel;
    const std::wstring file_name = f.file_name;

    bool force_copy = false;
    bool redact_review_regions = false;
    bool delete_orig_mail = false;
    if (!ConfirmRedactAction(hwnd, f, false, force_copy, redact_review_regions, delete_orig_mail)) return;

    HCURSOR old_cur = SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32514)));
    std::wstring res_path, err;
    bool ok = controller_.RedactAndReplaceFinding(
        f.uid, -1, nullptr, delete_orig_mail, res_path, err, force_copy, redact_review_regions
    );
    SetCursor(old_cur);

    WipePreviewRam();
    if (!ok) {
        status_banner_ = L"\u26A0 Fehler beim Schw\u00E4rzen: " + (err.empty() ? L"Zugriff verweigert / Datei gesperrt" : err);
        status_banner_ok_ = false;
        MessageBoxW(hwnd, status_banner_.c_str(), L"PrivateShot Datei-W\u00E4chter \u2014 Fehler", MB_OK | MB_ICONERROR);
        RefreshFromController(false);
        return;
    }
    if (editor_uid_ == f.uid) ClearActiveEditorSession();
    RefreshFromController(false);

    const bool is_mail = (f.kind == privateshot::guard::GuardFileKind::MSG ||
                          f.kind == privateshot::guard::GuardFileKind::EML);
    // The user can decide that the open doubts stay readable. Then the export is not
    // fully redacted, and the banner must not claim the opposite - the same rule the
    // app path follows with ExportPrivacyClaim().
    const bool doubts_kept = (f.total_review > 0) && !redact_review_regions;
    const std::wstring claim = doubts_kept
        ? L" \u2014 Zweifelsf\u00E4lle bleiben sichtbar"
        : L" geschw\u00E4rzt";
    if (!(force_copy || is_mail)) {
        status_banner_ = doubts_kept
            ? L"\u26A0 Originaldatei ersetzt" + claim + L" (Zeitstempel behalten): "
            : L"\u2713 Originaldatei" + claim + L" ersetzt (Zeitstempel behalten): ";
        status_banner_ += res_path;
        status_banner_ok_ = !doubts_kept;
        return;
    }

    status_banner_ = delete_orig_mail
        ? (doubts_kept
            ? L"\u26A0 PDF erstellt, Original-Mail gel\u00F6scht" + claim + L": "
            : L"\u2713 Geschw\u00E4rztes PDF erstellt, Original-Mail gel\u00F6scht: ")
        : (doubts_kept
            ? L"\u26A0 Kopie erstellt (Original unver\u00E4ndert)" + claim + L": "
            : L"\u2713 Geschw\u00E4rzte Kopie erstellt (Original unver\u00E4ndert): ");
    status_banner_ += res_path;
    status_banner_ok_ = !doubts_kept;
    if (delete_orig_mail) return;

    const std::wstring trunc_note = TruncationNote(f);
    if (!trunc_note.empty()) {
        // Content that exists only in the original: it stays until it is deleted on purpose (delete menu)
        std::wstring q = trunc_note + L"\n\nDas Original \u201E" + file_name +
            L"\u201C ist unver\u00E4ndert und bleibt deshalb erhalten. Der Eintrag bleibt in der Liste.";
        MessageBoxW(hwnd, q.c_str(), L"PrivateShot Datei-W\u00E4chter \u2014 Kopie erstellt (unvollst\u00E4ndig)",
                    MB_OK | MB_ICONWARNING);
        return;
    }
    // The list entry stays because the original still holds personal data: offer the obvious next step right here
    std::wstring q = L"Geschw\u00E4rzte Kopie erstellt:\n" + res_path +
        L"\n\nDas Original \u201E" + file_name +
        L"\u201C ist unver\u00E4ndert und enth\u00E4lt weiterhin personenbezogene Daten.\n\n"
        L"Ja\t= Original jetzt in den Papierkorb verschieben\n"
        L"Nein\t= Original behalten (Eintrag bleibt in der Liste)";
    if (MessageBoxW(hwnd, q.c_str(), L"PrivateShot Datei-W\u00E4chter \u2014 Kopie erstellt",
                    MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) {
        return;
    }
    std::wstring del_err;
    if (controller_.DeleteFinding(f.uid, false, del_err)) {
        status_banner_ = L"\u2713 Geschw\u00E4rzte Kopie erstellt, Original im Papierkorb: " + res_path;
    } else {
        status_banner_ = L"\u26A0 Kopie erstellt, Original konnte nicht in den Papierkorb: " +
                         (del_err.empty() ? L"Datei gesperrt?" : del_err);
        status_banner_ok_ = false;
    }
}

void FileGuardView::ActionOpenDeleteMenu(HWND hwnd) {
    if (!initialized_) return;
    const auto* sel = FindSelected();
    if (!sel || sel->status == privateshot::guard::GuardItemStatus::DELETED) return;
    // The popup menu pumps messages: a scan update can reassign findings_ and invalidate sel
    const std::wstring fname = sel->file_name;
    const uint64_t uid = sel->uid;
    const std::wstring incomplete_note =
        (sel->status == privateshot::guard::GuardItemStatus::COPY_CREATED) ? TruncationNote(*sel) : std::wstring();

    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    AppendMenuW(hMenu, MF_STRING, 4101, L"In den Papierkorb verschieben");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, 4102, L"Sicher \u00FCberschreiben (0x00) & endg\u00FCltig l\u00F6schen\u2026");

    POINT pt{ static_cast<LONG>(hit_act_delete_.X), static_cast<LONG>(hit_act_delete_.Y + hit_act_delete_.Height + 2.0f) };
    ClientToScreen(hwnd, &pt);

    int cmd = static_cast<int>(TrackPopupMenu(
        hMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY,
        pt.x, pt.y, 0, hwnd, nullptr
    ));
    DestroyMenu(hMenu);
    if (cmd != 4101 && cmd != 4102) return;

    bool secure_wipe = (cmd == 4102);

    if (!incomplete_note.empty()) {
        std::wstring warn = L"Die geschw\u00E4rzte Kopie von \u201E" + fname + L"\u201C ist unvollst\u00E4ndig.\n\n" +
                            incomplete_note +
                            L"\n\nBeim L\u00F6schen des Originals gehen diese Inhalte verloren!\n\nTrotzdem l\u00F6schen?";
        if (MessageBoxW(hwnd, warn.c_str(), L"PrivateShot Datei-W\u00E4chter \u2014 Original l\u00F6schen?",
                        MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) {
            return;
        }
    }

    if (secure_wipe) {
        std::wstring warn =
            L"ACHTUNG \u2014 Endg\u00FCltige physische Vernichtung:\n\n"
            L"Die Datei \u201E" + fname + L"\u201C wird vollst\u00E4ndig mit Null-Bytes (0x00) \u00FCberschrieben "
            L"und danach unwiderruflich vom Datentr\u00E4ger gel\u00F6scht (KEIN Papierkorb!).\n\n"
            L"Wirklich endg\u00FCltig vernichten?";
        if (MessageBoxW(
                hwnd, warn.c_str(),
                L"PrivateShot Datei-W\u00E4chter \u2014 Sicher \u00FCberschreiben (0x00)",
                MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2
            ) != IDYES) {
            return;
        }
    }

    WipePreviewRam();
    std::wstring err;
    bool ok = controller_.DeleteFinding(uid, secure_wipe, err);
    if (ok) {
        if (editor_uid_ == uid) ClearActiveEditorSession();
        status_banner_ = secure_wipe
            ? (L"\u2713 Sicher mit 0x00 \u00FCberschrieben & gel\u00F6scht: " + fname)
            : (L"\u2713 In den Papierkorb verschoben: " + fname);
        status_banner_ok_ = true;
    } else {
        status_banner_ = L"\u26A0 L\u00F6schen fehlgeschlagen: " + (err.empty() ? L"Datei gesperrt oder Zugriff verweigert." : err);
        status_banner_ok_ = false;
        MessageBoxW(hwnd, status_banner_.c_str(), L"PrivateShot Datei-W\u00E4chter \u2014 Fehler", MB_OK | MB_ICONERROR);
    }
    RefreshFromController(false);
}

void FileGuardView::ActionIgnoreSelected(HWND hwnd) {
    (void)hwnd;
    if (!initialized_) return;
    const auto* sel = FindSelected();
    if (!sel || sel->status == privateshot::guard::GuardItemStatus::DELETED) return;

    std::wstring fname = sel->file_name;
    uint64_t uid = sel->uid;
    controller_.IgnoreFinding(uid);
    status_banner_ = L"\u2713 Als unbedenklich markiert (SHA-256 Metadaten-Hash gemerkt, 0 Klartext): " + fname;
    status_banner_ok_ = true;
    RefreshFromController(false);
}

void FileGuardView::ActionIgnoreAllOpen(HWND hwnd) {
    if (!initialized_) return;
    int open_in_view = 0;
    for (const auto& f : findings_) {
        if (f.status == privateshot::guard::GuardItemStatus::OPEN &&
            privateshot::guard::FileGuardController::MatchesFilterMode(f, filter_mode_)) {
            ++open_in_view;
        }
    }
    if (open_in_view <= 0) return;

    const wchar_t* mode_lbl = FilterModeDisplayNameDE(filter_mode_);
    wchar_t q[448];
    swprintf_s(
        q,
        L"Alle %d aktuell angezeigten offenen Eintr\u00E4ge in der Ansicht \u201E%s\u201C als unbedenklich ignorieren?\n\n"
        L"(Es werden nur SHA-256 Metadaten-Hashes gemerkt \u2014 0 Klartext auf der Festplatte.)",
        open_in_view,
        mode_lbl
    );
    if (MessageBoxW(
            hwnd,
            q,
            L"PrivateShot Datei-W\u00E4chter \u2014 Ansicht ignorieren",
            MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2
        ) != IDYES) {
        return;
    }

    HCURSOR old_cur = SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32514))); // IDC_WAIT
    controller_.IgnoreFindingsMatchingFilter(filter_mode_);
    SetCursor(old_cur);

    status_banner_ =
        L"\u2713 " + std::to_wstring(open_in_view) +
        L" offene Eintr\u00E4ge in der Ansicht \u201E" + mode_lbl +
        L"\u201C als unbedenklich ignoriert (SHA-256 Metadaten-Hashes gemerkt).";
    status_banner_ok_ = true;
    RefreshFromController(false);
}

void FileGuardView::ActionExcludeSelectedFolder(HWND hwnd) {
    if (!initialized_) return;
    const auto* sel = FindSelected();
    if (!sel || sel->file_path.empty()) return;

    std::wstring parent_dir = ExtractParentFolder(sel->file_path);
    if (parent_dir.empty() || IsBareDriveRootPath(parent_dir)) {
        std::wstring drv = parent_dir.empty() ? L"Laufwerkswurzel" : parent_dir;
        if (drv.size() == 2 && drv[1] == L':') {
            drv.push_back(L'\\');
        }
        std::wstring info =
            L"Die ausgew\u00E4hlte Datei liegt direkt im Hauptverzeichnis des Laufwerks (" + drv + L").\n\n"
            L"Um ein komplettes Laufwerk von der \u00DCberwachung auszuschlie\u00DFen, deaktiviere das Laufwerk bitte links unter \u201ELaufwerke & \u00DCberwachung\u201C.";
        MessageBoxW(
            hwnd,
            info.c_str(),
            L"PrivateShot Datei-W\u00E4chter \u2014 Hinweis",
            MB_OK | MB_ICONINFORMATION
        );
        return;
    }

    std::wstring q =
        L"Soll dieser Ordner dauerhaft von der Datei-\u00DCberwachung ausgeschlossen werden?\n\n" +
        parent_dir +
        L"\n\nOffene Treffer aus diesem Ordner (und seinen Unterordnern) werden sofort ausgeblendet.";
    if (MessageBoxW(
            hwnd,
            q.c_str(),
            L"PrivateShot Datei-W\u00E4chter \u2014 Ordner ausschlie\u00DFen",
            MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON1
        ) != IDYES) {
        return;
    }

    controller_.AddExcludedFolder(parent_dir);
    WipePreviewRam();
    status_banner_ = L"\u2713 Ordner ausgeschlossen: " + parent_dir;
    status_banner_ok_ = true;
    RefreshFromController(false);
}

void FileGuardView::Paint(
    Gdiplus::Graphics& gr,
    int cw,
    int top_y,
    int bottom_y,
    float ui_scale,
    const GuardThemePalette& t
) {
    last_ui_scale_ = ui_scale;
    hit_drives_.clear();
    hit_roots_.clear();
    hit_excluded_remove_.clear();
    hit_findings_.clear();
    hit_refresh_drives_ = Gdiplus::RectF();
    hit_add_folder_ = Gdiplus::RectF();
    hit_live_toggle_ = Gdiplus::RectF();
    hit_scan_start_ = Gdiplus::RectF();
    hit_scan_stop_ = Gdiplus::RectF();
    hit_diag_toggle_ = Gdiplus::RectF();
    for (auto& frc : hit_filter_modes_) frc = Gdiplus::RectF();
    hit_ignore_all_ = Gdiplus::RectF();
    hit_clear_resolved_ = Gdiplus::RectF();
    hit_preview_mode_ = Gdiplus::RectF();
    hit_page_prev_ = Gdiplus::RectF();
    hit_page_next_ = Gdiplus::RectF();
    hit_act_edit_ = Gdiplus::RectF();
    hit_act_replace_ = Gdiplus::RectF();
    hit_act_delete_ = Gdiplus::RectF();
    hit_act_ignore_ = Gdiplus::RectF();
    hit_act_exclude_folder_ = Gdiplus::RectF();
    roots_scroll_track_rc_ = Gdiplus::RectF();
    roots_scroll_thumb_rc_ = Gdiplus::RectF();
    roots_max_scroll_ = 0;
    mid_scroll_track_rc_ = Gdiplus::RectF();
    mid_scroll_thumb_rc_ = Gdiplus::RectF();
    mid_max_scroll_ = 0;

    float s = ui_scale;
    float pad = 12.0f;
    float gap = 12.0f;
    float y0 = static_cast<float>(top_y) + 10.0f;
    float avail_h = std::max(240.0f, static_cast<float>(bottom_y - top_y) - 20.0f);
    float total_inner_w = std::max(640.0f, static_cast<float>(cw) - pad * 2.0f - gap * 2.0f);

    float w_left = std::max(235.0f, std::min(320.0f * s, total_inner_w * 0.255f));
    float w_mid  = std::max(260.0f, std::min(460.0f * s, total_inner_w * 0.355f));
    float w_right = std::max(260.0f, total_inner_w - w_left - w_mid);

    col_left_  = Gdiplus::RectF(pad, y0, w_left, avail_h);
    col_mid_   = Gdiplus::RectF(col_left_.X + w_left + gap, y0, w_mid, avail_h);
    col_right_ = Gdiplus::RectF(col_mid_.X + w_mid + gap, y0, w_right, avail_h);

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font fColTitle(&ff, 14.2f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fSecTitle(&ff, 11.4f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fBtn(&ff, 11.6f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fCardName(&ff, 12.2f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fBody(&ff, 11.0f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font fSmall(&ff, 10.0f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font fBadge(&ff, 9.6f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

    Gdiplus::SolidBrush mainBr(Gdiplus::Color(t.text_main));
    Gdiplus::SolidBrush subBr(Gdiplus::Color(t.text_sub));
    Gdiplus::SolidBrush mutedBr(Gdiplus::Color(t.text_muted));
    Gdiplus::SolidBrush whiteBr(Gdiplus::Color(0xFFFFFFFF));

    Gdiplus::StringFormat sfC;
    sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
    sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfC.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    sfC.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

    Gdiplus::StringFormat sfVC;
    sfVC.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfVC.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    sfVC.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

    Gdiplus::StringFormat sfPath;
    sfPath.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfPath.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    sfPath.SetTrimming(Gdiplus::StringTrimmingEllipsisPath);

    // =========================================================================
    // COLUMN 1 (LEFT): Laufwerke & Überwachung
    // =========================================================================
    FillRRect(gr, col_left_, 10.0f, Gdiplus::Color(t.sidebar_bg));
    DrawRRect(gr, col_left_, 10.0f, Gdiplus::Color(t.card_border), 1.0f);

    float lx = col_left_.X + 12.0f * s;
    float lw = col_left_.Width - 24.0f * s;
    float ly = col_left_.Y + 11.0f * s;

    DrawShieldIcon(gr, lx + 9.0f * s, ly + 10.0f * s, 17.0f * s, Gdiplus::Color(t.primary_bg));
    gr.DrawString(L"Laufwerke & \u00DCberwachung", -1, &fColTitle, Gdiplus::PointF(lx + 22.0f * s, ly), &mainBr);

    // Small refresh button [↻] for newly attached drives
    hit_refresh_drives_ = Gdiplus::RectF(col_left_.X + col_left_.Width - 36.0f * s, ly - 1.0f * s, 24.0f * s, 22.0f * s);
    bool hov_ref = (hover_zone_ == HZ_REFRESH_DRIVES);
    FillRRect(gr, hit_refresh_drives_, 5.0f * s, Gdiplus::Color(hov_ref ? t.btn_hover : t.btn_bg));
    DrawRRect(gr, hit_refresh_drives_, 5.0f * s, Gdiplus::Color(hov_ref ? t.primary_bg : t.btn_border), 1.0f);
    ui::DrawText(gr, L"\u21BB", fBtn, hit_refresh_drives_, &sfC, &subBr);

    ly += 24.0f * s;
    gr.DrawString(L"Schnellwahl erkannter Laufwerke:", -1, &fSmall, Gdiplus::PointF(lx, ly), &mutedBr);
    ly += 16.0f * s;

    // Drive toggle chips (2 per row)
    float drv_gap = 6.0f * s;
    float drv_w = (lw - drv_gap) * 0.5f;
    float drv_h = 28.0f * s;
    for (size_t i = 0; i < drives_.size(); ++i) {
        int col_i = static_cast<int>(i % 2);
        int row_i = static_cast<int>(i / 2);
        float dx = lx + static_cast<float>(col_i) * (drv_w + drv_gap);
        float dy = ly + static_cast<float>(row_i) * (drv_h + 5.0f * s);
        Gdiplus::RectF drc(dx, dy, drv_w, drv_h);

        std::wstring dkey = NormPathKey(drives_[i].root_path);
        bool is_watched = false;
        for (const auto& wr : watched_roots_) {
            if (NormPathKey(wr) == dkey) { is_watched = true; break; }
        }
        bool hov = (hover_zone_ == HZ_DRIVE_ITEM && hover_index_ == static_cast<int>(i));

        uint32_t bg = is_watched ? t.primary_bg : (hov ? t.btn_hover : t.card_bg);
        uint32_t brd = is_watched ? t.primary_bg : (hov ? t.primary_bg : t.btn_border);
        FillRRect(gr, drc, 6.0f * s, Gdiplus::Color(bg));
        DrawRRect(gr, drc, 6.0f * s, Gdiplus::Color(brd), is_watched ? 1.4f : 1.0f);

        std::wstring dlbl = (is_watched ? L"\u2713 " : L"") + drives_[i].root_path;
        if (!drives_[i].label.empty()) {
            dlbl += L" " + drives_[i].label;
        } else if (!drives_[i].is_fixed) {
            dlbl += L" USB";
        }
        ui::DrawText(
            gr, dlbl.c_str(), fSecTitle,
            Gdiplus::RectF(drc.X + 6.0f * s, drc.Y, drc.Width - 12.0f * s, drc.Height),
            &sfVC, is_watched ? &whiteBr : &mainBr
        );
        hit_drives_.push_back({drc, drives_[i].root_path, is_watched});
    }
    int drv_rows = static_cast<int>((drives_.size() + 1) / 2);
    ly += static_cast<float>(std::max(1, drv_rows)) * (drv_h + 5.0f * s) + 4.0f * s;

    // "+ Ordner wählen…" button
    hit_add_folder_ = Gdiplus::RectF(lx, ly, lw, 32.0f * s);
    bool hov_add = (hover_zone_ == HZ_ADD_FOLDER);
    FillRRect(gr, hit_add_folder_, 6.5f * s, Gdiplus::Color(hov_add ? t.btn_hover : t.btn_bg));
    DrawRRect(gr, hit_add_folder_, 6.5f * s, Gdiplus::Color(t.primary_bg), 1.3f);
    DrawFolderPlusIcon(gr, hit_add_folder_.X + 18.0f * s, hit_add_folder_.Y + hit_add_folder_.Height * 0.5f, 15.0f * s, Gdiplus::Color(t.primary_bg));
    gr.DrawString(
        L"+ Ordner w\u00E4hlen\u2026", -1, &fBtn,
        Gdiplus::RectF(hit_add_folder_.X + 30.0f * s, hit_add_folder_.Y, hit_add_folder_.Width - 36.0f * s, hit_add_folder_.Height),
        &sfVC, &mainBr
    );
    ly += hit_add_folder_.Height + 10.0f * s;

    // Reserve space at bottom of Left Column for Live-Watch toggle + Scan buttons + Progress card + Diag-Pipe security switch
    float bottom_ctrl_h = 204.0f * s;
    float bottom_ctrl_y = std::max(ly + 60.0f * s, col_left_.Y + col_left_.Height - bottom_ctrl_h - 10.0f * s);

    wchar_t roots_hdr[96];
    if (excluded_folders_.empty()) {
        swprintf_s(roots_hdr, L"\u00DCberwachte Ziele (%zu):", watched_roots_.size());
    } else {
        swprintf_s(
            roots_hdr,
            L"\u00DCberwachte Ziele (%zu) \u2022 %zu ausgeschl.:",
            watched_roots_.size(),
            excluded_folders_.size()
        );
    }
    gr.DrawString(roots_hdr, -1, &fSecTitle, Gdiplus::PointF(lx, ly), &mainBr);
    ly += 18.0f * s;

    float roots_box_h = std::max(44.0f * s, bottom_ctrl_y - ly - 8.0f * s);
    roots_list_clip_ = Gdiplus::RectF(lx, ly, lw, roots_box_h);
    FillRRect(gr, roots_list_clip_, 7.0f * s, Gdiplus::Color(t.card_bg));
    DrawRRect(gr, roots_list_clip_, 7.0f * s, Gdiplus::Color(t.card_border), 1.0f);

    {
        Gdiplus::Region prev_clip;
        gr.GetClip(&prev_clip);
        gr.SetClip(Gdiplus::RectF(roots_list_clip_.X + 1.0f, roots_list_clip_.Y + 1.0f, roots_list_clip_.Width - 2.0f, roots_list_clip_.Height - 2.0f));

        if (watched_roots_.empty() && excluded_folders_.empty()) {
            gr.DrawString(
                L"Noch kein Ziel ausgew\u00E4hlt.\nKlicke oben auf ein Laufwerk oder auf \u201E+ Ordner w\u00E4hlen\u2026\u201C.",
                -1, &fSmall,
                Gdiplus::RectF(roots_list_clip_.X + 8.0f * s, roots_list_clip_.Y + 8.0f * s, roots_list_clip_.Width - 16.0f * s, roots_list_clip_.Height - 12.0f * s),
                nullptr, &mutedBr
            );
            roots_content_h_ = 0;
            roots_scroll_ = 0;
        } else {
            float row_h = 27.0f * s;
            float row_step = row_h + 4.0f * s;
            float excl_hdr_h = 22.0f * s;

            float calc_h = 4.0f * s;
            if (watched_roots_.empty()) {
                calc_h += 24.0f * s;
            } else {
                calc_h += static_cast<float>(watched_roots_.size()) * row_step;
            }
            if (!excluded_folders_.empty()) {
                calc_h += 6.0f * s + excl_hdr_h + static_cast<float>(excluded_folders_.size()) * row_step;
            }
            roots_content_h_ = static_cast<int>(std::ceil(calc_h + 4.0f * s));
            int max_rs = std::max(0, roots_content_h_ - static_cast<int>(roots_list_clip_.Height));
            roots_max_scroll_ = max_rs;
            roots_scroll_ = std::max(0, std::min(roots_scroll_, max_rs));

            float r_track_w = 12.0f * s;
            float r_sb_reserve = (max_rs > 0) ? (r_track_w + 4.0f * s) : 0.0f;
            float inner_row_w = roots_list_clip_.Width - 8.0f * s - r_sb_reserve;
            float cur_ry = roots_list_clip_.Y + 4.0f * s - static_cast<float>(roots_scroll_);

            if (watched_roots_.empty()) {
                if (cur_ry + 22.0f * s >= roots_list_clip_.Y && cur_ry <= roots_list_clip_.Y + roots_list_clip_.Height) {
                    gr.DrawString(
                        L"Kein aktives Laufwerk / Ziel ausgew\u00E4hlt.",
                        -1, &fSmall,
                        Gdiplus::RectF(roots_list_clip_.X + 8.0f * s, cur_ry, inner_row_w - 8.0f * s, 22.0f * s),
                        &sfVC, &mutedBr
                    );
                }
                cur_ry += 24.0f * s;
            } else {
                for (size_t i = 0; i < watched_roots_.size(); ++i) {
                    float row_y = cur_ry;
                    cur_ry += row_step;
                    Gdiplus::RectF rrc(roots_list_clip_.X + 4.0f * s, row_y, inner_row_w, row_h);
                    Gdiplus::RectF xrc(rrc.X + rrc.Width - 24.0f * s, row_y + 2.5f * s, 21.0f * s, row_h - 5.0f * s);
                    hit_roots_.push_back({rrc, xrc, watched_roots_[i]});

                    if (row_y + row_h < roots_list_clip_.Y || row_y > roots_list_clip_.Y + roots_list_clip_.Height) continue;

                    bool hov_x = (hover_zone_ == HZ_ROOT_REMOVE && hover_index_ == static_cast<int>(i));
                    FillRRect(gr, rrc, 5.0f * s, Gdiplus::Color(t.status_bg));
                    gr.DrawString(
                        watched_roots_[i].c_str(), -1, &fSmall,
                        Gdiplus::RectF(rrc.X + 7.0f * s, rrc.Y, rrc.Width - 34.0f * s, rrc.Height),
                        &sfPath, &mainBr
                    );
                    FillRRect(gr, xrc, 4.0f * s, Gdiplus::Color(hov_x ? t.redact_col : t.btn_bg));
                    DrawRRect(gr, xrc, 4.0f * s, Gdiplus::Color(hov_x ? t.redact_col : t.btn_border), 1.0f);
                    gr.DrawString(L"\u00D7", -1, &fBtn, xrc, &sfC, hov_x ? &whiteBr : &subBr);
                }
            }

            if (!excluded_folders_.empty()) {
                cur_ry += 3.0f * s;
                if (cur_ry >= roots_list_clip_.Y && cur_ry <= roots_list_clip_.Y + roots_list_clip_.Height) {
                    Gdiplus::Pen divPen(Gdiplus::Color(t.divider), 1.0f);
                    gr.DrawLine(
                        &divPen,
                        roots_list_clip_.X + 6.0f * s, cur_ry,
                        roots_list_clip_.X + 4.0f * s + inner_row_w - 2.0f * s, cur_ry
                    );
                }
                cur_ry += 3.0f * s;

                if (cur_ry + excl_hdr_h >= roots_list_clip_.Y && cur_ry <= roots_list_clip_.Y + roots_list_clip_.Height) {
                    wchar_t ex_hdr[80];
                    swprintf_s(ex_hdr, L"Ausgeschlossene Ordner (%zu)", excluded_folders_.size());
                    gr.DrawString(
                        ex_hdr, -1, &fBadge,
                        Gdiplus::RectF(roots_list_clip_.X + 6.0f * s, cur_ry, inner_row_w - 8.0f * s, excl_hdr_h),
                        &sfVC, &subBr
                    );
                }
                cur_ry += excl_hdr_h;

                for (size_t j = 0; j < excluded_folders_.size(); ++j) {
                    float row_y = cur_ry;
                    cur_ry += row_step;
                    Gdiplus::RectF rrc(roots_list_clip_.X + 4.0f * s, row_y, inner_row_w, row_h);
                    Gdiplus::RectF xrc(rrc.X + rrc.Width - 24.0f * s, row_y + 2.5f * s, 21.0f * s, row_h - 5.0f * s);
                    hit_excluded_remove_.push_back({rrc, xrc, excluded_folders_[j]});

                    if (row_y + row_h < roots_list_clip_.Y || row_y > roots_list_clip_.Y + roots_list_clip_.Height) continue;

                    bool hov_x = (hover_zone_ == HZ_EXCLUDED_REMOVE && hover_index_ == static_cast<int>(j));
                    FillRRect(gr, rrc, 5.0f * s, AlphaTint(t.redact_col, t.dark_mode ? 34 : 16));
                    DrawRRect(gr, rrc, 5.0f * s, AlphaTint(t.redact_col, t.dark_mode ? 88 : 56), 1.0f);
                    gr.DrawString(
                        excluded_folders_[j].c_str(), -1, &fSmall,
                        Gdiplus::RectF(rrc.X + 7.0f * s, rrc.Y, rrc.Width - 34.0f * s, rrc.Height),
                        &sfPath, &subBr
                    );
                    FillRRect(gr, xrc, 4.0f * s, Gdiplus::Color(hov_x ? t.primary_bg : t.btn_bg));
                    DrawRRect(gr, xrc, 4.0f * s, Gdiplus::Color(hov_x ? t.primary_bg : t.btn_border), 1.0f);
                    gr.DrawString(L"\u00D7", -1, &fBtn, xrc, &sfC, hov_x ? &whiteBr : &subBr);
                }
            }

            if (max_rs > 0 && roots_content_h_ > 0) {
                float r_track_x = roots_list_clip_.X + roots_list_clip_.Width - r_track_w - 3.0f * s;
                float r_track_y = roots_list_clip_.Y + 3.0f * s;
                float r_track_h = std::max(24.0f, roots_list_clip_.Height - 6.0f * s);
                roots_scroll_track_rc_ = Gdiplus::RectF(r_track_x, r_track_y, r_track_w, r_track_h);
                FillRRect(gr, roots_scroll_track_rc_, 5.0f * s, Gdiplus::Color(t.canvas_well));
                DrawRRect(gr, roots_scroll_track_rc_, 5.0f * s, Gdiplus::Color(t.card_border), 1.0f);

                float r_thumb_h = std::min(r_track_h, std::max(32.0f * s, r_track_h * (r_track_h / static_cast<float>(roots_content_h_))));
                float r_thumb_y = r_track_y + (r_track_h - r_thumb_h) * (static_cast<float>(roots_scroll_) / static_cast<float>(max_rs));
                roots_scroll_thumb_rc_ = Gdiplus::RectF(r_track_x + 1.5f * s, r_thumb_y, r_track_w - 3.0f * s, r_thumb_h);
                bool r_sb_active = dragging_roots_scroll_ || (hover_zone_ == HZ_ROOTS_SCROLL_THUMB);
                uint32_t r_thumb_col = r_sb_active ? t.primary_bg : (t.dark_mode ? 0xFF525B6B : 0xFF94A3B8);
                FillRRect(gr, roots_scroll_thumb_rc_, 4.0f * s, Gdiplus::Color(r_thumb_col));
            }
        }
        gr.SetClip(&prev_clip);
    }

    // Bottom Left Controls: Live-Überwachung Toggle + Scan Buttons + Progress Card
    float cy_ctrl = bottom_ctrl_y;
    bool live_on = controller_.IsLiveWatchEnabled() || cached_progress_.live_watching;
    hit_live_toggle_ = Gdiplus::RectF(lx, cy_ctrl, lw, 42.0f * s);
    bool hov_live = (hover_zone_ == HZ_LIVE_TOGGLE);
    FillRRect(gr, hit_live_toggle_, 7.0f * s,
              live_on ? AlphaTint(t.safe_col, t.dark_mode ? 48 : 24) : Gdiplus::Color(hov_live ? t.btn_hover : t.card_bg));
    DrawRRect(gr, hit_live_toggle_, 7.0f * s,
              Gdiplus::Color(live_on ? t.safe_col : (hov_live ? t.primary_bg : t.card_border)), live_on ? 1.5f : 1.0f);

    // Visible active dot + switch pill
    Gdiplus::SolidBrush liveDotBr(Gdiplus::Color(live_on ? t.safe_col : t.text_muted));
    float dot_d = 10.0f * s;
    gr.FillEllipse(&liveDotBr, hit_live_toggle_.X + 10.0f * s, hit_live_toggle_.Y + (hit_live_toggle_.Height - dot_d) * 0.5f, dot_d, dot_d);

    gr.DrawString(
        L"Live-\u00DCberwachung (Echtzeit-Events)", -1, &fSecTitle,
        Gdiplus::RectF(hit_live_toggle_.X + 25.0f * s, hit_live_toggle_.Y + 4.0f * s, lw - 66.0f * s, 18.0f * s),
        &sfVC, &mainBr
    );
    gr.DrawString(
        live_on ? L"Aktiv \u2022 Neue Dateien werden sofort gepr\u00FCft" : L"Aus \u2022 Klick f\u00FCr Echtzeit-\u00DCberwachung",
        -1, &fSmall,
        Gdiplus::RectF(hit_live_toggle_.X + 25.0f * s, hit_live_toggle_.Y + 22.0f * s, lw - 66.0f * s, 16.0f * s),
        &sfVC, live_on ? &mainBr : &mutedBr
    );

    // Switch track on the right of Live Toggle
    float sw_w = 34.0f * s, sw_h = 18.0f * s;
    Gdiplus::RectF swRc(hit_live_toggle_.X + lw - sw_w - 8.0f * s, hit_live_toggle_.Y + (hit_live_toggle_.Height - sw_h) * 0.5f, sw_w, sw_h);
    FillRRect(gr, swRc, sw_h * 0.5f, Gdiplus::Color(live_on ? t.safe_col : t.btn_border));
    float knob_d = sw_h - 4.0f * s;
    float knob_x = live_on ? (swRc.X + sw_w - knob_d - 2.0f * s) : (swRc.X + 2.0f * s);
    gr.FillEllipse(&whiteBr, knob_x, swRc.Y + 2.0f * s, knob_d, knob_d);

    cy_ctrl += hit_live_toggle_.Height + 8.0f * s;

    // Scan start / stop buttons side-by-side
    bool scanning = cached_progress_.scanning;
    float stop_w = 104.0f * s;
    float start_w = std::max(80.0f, lw - stop_w - 6.0f * s);
    hit_scan_start_ = Gdiplus::RectF(lx, cy_ctrl, start_w, 34.0f * s);
    hit_scan_stop_  = Gdiplus::RectF(lx + start_w + 6.0f * s, cy_ctrl, stop_w, 34.0f * s);

    bool hov_start = (!scanning && hover_zone_ == HZ_SCAN_START);
    FillRRect(gr, hit_scan_start_, 6.5f * s,
              Gdiplus::Color(scanning ? t.btn_disabled : (hov_start ? t.primary_hover : t.primary_bg)));
    DrawRRect(gr, hit_scan_start_, 6.5f * s,
              Gdiplus::Color(scanning ? t.divider : t.primary_bg), 1.0f);
    ui::DrawText(
        gr,
        scanning ? L"Pr\u00FCfung l\u00E4uft\u2026" : L"\u25B6 Bestand jetzt pr\u00FCfen",
        fBtn, hit_scan_start_, &sfC, scanning ? &mutedBr : &whiteBr
    );

    bool hov_stop = (scanning && hover_zone_ == HZ_SCAN_STOP);
    FillRRect(gr, hit_scan_stop_, 6.5f * s,
              Gdiplus::Color(!scanning ? t.btn_disabled : (hov_stop ? t.redact_col : t.btn_bg)));
    DrawRRect(gr, hit_scan_stop_, 6.5f * s,
              Gdiplus::Color(!scanning ? t.divider : t.redact_col), scanning ? 1.4f : 1.0f);
    Gdiplus::SolidBrush stopTxtBr(Gdiplus::Color(!scanning ? t.text_muted : (hov_stop ? 0xFFFFFFFF : t.redact_col)));
    gr.DrawString(L"\u25A0 Scan stoppen", -1, &fBtn, hit_scan_stop_, &sfC, &stopTxtBr);

    cy_ctrl += 41.0f * s;

    // Live Progress Card + Bottom Local Diag-Pipe Security Switch
    float diag_h = 38.0f * s;
    float diag_y = col_left_.Y + col_left_.Height - diag_h - 10.0f * s;
    float prog_h = std::max(52.0f * s, diag_y - cy_ctrl - 6.0f * s);
    Gdiplus::RectF progRc(lx, cy_ctrl, lw, prog_h);
    FillRRect(gr, progRc, 7.0f * s, Gdiplus::Color(t.card_bg));
    DrawRRect(gr, progRc, 7.0f * s, Gdiplus::Color(scanning ? t.primary_bg : t.card_border), scanning ? 1.4f : 1.0f);

    wchar_t cnt_line[160];
    swprintf_s(
        cnt_line,
        L"Gepr\u00FCft: %llu Dateien   \u2022   Treffer: %llu",
        static_cast<unsigned long long>(cached_progress_.files_checked),
        static_cast<unsigned long long>(cached_progress_.files_flagged)
    );
    gr.DrawString(cnt_line, -1, &fSecTitle, Gdiplus::PointF(progRc.X + 9.0f * s, progRc.Y + 6.0f * s), &mainBr);

    std::wstring cur_p = cached_progress_.current_path;
    if (cur_p.empty()) {
        cur_p = scanning ? L"Initialisiere Verzeichnis-Scan\u2026"
                         : (live_on ? L"Live-W\u00E4chter lauscht auf Datei-Events (0 KB Klartext auf Platte)"
                                    : L"Bereit \u2014 100 % lokale RAM-Analyse ohne Netzwerk");
    }
    gr.DrawString(
        cur_p.c_str(), -1, &fSmall,
        Gdiplus::RectF(progRc.X + 9.0f * s, progRc.Y + 25.0f * s, progRc.Width - 18.0f * s, 24.0f * s),
        &sfPath, scanning ? &mainBr : &mutedBr
    );

    // Visible Local Security Switch: SID + DPAPI Protected Named Pipe (Default: AUS)
    DiagPipeUiStatus diag_st = diag_status_cb_ ? diag_status_cb_() : DiagPipeUiStatus{};
    bool diag_on = diag_st.running;
    bool hov_diag = (hover_zone_ == HZ_DIAG_TOGGLE);
    hit_diag_toggle_ = Gdiplus::RectF(lx, progRc.Y + progRc.Height + 6.0f * s, lw, diag_h);
    FillRRect(gr, hit_diag_toggle_, 6.5f * s,
              diag_on ? AlphaTint(t.safe_col, t.dark_mode ? 50 : 26) : Gdiplus::Color(hov_diag ? t.btn_hover : t.card_bg));
    DrawRRect(gr, hit_diag_toggle_, 6.5f * s,
              Gdiplus::Color(diag_on ? t.safe_col : (hov_diag ? t.primary_bg : t.card_border)), diag_on ? 1.5f : 1.0f);

    Gdiplus::Font fDiagLbl(&ff, 10.2f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fDiagSub(&ff, 9.4f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    const wchar_t* diag_title = diag_on
        ? L"Lokale Diagnose-Pipe: AKTIV (SID+DPAPI)"
        : L"Lokale Diagnose-Pipe: AUS";
    wchar_t diag_sub[160];
    if (diag_on) {
        swprintf_s(
            diag_sub,
            L"Nur aktueller User \u2022 Anfragen: %llu",
            static_cast<unsigned long long>(diag_st.handled_requests)
        );
    } else {
        wcscpy_s(diag_sub, L"Standard gesperrt \u2022 Klick f\u00FCr lokalen IPC-Zugriff");
    }
    gr.DrawString(
        diag_title, -1, &fDiagLbl,
        Gdiplus::RectF(hit_diag_toggle_.X + 8.0f * s, hit_diag_toggle_.Y + 3.0f * s, lw - 44.0f * s, 17.0f * s),
        &sfVC, &mainBr
    );
    gr.DrawString(
        diag_sub, -1, &fDiagSub,
        Gdiplus::RectF(hit_diag_toggle_.X + 8.0f * s, hit_diag_toggle_.Y + 20.0f * s, lw - 44.0f * s, 15.0f * s),
        &sfVC, diag_on ? &subBr : &mutedBr
    );

    float dsw_w = 30.0f * s, dsw_h = 16.0f * s;
    Gdiplus::RectF dswRc(hit_diag_toggle_.X + lw - dsw_w - 7.0f * s, hit_diag_toggle_.Y + (hit_diag_toggle_.Height - dsw_h) * 0.5f, dsw_w, dsw_h);
    FillRRect(gr, dswRc, dsw_h * 0.5f, Gdiplus::Color(diag_on ? t.safe_col : t.btn_border));
    float dknob_d = dsw_h - 4.0f * s;
    float dknob_x = diag_on ? (dswRc.X + dsw_w - dknob_d - 2.0f * s) : (dswRc.X + 2.0f * s);
    gr.FillEllipse(&whiteBr, dknob_x, dswRc.Y + 2.0f * s, dknob_d, dknob_d);

    // =========================================================================
    // COLUMN 2 (MIDDLE): Trefferliste (scrollbare Liste per Mausrad & Scrollbar)
    // =========================================================================
    FillRRect(gr, col_mid_, 10.0f, Gdiplus::Color(t.sidebar_bg));
    DrawRRect(gr, col_mid_, 10.0f, Gdiplus::Color(t.card_border), 1.0f);

    float mx = col_mid_.X + 12.0f * s;
    float mw = col_mid_.Width - 24.0f * s;
    float my = col_mid_.Y + 11.0f * s;

    gr.DrawString(L"Trefferliste", -1, &fColTitle, Gdiplus::PointF(mx, my), &mainBr);

    Gdiplus::StringFormat sfRight;
    sfRight.SetAlignment(Gdiplus::StringAlignmentFar);
    sfRight.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfRight.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    sfRight.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

    wchar_t mid_sub[160];
    if (visible_indices_.size() == findings_.size()) {
        swprintf_s(
            mid_sub,
            L"%d offen  \u2022  %zu gesamt",
            cached_open_count_, findings_.size()
        );
    } else {
        swprintf_s(
            mid_sub,
            L"%d offen  \u2022  %zu von %zu",
            cached_open_count_, visible_indices_.size(), findings_.size()
        );
    }
    gr.DrawString(
        mid_sub, -1, &fSmall,
        Gdiplus::RectF(mx + 92.0f * s, my + 2.0f * s, std::max(40.0f, mw - 92.0f * s), 18.0f * s),
        &sfRight, &mutedBr
    );

    // 3-Pill Live Context Filter Bar (instant view switching with zero rescan)
    float filter_y = my + 23.0f * s;
    float filter_h = 26.0f * s;
    float pill_gap = 4.0f * s;
    float pill_usable_w = std::max(120.0f, mw - pill_gap * 2.0f);
    float pw0 = std::round(pill_usable_w * 0.41f);
    float pw1 = std::round(pill_usable_w * 0.34f);
    float pw2 = std::max(44.0f, pill_usable_w - pw0 - pw1);

    hit_filter_modes_[0] = Gdiplus::RectF(mx, filter_y, pw0, filter_h);
    hit_filter_modes_[1] = Gdiplus::RectF(mx + pw0 + pill_gap, filter_y, pw1, filter_h);
    hit_filter_modes_[2] = Gdiplus::RectF(mx + pw0 + pill_gap + pw1 + pill_gap, filter_y, pw2, filter_h);

    const privateshot::guard::GuardFilterMode pill_modes[3] = {
        privateshot::guard::GuardFilterMode::CONTEXT_GDPR,
        privateshot::guard::GuardFilterMode::HARD_PII_ONLY,
        privateshot::guard::GuardFilterMode::ALL_FINDINGS
    };
    wchar_t pill_lbls[3][80];
    swprintf_s(pill_lbls[0], L"DSGVO-Kontext (%d)", open_context_count_);
    swprintf_s(pill_lbls[1], L"Harte Daten (%d)", open_hard_count_);
    swprintf_s(pill_lbls[2], L"Alle (%d)", open_all_count_);

    Gdiplus::Font fPill(&ff, 9.7f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    for (int m = 0; m < 3; ++m) {
        bool is_act = (filter_mode_ == pill_modes[m]);
        bool is_hov = (!is_act && hover_zone_ == HZ_FILTER_MODE && hover_index_ == m);
        uint32_t p_bg = is_act ? t.primary_bg : (is_hov ? t.btn_hover : t.card_bg);
        uint32_t p_brd = is_act ? t.primary_bg : (is_hov ? t.primary_bg : t.btn_border);
        FillRRect(gr, hit_filter_modes_[m], 6.0f * s, Gdiplus::Color(p_bg));
        DrawRRect(gr, hit_filter_modes_[m], 6.0f * s, Gdiplus::Color(p_brd), is_act ? 1.4f : 1.0f);
        gr.DrawString(
            pill_lbls[m], -1, &fPill,
            Gdiplus::RectF(hit_filter_modes_[m].X + 3.0f * s, hit_filter_modes_[m].Y, hit_filter_modes_[m].Width - 6.0f * s, hit_filter_modes_[m].Height),
            &sfC, is_act ? &whiteBr : &mainBr
        );
    }

    int resolved_cnt = 0;
    for (const auto& f : findings_) {
        if (f.status != privateshot::guard::GuardItemStatus::OPEN) ++resolved_cnt;
    }

    float hdr_btn_gap = 6.0f * s;
    float hdr_btn_w = (mw - hdr_btn_gap) * 0.5f;
    float hdr_btn_y = filter_y + filter_h + 5.0f * s;
    float hdr_btn_h = 24.0f * s;

    hit_ignore_all_ = Gdiplus::RectF(mx, hdr_btn_y, hdr_btn_w, hdr_btn_h);
    bool can_ignore_all = (cached_open_count_ > 0);
    bool hov_ign_all = (can_ignore_all && hover_zone_ == HZ_IGNORE_ALL);
    FillRRect(gr, hit_ignore_all_, 5.5f * s, Gdiplus::Color(!can_ignore_all ? t.btn_disabled : (hov_ign_all ? t.btn_hover : t.btn_bg)));
    DrawRRect(gr, hit_ignore_all_, 5.5f * s, Gdiplus::Color(!can_ignore_all ? t.divider : (hov_ign_all ? t.primary_bg : t.btn_border)), 1.0f);
    gr.DrawString(L"Alle ignorieren", -1, &fSmall, hit_ignore_all_, &sfC, can_ignore_all ? &mainBr : &mutedBr);

    hit_clear_resolved_ = Gdiplus::RectF(mx + hdr_btn_w + hdr_btn_gap, hdr_btn_y, hdr_btn_w, hdr_btn_h);
    bool can_clear = (resolved_cnt > 0);
    bool hov_clr = (can_clear && hover_zone_ == HZ_CLEAR_RESOLVED);
    FillRRect(gr, hit_clear_resolved_, 5.5f * s, Gdiplus::Color(!can_clear ? t.btn_disabled : (hov_clr ? t.btn_hover : t.btn_bg)));
    DrawRRect(gr, hit_clear_resolved_, 5.5f * s, Gdiplus::Color(!can_clear ? t.divider : (hov_clr ? t.primary_bg : t.btn_border)), 1.0f);
    gr.DrawString(L"Erledigte ausblenden", -1, &fSmall, hit_clear_resolved_, &sfC, can_clear ? &mainBr : &mutedBr);

    float list_top = hdr_btn_y + hdr_btn_h + 6.0f * s;
    float list_h = std::max(80.0f, col_mid_.Y + col_mid_.Height - list_top - 10.0f * s);
    mid_list_clip_ = Gdiplus::RectF(col_mid_.X + 6.0f * s, list_top, col_mid_.Width - 12.0f * s, list_h);

    {
        Gdiplus::Region prev_clip;
        gr.GetClip(&prev_clip);
        gr.SetClip(mid_list_clip_);

        if (visible_indices_.empty()) {
            list_content_h_ = 0;
            list_scroll_ = 0;
            Gdiplus::RectF empRc(mx, list_top + 12.0f * s, mw, 192.0f * s);
            FillRRect(gr, empRc, 8.0f * s, Gdiplus::Color(t.card_bg));
            DrawRRect(gr, empRc, 8.0f * s, Gdiplus::Color(t.card_border), 1.0f);
            std::wstring emp_str;
            if (findings_.empty()) {
                emp_str = scanning
                    ? L"Bestandspr\u00FCfung l\u00E4uft im Hintergrund\u2026\n\nSobald Bilder, PDFs, Outlook-.msg- oder .eml-Dateien mit ungeschw\u00E4rzten Personendaten gefunden werden, erscheinen sie sofort hier."
                    : L"Keine ungeschw\u00E4rzten Dateien in der Trefferliste.\n\nGepr\u00FCfte Dateitypen:\n\u2022 Bilder (.png, .jpg, .jpeg, .bmp, .tif, .webp)\n\u2022 PDF-Dokumente (.pdf, mehrseitig)\n\u2022 E-Mails & Anh\u00E4nge (Outlook .msg & .eml)\n\nAlle Analysen erfolgen zu 100 % lokal im RAM.";
            } else if (filter_mode_ == privateshot::guard::GuardFilterMode::CONTEXT_GDPR) {
                emp_str =
                    L"Keine Dateien mit DSGVO-Dokumentkontext in dieser Ansicht.\n\n"
                    L"Isolierte Einzelnamen ohne Dokumentbezug (z. B. aus Spielen oder Videos) werden automatisch herausgefiltert.\n\n"
                    L"\u00DCber den Filter \u201EAlle (" + std::to_wstring(open_all_count_) +
                    L")\u201C oben kannst du bei Bedarf s\u00E4mtliche Einzelfunde ohne Neu-Scan einsehen.";
            } else {
                emp_str =
                    L"Keine Dateien mit harten Personendaten (IBAN, E-Mail, Telefon, Adresse, Steuer-ID, Geburtsdatum, Kreditkarte) in dieser Ansicht.\n\n"
                    L"Wechsle oben auf \u201EDSGVO-Kontext\u201C oder \u201EAlle\u201C, um weitere Funde sofort ohne Neu-Scan einzusehen.";
            }
            gr.DrawString(
                emp_str.c_str(), -1, &fBody,
                Gdiplus::RectF(empRc.X + 14.0f * s, empRc.Y + 14.0f * s, empRc.Width - 28.0f * s, empRc.Height - 24.0f * s),
                nullptr, &mutedBr
            );
        } else {
            float card_h = 88.0f * s;
            float card_step = card_h + 7.0f * s;
            list_content_h_ = static_cast<int>(visible_indices_.size()) * static_cast<int>(std::ceil(card_step)) + 6;
            int max_ls = std::max(0, list_content_h_ - static_cast<int>(list_h));
            mid_max_scroll_ = max_ls;
            list_scroll_ = std::max(0, std::min(list_scroll_, max_ls));

            float track_w = 12.0f * s;
            float sb_reserve = (max_ls > 0) ? (track_w + 4.0f * s) : 0.0f;
            float cw_card = mw - sb_reserve;

            for (size_t pos = 0; pos < visible_indices_.size(); ++pos) {
                const auto& f = findings_[visible_indices_[pos]];
                float cy = list_top + static_cast<float>(pos) * card_step - static_cast<float>(list_scroll_);
                Gdiplus::RectF crc(mx, cy, cw_card, card_h);
                hit_findings_.push_back({crc, f.uid});

                if (cy + card_h < list_top || cy > list_top + list_h) continue;

                bool is_sel = (f.uid == selected_uid_);
                bool is_hov = (hover_zone_ == HZ_FINDING_CARD && hover_uid_ == f.uid);

                uint32_t c_bg = is_sel
                    ? (t.dark_mode ? 0xFF2B3544 : 0xFFEEF4FB)
                    : (is_hov ? t.card_hover : t.card_bg);
                uint32_t c_brd = is_sel ? t.primary_bg : (is_hov ? t.primary_bg : t.card_border);

                FillRRect(gr, crc, 7.5f * s, Gdiplus::Color(c_bg));
                DrawRRect(gr, crc, 7.5f * s, Gdiplus::Color(c_brd), is_sel ? 2.0f : 1.0f);

                // Left status stripe
                uint32_t st_col = StatusBadgeColor(f, t);
                FillRRect(gr, Gdiplus::RectF(crc.X + 3.5f, crc.Y + 8.0f * s, 4.0f, crc.Height - 16.0f * s), 2.0f, Gdiplus::Color(st_col));

                // Row 1: Type badge + optional LIVE badge + Context badge + right-aligned Status badge
                float bx = crc.X + 12.0f * s;
                float by = crc.Y + 7.0f * s;
                const wchar_t* kind_lbl = KindBadgeLabel(f.kind);
                uint32_t kind_col = KindBadgeColor(f.kind, t);
                float kind_w = (f.kind == privateshot::guard::GuardFileKind::MSG) ? (84.0f * s) : (46.0f * s);
                Gdiplus::RectF kindRc(bx, by, kind_w, 17.0f * s);
                FillRRect(gr, kindRc, 4.0f * s, AlphaTint(kind_col, t.dark_mode ? 55 : 26));
                DrawRRect(gr, kindRc, 4.0f * s, AlphaTint(kind_col, 140), 1.0f);
                Gdiplus::SolidBrush kindBr{Gdiplus::Color(kind_col)};
                gr.DrawString(kind_lbl, -1, &fBadge, kindRc, &sfC, &kindBr);
                bx += kind_w + 5.0f * s;

                if (f.from_live_watch) {
                    Gdiplus::RectF liveTag(bx, by, 44.0f * s, 17.0f * s);
                    FillRRect(gr, liveTag, 4.0f * s, AlphaTint(t.redact_col, t.dark_mode ? 65 : 30));
                    DrawRRect(gr, liveTag, 4.0f * s, AlphaTint(t.redact_col, 155), 1.0f);
                    Gdiplus::SolidBrush lvBr{Gdiplus::Color(t.redact_col)};
                    gr.DrawString(L"\u25CF LIVE", -1, &fBadge, liveTag, &sfC, &lvBr);
                    bx += 49.0f * s;
                }

                // Right-aligned status pill
                float st_w = 72.0f * s;
                Gdiplus::RectF stRc(crc.X + crc.Width - st_w - 8.0f * s, by, st_w, 17.0f * s);
                FillRRect(gr, stRc, 4.0f * s, AlphaTint(st_col, t.dark_mode ? 52 : 24));
                DrawRRect(gr, stRc, 4.0f * s, AlphaTint(st_col, 130), 1.0f);
                Gdiplus::SolidBrush stBr{Gdiplus::Color(st_col)};
                ui::DrawText(gr, StatusBadgeLabel(f.status), fBadge, stRc, &sfC, &stBr);

                // Concise Context Badge explaining WHY the file matched
                uint32_t ctx_col = t.text_muted;
                bool ctx_muted = false;
                const wchar_t* ctx_lbl = FindingContextBadge(f, t, ctx_col, ctx_muted);
                float avail_ctx_w = (stRc.X - 5.0f * s) - bx;
                float desired_ctx_w = (std::wcslen(ctx_lbl) >= 14) ? (96.0f * s) : (82.0f * s);
                float ctx_w = std::min(desired_ctx_w, avail_ctx_w);
                if (ctx_w >= 44.0f * s) {
                    Gdiplus::RectF ctxRc(bx, by, ctx_w, 17.0f * s);
                    FillRRect(gr, ctxRc, 4.0f * s, ctx_muted ? Gdiplus::Color(t.status_bg) : AlphaTint(ctx_col, t.dark_mode ? 50 : 22));
                    DrawRRect(gr, ctxRc, 4.0f * s, ctx_muted ? Gdiplus::Color(t.divider) : AlphaTint(ctx_col, 128), 1.0f);
                    Gdiplus::SolidBrush ctxBr{Gdiplus::Color(ctx_col)};
                    gr.DrawString(ctx_lbl, -1, &fBadge, ctxRc, &sfC, &ctxBr);
                }

                // Row 2: Filename (+ page count if > 1)
                std::wstring title_line = f.file_name;
                if (f.pages_not_checked > 0) {
                    title_line += L"  (" + std::to_wstring(f.total_pages) + L" Seiten gepr\u00FCft, " +
                                  std::to_wstring(f.pages_not_checked) + L" nicht gepr\u00FCft \u26A0)";
                } else if (f.total_pages > 1) {
                    title_line += L"  (" + std::to_wstring(f.total_pages) + L" Seiten)";
                }
                ui::DrawText(
                    gr, title_line.c_str(), fCardName,
                    Gdiplus::RectF(crc.X + 12.0f * s, crc.Y + 27.0f * s, crc.Width - 20.0f * s, 19.0f * s),
                    &sfVC, &mainBr
                );

                // Row 3: Folder path + Original ft_write date
                std::wstring date_str = FormatFileTimeDE(f.ft_write);
                std::wstring dir_str = ExtractParentFolder(f.file_path);
                std::wstring meta_line = date_str + L"  \u2022  " + dir_str;
                gr.DrawString(
                    meta_line.c_str(), -1, &fSmall,
                    Gdiplus::RectF(crc.X + 12.0f * s, crc.Y + 47.0f * s, crc.Width - 20.0f * s, 16.0f * s),
                    &sfPath, &mutedBr
                );

                // Row 4: Summary (e.g. "3× Name, 1× IBAN")
                std::wstring sum_line = f.summary;
                if (sum_line.empty()) {
                    wchar_t sb[128];
                    swprintf_s(sb, L"%d\u00D7 Schw\u00E4rzen, %d\u00D7 Pr\u00FCfen", f.total_redact, f.total_review);
                    sum_line = sb;
                }
                Gdiplus::SolidBrush sumBr(Gdiplus::Color(f.status == privateshot::guard::GuardItemStatus::OPEN ? st_col : t.text_sub));
                gr.DrawString(
                    sum_line.c_str(), -1, &fSecTitle,
                    Gdiplus::RectF(crc.X + 12.0f * s, crc.Y + 65.0f * s, crc.Width - 20.0f * s, 17.0f * s),
                    &sfVC, &sumBr
                );
            }

            // Interactive 12px draggable scrollbar in Middle Column
            if (max_ls > 0 && list_content_h_ > 0) {
                float track_x = col_mid_.X + col_mid_.Width - 6.0f * s - track_w;
                mid_scroll_track_rc_ = Gdiplus::RectF(track_x, list_top, track_w, list_h);
                FillRRect(gr, mid_scroll_track_rc_, 5.5f * s, Gdiplus::Color(t.canvas_well));
                DrawRRect(gr, mid_scroll_track_rc_, 5.5f * s, Gdiplus::Color(t.card_border), 1.0f);

                float min_h = 32.0f * s;
                float thumb_h = std::min(list_h, std::max(min_h, list_h * (list_h / static_cast<float>(list_content_h_))));
                float thumb_y = list_top + (list_h - thumb_h) * (static_cast<float>(list_scroll_) / static_cast<float>(max_ls));
                mid_scroll_thumb_rc_ = Gdiplus::RectF(track_x + 1.5f * s, thumb_y, track_w - 3.0f * s, thumb_h);

                bool sb_active = dragging_mid_scroll_ || (hover_zone_ == HZ_MID_SCROLL_THUMB);
                uint32_t thumb_col = sb_active ? t.primary_bg : (t.dark_mode ? 0xFF525B6B : 0xFF94A3B8);
                FillRRect(gr, mid_scroll_thumb_rc_, 4.5f * s, Gdiplus::Color(thumb_col));
            }
        }
        gr.SetClip(&prev_clip);
    }

    // =========================================================================
    // COLUMN 3 (RIGHT): Vorschau & Entscheidungs-Zentrale
    // =========================================================================
    FillRRect(gr, col_right_, 10.0f, Gdiplus::Color(t.sidebar_bg));
    DrawRRect(gr, col_right_, 10.0f, Gdiplus::Color(t.card_border), 1.0f);

    float rx = col_right_.X + 12.0f * s;
    float rw = col_right_.Width - 24.0f * s;
    float ry = col_right_.Y + 11.0f * s;

    gr.DrawString(L"Vorschau & Entscheidungs-Zentrale", -1, &fColTitle, Gdiplus::PointF(rx, ry), &mainBr);
    ry += 24.0f * s;

    if (!status_banner_.empty()) {
        uint32_t bcol = status_banner_ok_ ? t.safe_col : t.redact_col;
        Gdiplus::RectF banRc(rx, ry, rw, 24.0f * s);
        FillRRect(gr, banRc, 5.5f * s, AlphaTint(bcol, t.dark_mode ? 52 : 24));
        DrawRRect(gr, banRc, 5.5f * s, Gdiplus::Color(bcol), 1.0f);
        Gdiplus::SolidBrush banBr(Gdiplus::Color(t.dark_mode ? 0xFFF3F4F6 : bcol));
        ui::DrawText(
            gr, status_banner_.c_str(), fSmall,
            Gdiplus::RectF(banRc.X + 8.0f * s, banRc.Y, banRc.Width - 16.0f * s, banRc.Height),
            &sfPath, &banBr
        );
        ry += 28.0f * s;
    }

    const auto* sel = FindSelected();
    if (!sel) {
        Gdiplus::RectF hintRc(rx, ry + 6.0f * s, rw, col_right_.Height - (ry - col_right_.Y) - 20.0f * s);
        FillRRect(gr, hintRc, 8.0f * s, Gdiplus::Color(t.canvas_well));
        DrawRRect(gr, hintRc, 8.0f * s, Gdiplus::Color(t.canvas_border), 1.0f);
        gr.DrawString(
            L"W\u00E4hle in der mittleren Spalte eine erkannte Datei aus, um die lesbare Pr\u00FCfvorschau zu sehen und zu entscheiden:\n\n"
            L"1. Im Editor bearbeiten & schw\u00E4rzen (Einzelkontrolle)\n"
            L"2. Sofort schw\u00E4rzen & Original ersetzen (Zeitstempel bleibt exakt erhalten)\n"
            L"3. Datei l\u00F6schen (Papierkorb oder 0x00-Sicherheitsl\u00F6schung)\n"
            L"4. Unbedenklich / Ignorieren\n"
            L"5. Ordner ausschlie\u00DFen (dauerhaft ausblenden)",
            -1, &fBody,
            Gdiplus::RectF(hintRc.X + 18.0f * s, hintRc.Y + 20.0f * s, hintRc.Width - 36.0f * s, hintRc.Height - 40.0f * s),
            nullptr, &mutedBr
        );
        return;
    }

    // Metadata Card for Selected File
    Gdiplus::RectF metaRc(rx, ry, rw, 50.0f * s);
    FillRRect(gr, metaRc, 7.0f * s, Gdiplus::Color(t.card_bg));
    DrawRRect(gr, metaRc, 7.0f * s, Gdiplus::Color(t.card_border), 1.0f);

    gr.DrawString(
        sel->file_name.c_str(), -1, &fCardName,
        Gdiplus::RectF(metaRc.X + 10.0f * s, metaRc.Y + 4.0f * s, metaRc.Width - 20.0f * s, 19.0f * s),
        &sfVC, &mainBr
    );
    uint32_t sel_ctx_col = t.text_muted;
    bool sel_ctx_muted = false;
    const wchar_t* sel_ctx_lbl = FindingContextBadge(*sel, t, sel_ctx_col, sel_ctx_muted);
    std::wstring dt_write = FormatFileTimeDE(sel->ft_write);
    std::wstring info_line =
        std::wstring(KindLongLabel(sel->kind)) + L"  \u2022  " +
        std::wstring(sel_ctx_lbl) + L"  \u2022  " +
        FormatFileSizeCompact(sel->file_size) + L"  \u2022  Original-Datum: " + dt_write;
    gr.DrawString(
        info_line.c_str(), -1, &fSmall,
        Gdiplus::RectF(metaRc.X + 10.0f * s, metaRc.Y + 25.0f * s, metaRc.Width - 20.0f * s, 19.0f * s),
        &sfVC, &subBr
    );
    ry += metaRc.Height + 6.0f * s;

    // Preview Mode Toggle Row (top-right directly above preview box: Prüfmodus lesbar <-> Geschwärzt testen)
    float prev_hdr_h = 24.0f * s;
    float pmode_w = std::min(rw, 224.0f * s);
    hit_preview_mode_ = Gdiplus::RectF(rx + rw - pmode_w, ry, pmode_w, prev_hdr_h);
    if (rw > pmode_w + 76.0f * s) {
        const wchar_t* ph_hint = preview_blackout_mode_
            ? L"Vorschau (Endkontrolle #000000):"
            : L"Vorschau (Original lesbar + Rahmen):";
        gr.DrawString(
            ph_hint, -1, &fSmall,
            Gdiplus::RectF(rx, ry, rw - pmode_w - 6.0f * s, prev_hdr_h),
            &sfVC, &mutedBr
        );
    }
    bool hov_pmode = (hover_zone_ == HZ_PREVIEW_MODE);
    uint32_t pm_bg = preview_blackout_mode_
        ? (hov_pmode ? t.commit_hover : t.commit_bg)
        : (hov_pmode ? t.btn_hover : t.card_bg);
    uint32_t pm_brd = preview_blackout_mode_ ? t.commit_bg : t.primary_bg;
    FillRRect(gr, hit_preview_mode_, 5.5f * s, Gdiplus::Color(pm_bg));
    DrawRRect(gr, hit_preview_mode_, 5.5f * s, Gdiplus::Color(pm_brd), 1.2f);
    const wchar_t* pmode_lbl = preview_blackout_mode_
        ? L"Vorschau: Geschw\u00E4rzt testen"
        : L"Vorschau: Pr\u00FCfmodus (lesbar)";
    gr.DrawString(pmode_lbl, -1, &fSmall, hit_preview_mode_, &sfC, preview_blackout_mode_ ? &whiteBr : &mainBr);
    ry += prev_hdr_h + 5.0f * s;

    // Reserve bottom area of Right Column for Findings Info Line + Page Navigation + 4 Action Buttons
    int nav_pages = GetNavPageCount(*sel);
    std::wstring cur_page_lbl = GetPageLabelFor(*sel, selected_page_);
    bool show_pager = (nav_pages > 1) || (sel->kind != privateshot::guard::GuardFileKind::IMAGE);

    float actions_h = 152.0f * s;
    float pager_h = show_pager ? (32.0f * s) : 0.0f;
    float found_h = 22.0f * s;
    float actions_top = col_right_.Y + col_right_.Height - actions_h - 10.0f * s;
    float pager_top = actions_top - (show_pager ? (pager_h + 6.0f * s) : 0.0f);
    float found_top = pager_top - (found_h + 6.0f * s);
    float prev_well_h = std::max(56.0f, found_top - ry - 4.0f * s);

    // Preview Canvas Well
    Gdiplus::RectF wellRc(rx, ry, rw, prev_well_h);
    FillRRect(gr, wellRc, 8.0f * s, Gdiplus::Color(t.canvas_well));
    DrawRRect(gr, wellRc, 8.0f * s, Gdiplus::Color(t.canvas_border), 1.0f);

    if (!preview_bgra_.empty() && preview_w_ > 0 && preview_h_ > 0) {
        float pad_in = 8.0f * s;
        float max_dw = std::max(32.0f, wellRc.Width - pad_in * 2.0f);
        float max_dh = std::max(32.0f, wellRc.Height - pad_in * 2.0f);
        float sc = std::min(max_dw / static_cast<float>(preview_w_), max_dh / static_cast<float>(preview_h_));
        float dw = static_cast<float>(preview_w_) * sc;
        float dh = static_cast<float>(preview_h_) * sc;
        float ox = wellRc.X + (wellRc.Width - dw) * 0.5f;
        float oy = wellRc.Y + (wellRc.Height - dh) * 0.5f;

        Gdiplus::Bitmap prevBmp(preview_w_, preview_h_, preview_w_ * 4, PixelFormat32bppARGB, preview_bgra_.data());
        gr.DrawImage(&prevBmp, Gdiplus::RectF(ox, oy, dw, dh));
        Gdiplus::Pen imgBorder(Gdiplus::Color(t.btn_border), 1.0f);
        gr.DrawRectangle(&imgBorder, ox, oy, dw, dh);

        // Draw readable semi-transparent inspection frames (or full #000000 blackout test when toggled)
        if (orig_page_w_ > 0 && orig_page_h_ > 0 &&
            (sel->status == privateshot::guard::GuardItemStatus::OPEN ||
             sel->status == privateshot::guard::GuardItemStatus::IGNORED ||
             sel->status == privateshot::guard::GuardItemStatus::COPY_CREATED)) {
            float rx_sc = dw / static_cast<float>(orig_page_w_);
            float ry_sc = dh / static_cast<float>(orig_page_h_);
            const BYTE rR = static_cast<BYTE>((t.redact_col >> 16) & 0xFF);
            const BYTE rG = static_cast<BYTE>((t.redact_col >> 8) & 0xFF);
            const BYTE rB = static_cast<BYTE>(t.redact_col & 0xFF);
            const BYTE vR = static_cast<BYTE>((t.review_col >> 16) & 0xFF);
            const BYTE vG = static_cast<BYTE>((t.review_col >> 8) & 0xFF);
            const BYTE vB = static_cast<BYTE>(t.review_col & 0xFF);

            for (const auto& r : preview_regions_) {
                float bx = ox + static_cast<float>(r.x) * rx_sc;
                float by_r = oy + static_cast<float>(r.y) * ry_sc;
                float bw = std::max(4.0f, static_cast<float>(r.w) * rx_sc);
                float bh = std::max(4.0f, static_cast<float>(r.h) * ry_sc);
                if (r.action == "REDACT") {
                    if (preview_blackout_mode_) {
                        Gdiplus::SolidBrush blackBr(Gdiplus::Color(255, 0, 0, 0));
                        gr.FillRectangle(&blackBr, bx, by_r, bw, bh);
                    } else {
                        Gdiplus::SolidBrush fb(Gdiplus::Color(42, rR, rG, rB));
                        gr.FillRectangle(&fb, bx, by_r, bw, bh);
                        Gdiplus::Pen pen(Gdiplus::Color(255, rR, rG, rB), 2.0f);
                        gr.DrawRectangle(&pen, bx, by_r, bw, bh);
                    }
                } else if (r.action == "REVIEW") {
                    Gdiplus::SolidBrush fb(Gdiplus::Color(38, vR, vG, vB));
                    Gdiplus::Pen pen(Gdiplus::Color(255, vR, vG, vB), 1.8f);
                    pen.SetDashStyle(Gdiplus::DashStyleDash);
                    gr.FillRectangle(&fb, bx, by_r, bw, bh);
                    gr.DrawRectangle(&pen, bx, by_r, bw, bh);
                }
            }
        }
    } else {
        std::wstring msg = preview_error_.empty() ? L"Lade Vorschau\u2026" : preview_error_;
        gr.DrawString(
            msg.c_str(), -1, &fBody,
            Gdiplus::RectF(wellRc.X + 16.0f * s, wellRc.Y + 16.0f * s, wellRc.Width - 32.0f * s, wellRc.Height - 32.0f * s),
            &sfC, &mutedBr
        );
    }

    // One-line detected words strip directly below preview (e.g. Gefunden: „Bolt Luch Lure“ (Name) • …)
    Gdiplus::RectF foundRc(rx, wellRc.Y + wellRc.Height + 4.0f * s, rw, found_h);
    FillRRect(gr, foundRc, 5.0f * s, Gdiplus::Color(t.card_bg));
    DrawRRect(gr, foundRc, 5.0f * s, Gdiplus::Color(t.card_border), 1.0f);
    {
        std::wstring found_line = BuildPreviewFindingsLine(*sel);
        gr.DrawString(
            found_line.c_str(), -1, &fSmall,
            Gdiplus::RectF(foundRc.X + 8.0f * s, foundRc.Y, foundRc.Width - 16.0f * s, foundRc.Height),
            &sfVC, &mainBr
        );
        if (!found_line.empty()) {
            RtlSecureZeroMemory(&found_line[0], found_line.size() * sizeof(wchar_t));
            found_line.clear();
        }
    }

    // Multi-Page Navigation Strip: [◀] Seite X / N — <page_label> [▶]
    if (show_pager) {
        Gdiplus::RectF pgBar(rx, pager_top, rw, pager_h);
        FillRRect(gr, pgBar, 6.5f * s, Gdiplus::Color(t.card_bg));
        DrawRRect(gr, pgBar, 6.5f * s, Gdiplus::Color(t.card_border), 1.0f);

        float nav_btn_w = 82.0f * s;
        hit_page_prev_ = Gdiplus::RectF(pgBar.X + 4.0f * s, pgBar.Y + 3.0f * s, nav_btn_w, pgBar.Height - 6.0f * s);
        hit_page_next_ = Gdiplus::RectF(pgBar.X + pgBar.Width - nav_btn_w - 4.0f * s, pgBar.Y + 3.0f * s, nav_btn_w, pgBar.Height - 6.0f * s);

        bool can_prev = (selected_page_ > 0);
        bool can_next = (selected_page_ + 1 < nav_pages);
        bool hov_prev = (can_prev && hover_zone_ == HZ_PAGE_PREV);
        bool hov_next = (can_next && hover_zone_ == HZ_PAGE_NEXT);

        FillRRect(gr, hit_page_prev_, 5.0f * s, Gdiplus::Color(!can_prev ? t.btn_disabled : (hov_prev ? t.btn_hover : t.btn_bg)));
        DrawRRect(gr, hit_page_prev_, 5.0f * s, Gdiplus::Color(!can_prev ? t.divider : t.btn_border), 1.0f);
        ui::DrawText(gr, L"\u25C0 Zur\u00FCck", fSecTitle, hit_page_prev_, &sfC, can_prev ? &mainBr : &mutedBr);

        FillRRect(gr, hit_page_next_, 5.0f * s, Gdiplus::Color(!can_next ? t.btn_disabled : (hov_next ? t.btn_hover : t.btn_bg)));
        DrawRRect(gr, hit_page_next_, 5.0f * s, Gdiplus::Color(!can_next ? t.divider : t.btn_border), 1.0f);
        ui::DrawText(gr, L"Weiter \u25B6", fSecTitle, hit_page_next_, &sfC, can_next ? &mainBr : &mutedBr);

        wchar_t pg_txt[256];
        swprintf_s(pg_txt, L"Seite %d / %d   \u2022   %s", selected_page_ + 1, nav_pages, cur_page_lbl.c_str());
        gr.DrawString(
            pg_txt, -1, &fSecTitle,
            Gdiplus::RectF(hit_page_prev_.X + nav_btn_w + 6.0f * s, pgBar.Y, pgBar.Width - (nav_btn_w + 10.0f * s) * 2.0f, pgBar.Height),
            &sfC, &mainBr
        );
    }

    // =========================================================================
    // Action Buttons + 1-Click Folder Exclusion at Bottom of Right Column
    // =========================================================================
    bool file_usable = (sel->status != privateshot::guard::GuardItemStatus::DELETED);
    bool can_excl_folder = !sel->file_path.empty();
    float btn_h1 = 33.0f * s;
    float btn_gap = 5.5f * s;
    float ay = actions_top;

    // 1. "Im Editor bearbeiten & schwärzen"
    hit_act_edit_ = Gdiplus::RectF(rx, ay, rw, btn_h1);
    bool hov_edit = (file_usable && hover_zone_ == HZ_ACT_EDIT);
    FillRRect(gr, hit_act_edit_, 6.5f * s,
              Gdiplus::Color(!file_usable ? t.btn_disabled : (hov_edit ? t.primary_hover : t.primary_bg)));
    gr.DrawString(
        L"1. Im Editor bearbeiten & schw\u00E4rzen",
        -1, &fBtn, hit_act_edit_, &sfC, file_usable ? &whiteBr : &mutedBr
    );
    ay += btn_h1 + btn_gap;

    // 2. "Sofort schwärzen & Original ersetzen"
    hit_act_replace_ = Gdiplus::RectF(rx, ay, rw, btn_h1);
    bool hov_rep = (file_usable && hover_zone_ == HZ_ACT_REPLACE);
    FillRRect(gr, hit_act_replace_, 6.5f * s,
              Gdiplus::Color(!file_usable ? t.btn_disabled : (hov_rep ? t.commit_hover : t.commit_bg)));
    const bool mail_selected = (sel->kind == privateshot::guard::GuardFileKind::MSG ||
                                sel->kind == privateshot::guard::GuardFileKind::EML);
    // Incomplete files always become a copy, whatever the replace mode says
    const bool copy_next = mail_selected || replace_mode_ != privateshot::guard::GuardReplaceMode::REPLACE_ORIGINAL ||
                           sel->pages_not_checked > 0 || !sel->export_complete;
    std::wstring rep_lbl = mail_selected
        ? L"2. Sofort schw\u00E4rzen & als _geschwaerzt.pdf speichern"
        : (copy_next ? L"2. Sofort schw\u00E4rzen & Kopie erstellen"
                     : L"2. Sofort schw\u00E4rzen & Original ersetzen (Zeitstempel behalten)");
    gr.DrawString(rep_lbl.c_str(), -1, &fBtn, hit_act_replace_, &sfC, file_usable ? &whiteBr : &mutedBr);
    ay += btn_h1 + btn_gap;

    // Row 3: [3. Datei löschen… ▾]  +  [4. Unbedenklich / Ignorieren]
    float half_w = (rw - btn_gap) * 0.5f;
    float btn_h2 = 32.0f * s;
    hit_act_delete_ = Gdiplus::RectF(rx, ay, half_w, btn_h2);
    hit_act_ignore_ = Gdiplus::RectF(rx + half_w + btn_gap, ay, half_w, btn_h2);

    bool hov_del = (file_usable && hover_zone_ == HZ_ACT_DELETE);
    FillRRect(gr, hit_act_delete_, 6.5f * s,
              Gdiplus::Color(!file_usable ? t.btn_disabled : (hov_del ? t.redact_col : t.btn_bg)));
    DrawRRect(gr, hit_act_delete_, 6.5f * s,
              Gdiplus::Color(!file_usable ? t.divider : t.redact_col), 1.2f);
    Gdiplus::SolidBrush delTxtBr(Gdiplus::Color(!file_usable ? t.text_muted : (hov_del ? 0xFFFFFFFF : t.redact_col)));
    ui::DrawText(gr, L"3. Datei l\u00F6schen\u2026 \u25BE", fBtn, hit_act_delete_, &sfC, &delTxtBr);

    bool hov_ign = (file_usable && hover_zone_ == HZ_ACT_IGNORE);
    FillRRect(gr, hit_act_ignore_, 6.5f * s,
              Gdiplus::Color(!file_usable ? t.btn_disabled : (hov_ign ? t.btn_hover : t.btn_bg)));
    DrawRRect(gr, hit_act_ignore_, 6.5f * s,
              Gdiplus::Color(!file_usable ? t.divider : (hov_ign ? t.primary_bg : t.btn_border)), 1.0f);
    gr.DrawString(L"4. Unbedenklich / Ignorieren", -1, &fBtn, hit_act_ignore_, &sfC, file_usable ? &mainBr : &mutedBr);
    ay += btn_h2 + btn_gap;

    // Row 4: [⊘ Ordner ausschließen]
    float btn_h3 = std::max(30.0f * s, col_right_.Y + col_right_.Height - ay - 10.0f * s);
    hit_act_exclude_folder_ = Gdiplus::RectF(rx, ay, rw, btn_h3);
    bool hov_excl = (can_excl_folder && hover_zone_ == HZ_ACT_EXCLUDE_FOLDER);
    FillRRect(gr, hit_act_exclude_folder_, 6.5f * s,
              Gdiplus::Color(!can_excl_folder ? t.btn_disabled : (hov_excl ? t.btn_hover : t.card_bg)));
    DrawRRect(gr, hit_act_exclude_folder_, 6.5f * s,
              Gdiplus::Color(!can_excl_folder ? t.divider : (hov_excl ? t.primary_bg : t.btn_border)), hov_excl ? 1.3f : 1.0f);

    std::wstring sel_parent = ExtractParentFolder(sel->file_path);
    std::wstring sel_leaf = (!sel_parent.empty() && !IsBareDriveRootPath(sel_parent)) ? ExtractLeafName(sel_parent) : L"";
    std::wstring excl_lbl = sel_leaf.empty()
        ? L"\u2298 Ordner ausschlie\u00DFen"
        : (L"\u2298 Ordner ausschlie\u00DFen  \u2022  \u201E" + sel_leaf + L"\u201C");
    ui::DrawText(
        gr, excl_lbl.c_str(), fBtn,
        Gdiplus::RectF(hit_act_exclude_folder_.X + 8.0f * s, hit_act_exclude_folder_.Y, hit_act_exclude_folder_.Width - 16.0f * s, hit_act_exclude_folder_.Height),
        &sfC, can_excl_folder ? &mainBr : &mutedBr
    );
}

bool FileGuardView::OnMouseMove(HWND hwnd, float fx, float fy) {
    if (!active_tab_is_guard_) return false;

    if (dragging_mid_scroll_) {
        if (mid_max_scroll_ > 0 && mid_scroll_track_rc_.Height > 1.0f) {
            float usable = std::max(1.0f, mid_scroll_track_rc_.Height - mid_scroll_thumb_rc_.Height);
            float delta_ratio = (fy - drag_scroll_start_fy_) / usable;
            int next_scroll = drag_scroll_start_val_ + static_cast<int>(std::round(delta_ratio * static_cast<float>(mid_max_scroll_)));
            list_scroll_ = std::max(0, std::min(mid_max_scroll_, next_scroll));
        }
        SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32649))); // IDC_HAND
        if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
        return true;
    }

    if (dragging_roots_scroll_) {
        if (roots_max_scroll_ > 0 && roots_scroll_track_rc_.Height > 1.0f) {
            float usable = std::max(1.0f, roots_scroll_track_rc_.Height - roots_scroll_thumb_rc_.Height);
            float delta_ratio = (fy - drag_scroll_start_fy_) / usable;
            int next_scroll = drag_scroll_start_val_ + static_cast<int>(std::round(delta_ratio * static_cast<float>(roots_max_scroll_)));
            roots_scroll_ = std::max(0, std::min(roots_max_scroll_, next_scroll));
        }
        SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32649))); // IDC_HAND
        if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
        return true;
    }

    int nz = HZ_NONE;
    int nidx = -1;
    uint64_t nuid = 0;

    if (PtInRectF(hit_refresh_drives_, fx, fy)) nz = HZ_REFRESH_DRIVES;
    else if (PtInRectF(hit_add_folder_, fx, fy)) nz = HZ_ADD_FOLDER;
    else if (PtInRectF(hit_live_toggle_, fx, fy)) nz = HZ_LIVE_TOGGLE;
    else if (!cached_progress_.scanning && PtInRectF(hit_scan_start_, fx, fy)) nz = HZ_SCAN_START;
    else if (cached_progress_.scanning && PtInRectF(hit_scan_stop_, fx, fy)) nz = HZ_SCAN_STOP;
    else if (PtInRectF(hit_diag_toggle_, fx, fy)) nz = HZ_DIAG_TOGGLE;
    else if (cached_open_count_ > 0 && PtInRectF(hit_ignore_all_, fx, fy)) nz = HZ_IGNORE_ALL;
    else if (PtInRectF(hit_clear_resolved_, fx, fy)) nz = HZ_CLEAR_RESOLVED;
    else if (PtInRectF(hit_preview_mode_, fx, fy)) nz = HZ_PREVIEW_MODE;
    else if (PtInRectF(hit_page_prev_, fx, fy)) nz = HZ_PAGE_PREV;
    else if (PtInRectF(hit_page_next_, fx, fy)) nz = HZ_PAGE_NEXT;
    else if (PtInRectF(hit_act_edit_, fx, fy)) nz = HZ_ACT_EDIT;
    else if (PtInRectF(hit_act_replace_, fx, fy)) nz = HZ_ACT_REPLACE;
    else if (PtInRectF(hit_act_delete_, fx, fy)) nz = HZ_ACT_DELETE;
    else if (PtInRectF(hit_act_ignore_, fx, fy)) nz = HZ_ACT_IGNORE;
    else if (PtInRectF(hit_act_exclude_folder_, fx, fy)) nz = HZ_ACT_EXCLUDE_FOLDER;
    else if (mid_max_scroll_ > 0 && PtInRectF(mid_scroll_track_rc_, fx, fy)) {
        if (fy >= mid_scroll_thumb_rc_.Y && fy <= mid_scroll_thumb_rc_.Y + mid_scroll_thumb_rc_.Height) {
            nz = HZ_MID_SCROLL_THUMB;
        } else {
            nz = HZ_MID_SCROLL_TRACK;
        }
    } else if (roots_max_scroll_ > 0 && PtInRectF(roots_scroll_track_rc_, fx, fy)) {
        if (fy >= roots_scroll_thumb_rc_.Y && fy <= roots_scroll_thumb_rc_.Y + roots_scroll_thumb_rc_.Height) {
            nz = HZ_ROOTS_SCROLL_THUMB;
        } else {
            nz = HZ_ROOTS_SCROLL_TRACK;
        }
    }

    if (nz == HZ_NONE) {
        for (int m = 0; m < 3; ++m) {
            if (PtInRectF(hit_filter_modes_[m], fx, fy)) {
                nz = HZ_FILTER_MODE;
                nidx = m;
                break;
            }
        }
    }
    if (nz == HZ_NONE) {
        for (size_t i = 0; i < hit_drives_.size(); ++i) {
            if (PtInRectF(hit_drives_[i].rect, fx, fy)) {
                nz = HZ_DRIVE_ITEM;
                nidx = static_cast<int>(i);
                break;
            }
        }
    }
    if (nz == HZ_NONE && PtInRectF(roots_list_clip_, fx, fy)) {
        for (size_t i = 0; i < hit_roots_.size(); ++i) {
            if (PtInRectF(hit_roots_[i].remove_rect, fx, fy)) {
                nz = HZ_ROOT_REMOVE;
                nidx = static_cast<int>(i);
                break;
            }
        }
        if (nz == HZ_NONE) {
            for (size_t j = 0; j < hit_excluded_remove_.size(); ++j) {
                if (PtInRectF(hit_excluded_remove_[j].remove_rect, fx, fy)) {
                    nz = HZ_EXCLUDED_REMOVE;
                    nidx = static_cast<int>(j);
                    break;
                }
            }
        }
    }
    if (nz == HZ_NONE && PtInRectF(mid_list_clip_, fx, fy)) {
        for (const auto& fc : hit_findings_) {
            if (PtInRectF(fc.rect, fx, fy)) {
                nz = HZ_FINDING_CARD;
                nuid = fc.uid;
                break;
            }
        }
    }

    if (nz != HZ_NONE) {
        SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32649))); // IDC_HAND
    }

    if (nz != hover_zone_ || nidx != hover_index_ || nuid != hover_uid_) {
        hover_zone_ = nz;
        hover_index_ = nidx;
        hover_uid_ = nuid;
        if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
        return true;
    }
    return (nz != HZ_NONE);
}

bool FileGuardView::OnMouseLeave(HWND hwnd) {
    if (dragging_mid_scroll_ || dragging_roots_scroll_) return false;
    if (hover_zone_ != HZ_NONE || hover_index_ != -1 || hover_uid_ != 0) {
        hover_zone_ = HZ_NONE;
        hover_index_ = -1;
        hover_uid_ = 0;
        if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
        return true;
    }
    return false;
}

bool FileGuardView::OnLButtonDown(HWND hwnd, float fx, float fy, float ui_scale) {
    (void)ui_scale;
    if (!active_tab_is_guard_ || !initialized_) return false;

    if (PtInRectF(hit_refresh_drives_, fx, fy)) {
        RefreshFromController(true);
        InvalidateRect(hwnd, nullptr, FALSE);
        return true;
    }

    for (const auto& d : hit_drives_) {
        if (PtInRectF(d.rect, fx, fy)) {
            if (d.active) {
                std::wstring dkey = NormPathKey(d.root_path);
                bool removed_exact = false;
                for (const auto& wr : watched_roots_) {
                    if (NormPathKey(wr) == dkey) {
                        controller_.RemoveWatchedRoot(wr);
                        removed_exact = true;
                    }
                }
                if (!removed_exact) controller_.RemoveWatchedRoot(d.root_path);
                status_banner_ = L"\u00DCberwachung entfernt: " + d.root_path;
                status_banner_ok_ = true;
            } else {
                controller_.AddWatchedRoot(d.root_path);
                status_banner_ = L"\u2713 Laufwerk zur \u00DCberwachung ausgew\u00E4hlt: " + d.root_path;
                status_banner_ok_ = true;
            }
            RefreshFromController(false);
            InvalidateRect(hwnd, nullptr, FALSE);
            return true;
        }
    }

    if (PtInRectF(hit_add_folder_, fx, fy)) {
        ActionBrowseAndAddFolder(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
        return true;
    }

    // Left column roots scrollbar thumb / track interaction
    if (roots_max_scroll_ > 0 && PtInRectF(roots_scroll_track_rc_, fx, fy)) {
        bool on_thumb = (fy >= roots_scroll_thumb_rc_.Y && fy <= roots_scroll_thumb_rc_.Y + roots_scroll_thumb_rc_.Height);
        if (!on_thumb) {
            float usable = std::max(1.0f, roots_scroll_track_rc_.Height - roots_scroll_thumb_rc_.Height);
            float rel = std::max(0.0f, std::min(1.0f, (fy - roots_scroll_track_rc_.Y - roots_scroll_thumb_rc_.Height * 0.5f) / usable));
            roots_scroll_ = static_cast<int>(std::round(rel * static_cast<float>(roots_max_scroll_)));
        }
        dragging_roots_scroll_ = true;
        drag_scroll_start_fy_ = fy;
        drag_scroll_start_val_ = roots_scroll_;
        if (hwnd) {
            SetCapture(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return true;
    }

    if (PtInRectF(roots_list_clip_, fx, fy)) {
        for (const auto& rr : hit_roots_) {
            if (PtInRectF(rr.remove_rect, fx, fy)) {
                controller_.RemoveWatchedRoot(rr.path);
                status_banner_ = L"Pfad aus \u00DCberwachung entfernt: " + rr.path;
                status_banner_ok_ = true;
                RefreshFromController(false);
                InvalidateRect(hwnd, nullptr, FALSE);
                return true;
            }
        }
        for (const auto& ex : hit_excluded_remove_) {
            if (PtInRectF(ex.remove_rect, fx, fy)) {
                controller_.RemoveExcludedFolder(ex.path);
                status_banner_ = L"\u2713 Ordner-Ausschluss aufgehoben: " + ex.path;
                status_banner_ok_ = true;
                RefreshFromController(false);
                InvalidateRect(hwnd, nullptr, FALSE);
                return true;
            }
        }
    }

    if (PtInRectF(hit_live_toggle_, fx, fy)) {
        bool next = !controller_.IsLiveWatchEnabled();
        if (next && watched_roots_.empty()) {
            ActionBrowseAndAddFolder(hwnd);
            if (watched_roots_.empty()) {
                InvalidateRect(hwnd, nullptr, FALSE);
                return true;
            }
        }
        controller_.SetLiveWatchEnabled(next);
        status_banner_ = next
            ? L"\u2713 Echtzeit-Datei\u00FCberwachung (ReadDirectoryChangesW) aktiviert."
            : L"Echtzeit-Datei\u00FCberwachung pausiert.";
        status_banner_ok_ = true;
        RefreshFromController(false);
        InvalidateRect(hwnd, nullptr, FALSE);
        return true;
    }

    if (!cached_progress_.scanning && PtInRectF(hit_scan_start_, fx, fy)) {
        if (watched_roots_.empty()) {
            ActionBrowseAndAddFolder(hwnd);
        }
        if (!watched_roots_.empty()) {
            controller_.StartScanAllRoots();
            status_banner_ = L"Bestandspr\u00FCfung gestartet\u2026";
            status_banner_ok_ = true;
            RefreshFromController(false);
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return true;
    }

    if (cached_progress_.scanning && PtInRectF(hit_scan_stop_, fx, fy)) {
        controller_.StopScan();
        status_banner_ = L"Scan gestoppt.";
        status_banner_ok_ = true;
        RefreshFromController(false);
        InvalidateRect(hwnd, nullptr, FALSE);
        return true;
    }

    if (PtInRectF(hit_diag_toggle_, fx, fy)) {
        if (diag_toggle_cb_) {
            DiagPipeUiStatus cur = diag_status_cb_ ? diag_status_cb_() : DiagPipeUiStatus{};
            bool next_on = !cur.running;
            std::wstring err;
            bool ok = diag_toggle_cb_(next_on, err);
            if (ok) {
                status_banner_ = next_on
                    ? L"Lokale Diagnose-Pipe aktiviert (SID-DACL + DPAPI gesch\u00FCtzt, 0 Netzwerk)."
                    : L"Lokale Diagnose-Pipe deaktiviert & Sitzungs-Token gel\u00F6scht.";
                status_banner_ok_ = true;
            } else {
                status_banner_ = L"\u26A0 Diagnose-Pipe konnte nicht gestartet werden: " + (err.empty() ? L"Fehler" : err);
                status_banner_ok_ = false;
            }
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return true;
    }

    static constexpr privateshot::guard::GuardFilterMode kFilterModes[3] = {
        privateshot::guard::GuardFilterMode::CONTEXT_GDPR,
        privateshot::guard::GuardFilterMode::HARD_PII_ONLY,
        privateshot::guard::GuardFilterMode::ALL_FINDINGS
    };
    for (int m = 0; m < 3; ++m) {
        if (PtInRectF(hit_filter_modes_[m], fx, fy)) {
            controller_.SetFilterMode(kFilterModes[m]);
            list_scroll_ = 0;
            RefreshFromController(false);
            InvalidateRect(hwnd, nullptr, FALSE);
            return true;
        }
    }

    if (cached_open_count_ > 0 && PtInRectF(hit_ignore_all_, fx, fy)) {
        ActionIgnoreAllOpen(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
        return true;
    }

    if (PtInRectF(hit_clear_resolved_, fx, fy)) {
        bool has_resolved = false;
        for (const auto& f : findings_) {
            if (f.status != privateshot::guard::GuardItemStatus::OPEN) { has_resolved = true; break; }
        }
        if (has_resolved) {
            controller_.ClearResolvedFindings();
            RefreshFromController(false);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return true;
    }

    // Middle column findings scrollbar thumb / track interaction
    if (mid_max_scroll_ > 0 && PtInRectF(mid_scroll_track_rc_, fx, fy)) {
        bool on_thumb = (fy >= mid_scroll_thumb_rc_.Y && fy <= mid_scroll_thumb_rc_.Y + mid_scroll_thumb_rc_.Height);
        if (!on_thumb) {
            float usable = std::max(1.0f, mid_scroll_track_rc_.Height - mid_scroll_thumb_rc_.Height);
            float rel = std::max(0.0f, std::min(1.0f, (fy - mid_scroll_track_rc_.Y - mid_scroll_thumb_rc_.Height * 0.5f) / usable));
            list_scroll_ = static_cast<int>(std::round(rel * static_cast<float>(mid_max_scroll_)));
        }
        dragging_mid_scroll_ = true;
        drag_scroll_start_fy_ = fy;
        drag_scroll_start_val_ = list_scroll_;
        if (hwnd) {
            SetCapture(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return true;
    }

    if (PtInRectF(mid_list_clip_, fx, fy)) {
        for (const auto& fc : hit_findings_) {
            if (PtInRectF(fc.rect, fx, fy)) {
                if (selected_uid_ != fc.uid) {
                    selected_uid_ = fc.uid;
                    const auto* sel = FindSelected();
                    selected_page_ = (sel && !sel->pages.empty()) ? std::max(0, sel->pages[0].page_index) : 0;
                    LoadPreviewForSelection();
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return true;
            }
        }
    }

    if (PtInRectF(hit_preview_mode_, fx, fy)) {
        preview_blackout_mode_ = !preview_blackout_mode_;
        InvalidateRect(hwnd, nullptr, FALSE);
        return true;
    }

    const auto* sel = FindSelected();
    if (sel) {
        int nav_pages = GetNavPageCount(*sel);
        if (selected_page_ > 0 && PtInRectF(hit_page_prev_, fx, fy)) {
            --selected_page_;
            LoadPreviewForSelection();
            InvalidateRect(hwnd, nullptr, FALSE);
            return true;
        }
        if (selected_page_ + 1 < nav_pages && PtInRectF(hit_page_next_, fx, fy)) {
            ++selected_page_;
            LoadPreviewForSelection();
            InvalidateRect(hwnd, nullptr, FALSE);
            return true;
        }
        if (sel->status != privateshot::guard::GuardItemStatus::DELETED) {
            if (PtInRectF(hit_act_edit_, fx, fy)) {
                ActionEditInScreenshotEditor(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
                return true;
            }
            if (PtInRectF(hit_act_replace_, fx, fy)) {
                ActionInstantRedactAndReplace(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
                return true;
            }
            if (PtInRectF(hit_act_delete_, fx, fy)) {
                ActionOpenDeleteMenu(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
                return true;
            }
            if (PtInRectF(hit_act_ignore_, fx, fy)) {
                ActionIgnoreSelected(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
                return true;
            }
        }
        if (!sel->file_path.empty() && PtInRectF(hit_act_exclude_folder_, fx, fy)) {
            ActionExcludeSelectedFolder(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
            return true;
        }
    }

    return false;
}

bool FileGuardView::OnLButtonUp(HWND hwnd, float fx, float fy) {
    (void)fx;
    (void)fy;
    if (dragging_mid_scroll_ || dragging_roots_scroll_) {
        dragging_mid_scroll_ = false;
        dragging_roots_scroll_ = false;
        ReleaseCapture();
        if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
        return true;
    }
    return false;
}

bool FileGuardView::OnMouseWheel(HWND hwnd, float fx, float fy, int wheel_delta, float ui_scale) {
    if (!active_tab_is_guard_) return false;
    int step = static_cast<int>(std::round(52.0f * ui_scale));

    if (PtInRectF(roots_list_clip_, fx, fy) && roots_content_h_ > 0) {
        roots_scroll_ -= (wheel_delta / 120) * step;
        roots_scroll_ = std::max(0, std::min(roots_max_scroll_, roots_scroll_));
        if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
        return true;
    }

    if (PtInRectF(col_mid_, fx, fy) && !visible_indices_.empty()) {
        list_scroll_ -= (wheel_delta / 120) * step;
        list_scroll_ = std::max(0, std::min(mid_max_scroll_, list_scroll_));
        if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
        return true;
    }

    return false;
}

bool FileGuardView::OnKeyDown(HWND hwnd, WPARAM vk) {
    if (!active_tab_is_guard_ || visible_indices_.empty()) return false;

    if (vk == VK_UP || vk == VK_DOWN || vk == VK_PRIOR || vk == VK_NEXT || vk == VK_HOME || vk == VK_END) {
        int n = static_cast<int>(visible_indices_.size());
        int cur_pos = 0;
        for (int i = 0; i < n; ++i) {
            size_t idx = visible_indices_[static_cast<size_t>(i)];
            if (idx < findings_.size() && findings_[idx].uid == selected_uid_) {
                cur_pos = i;
                break;
            }
        }
        float card_step = 95.0f * std::max(0.90f, last_ui_scale_);
        int page_items = std::max(1, static_cast<int>(std::floor(
            ((mid_list_clip_.Height > 40.0f) ? mid_list_clip_.Height : 420.0f) / card_step
        )));

        int next_pos = cur_pos;
        if (vk == VK_UP) next_pos = std::max(0, cur_pos - 1);
        else if (vk == VK_DOWN) next_pos = std::min(n - 1, cur_pos + 1);
        else if (vk == VK_PRIOR) next_pos = std::max(0, cur_pos - page_items);
        else if (vk == VK_NEXT) next_pos = std::min(n - 1, cur_pos + page_items);
        else if (vk == VK_HOME) next_pos = 0;
        else if (vk == VK_END) next_pos = n - 1;

        int prev_scroll = list_scroll_;
        uint64_t next_uid = findings_[visible_indices_[static_cast<size_t>(next_pos)]].uid;
        bool uid_changed = (next_uid != selected_uid_);
        selected_uid_ = next_uid;
        if (uid_changed) {
            const auto* sel = FindSelected();
            selected_page_ = (sel && !sel->pages.empty()) ? std::max(0, sel->pages[0].page_index) : 0;
            LoadPreviewForSelection();
        }
        EnsureSelectedCardVisible();
        if ((uid_changed || list_scroll_ != prev_scroll) && hwnd) {
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return true;
    }

    const auto* sel = FindSelected();
    if (sel && (vk == VK_LEFT || vk == VK_RIGHT)) {
        int nav_pages = GetNavPageCount(*sel);
        if (vk == VK_LEFT && selected_page_ > 0) {
            --selected_page_;
            LoadPreviewForSelection();
            if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
            return true;
        }
        if (vk == VK_RIGHT && selected_page_ + 1 < nav_pages) {
            ++selected_page_;
            LoadPreviewForSelection();
            if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
            return true;
        }
    }

    return false;
}

} // namespace guard_ui
} // namespace privateshot
