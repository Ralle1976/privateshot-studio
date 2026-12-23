#pragma once

// PrivateShot v3.0 Modern 4-Zone Studio UI Module
// Pure Win32 + GDI+ (0 network DLLs). Keeps main_win32.cpp clean by isolating:
//   - 48px single-row header bar (mode switch, capture group, undo/redo, zoom, export, settings)
//   - 38px dynamic context properties bar (tool-specific pills + HSV/Hex color trigger)
//   - 54px left tool rail (11 hand-drawn GDI+ vector tool icons + shortcut badges + tooltip)
//   - 310px collapsible right Studio sidebar (DSGVO-Schutz block + Ebenen/Layers list)
//   - 28px slim status bar (resolution, zoom, tool, live pipette HEX/RGB, 0 Netzwerk-DLLs, RAM)
//   - HSV/Hex/RGB Color-Picker popover (2D SV square + Hue bar + 8 Studio + 6 Recent swatches)
//   - Live 9x9 Pipette Magnifier Loupe & Canvas selection/crop overlays

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "annotation_ops.h"
#include "privateshot_inference.h"
#include "redaction_ops.h"

namespace privateshot {
namespace v3 {

// Context-bar & Studio-specific command IDs (disjoint from the app shell's ControlIds 1001..1048, win32_app_state.h)
enum StudioCmdIds : int {
    SCMD_NONE = 0,
    SCMD_COLOR_PICKER_TOGGLE = 2001,
    SCMD_QUICK_PIPETTE = 2002,
    SCMD_COPY_HEX = 2003,
    SCMD_SIDEBAR_TOGGLE = 2004,
    SCMD_ZOOM_RESET = 2005,

    // Redaction styles (M)
    SCMD_REDACT_BLACKOUT = 2010,
    SCMD_REDACT_PIXELATE = 2011,
    SCMD_REDACT_BLUR = 2012,
    SCMD_REDACT_SMARTFILL = 2013,
    SCMD_SMARTFILL_AUTO = 2014,
    SCMD_SMARTFILL_PIPETTE = 2015,

    // Arrow styles (A)
    SCMD_ARROW_STRAIGHT = 2020,
    SCMD_ARROW_CURVED = 2021,
    SCMD_ARROW_DOUBLE = 2022,
    SCMD_ARROW_LINE = 2023,
    SCMD_ARROW_CALLOUT = 2024,
    SCMD_TOGGLE_SHADOW = 2025,

    // Shape styles (R)
    SCMD_SHAPE_RECT = 2030,
    SCMD_SHAPE_ROUNDED = 2031,
    SCMD_SHAPE_ELLIPSE = 2032,
    SCMD_SHAPE_SPOTLIGHT = 2033,
    SCMD_TOGGLE_FILLED = 2034,

    // Stroke widths
    SCMD_STROKE_2 = 2040,
    SCMD_STROKE_4 = 2041,
    SCMD_STROKE_6 = 2042,
    SCMD_STROKE_10 = 2043,
    SCMD_STROKE_16 = 2044,

    // Opacity levels
    SCMD_OPACITY_40 = 2050,
    SCMD_OPACITY_75 = 2051,
    SCMD_OPACITY_100 = 2052,

    // Font sizes & Text/StepBadge options
    SCMD_FONT_16 = 2060,
    SCMD_FONT_22 = 2061,
    SCMD_FONT_30 = 2062,
    SCMD_TOGGLE_TEXT_PILL = 2063,
    SCMD_STEP_RESET = 2064,

    // Fill tool options (G)
    SCMD_FILL_FLOOD = 2070,
    SCMD_FILL_BOX = 2071,
    SCMD_TOL_8 = 2072,
    SCMD_TOL_20 = 2073,
    SCMD_TOL_36 = 2074,
    SCMD_TOL_54 = 2075,

    // Crop options (C)
    SCMD_CROP_APPLY = 2080,
    SCMD_CROP_RESET = 2081,

    // Selection quick actions (V)
    SCMD_SEL_DUPLICATE = 2090,
    SCMD_SEL_DELETE = 2091,

    // Layer filter pills
    SCMD_FILTER_ALL = 2100,
    SCMD_FILTER_MASKS = 2101,
    SCMD_FILTER_VECTORS = 2102,
};

struct StudioTheme {
    uint32_t win_bg = 0xFF121418;
    uint32_t header_bg = 0xFF181B21;
    uint32_t context_bg = 0xFF1C2027;
    uint32_t rail_bg = 0xFF181B21;
    uint32_t canvas_well = 0xFF0E1014;
    uint32_t canvas_border = 0xFF252A34;
    uint32_t sidebar_bg = 0xFF181B21;
    uint32_t status_bg = 0xFF14171C;
    uint32_t divider = 0xFF2A2F3A;

    uint32_t surface_bg = 0xFF232832;
    uint32_t surface_hover = 0xFF2C3340;
    uint32_t surface_disabled = 0xFF1A1E25;
    uint32_t surface_border = 0xFF343B49;

    uint32_t accent_cyan = 0xFF06B6D4;
    uint32_t accent_cyan_bg = 0xFF143540;
    uint32_t accent_cyan_fg = 0xFF67E8F9;

    uint32_t primary_bg = 0xFF2563EB;
    uint32_t primary_hover = 0xFF1D4ED8;
    uint32_t primary_fg = 0xFFFFFFFF;

    uint32_t text_main = 0xFFF3F4F6;
    uint32_t text_sub = 0xFFCBD5E1;
    uint32_t text_muted = 0xFF94A3B8;

    uint32_t redact_col = 0xFFEF4444;
    uint32_t review_col = 0xFFF59E0B;
    uint32_t safe_col = 0xFF22C55E;

    uint32_t popover_bg = 0xFF1E222B;
    uint32_t popover_border = 0xFF3B4354;

    bool dark_mode = true;
    int cvd_mode = 0;
    bool show_patterns = true;
    const wchar_t* cvd_short = L"Standard";
    const wchar_t* cvd_legend = L"";
};

StudioTheme MakeStudioTheme(bool dark_mode, int cvd_mode, bool show_patterns);

constexpr std::array<uint32_t, 8> kCuratedStudioSwatches = {
    0xFFEF4444u, // Signal Red
    0xFFF97316u, // Vivid Orange
    0xFFFACC15u, // Highlighter Yellow
    0xFF22C55Eu, // Emerald Green
    0xFF06B6D4u, // Studio Cyan
    0xFF3B82F6u, // Cobalt Blue
    0xFFA855F7u, // Studio Violet
    0xFF0F172Au, // Deep Ink
};

// The single view state per open image (hook B-5: offset, scale and mode live
// separately from drawing; a future minimap or scrollbars dock to this struct).
// Scale 0 is the fit mode: pan (0, 0) IS the fit mode (invariant 1) - a pan or
// zoom gesture is what leaves it. The layout clamps the scale to the 10% floor
// (400% cap) and the pan so one image row/column stays visible (invariant 6);
// in explicit mode both survive a banner change (invariant 8).
struct EditorView {
    float pan_x = 0.0f;
    float pan_y = 0.0f;
    float scale = 0.0f;  // 0 = einpassen; explicit floor 10%, cap 400%
};

inline constexpr float kEditorMinZoom = 0.10f;  // below it: pan, don't shrink further
inline constexpr float kEditorMaxZoom = 4.0f;

struct StudioState {
    StudioTool active_tool = StudioTool::Redact;
    std::vector<AnnotationItem> annotations;
    CropRect crop{};
    CropRect crop_draft{};
    bool cropping_drag = false;
    uint64_t next_ann_id = 1;
    int selected_ann_idx = -1;
    int hover_ann_idx = -1;

    // Color & HSV Picker
    uint32_t active_color_argb = 0xFFEF4444u;
    float picker_h = 0.0f;
    float picker_s = 0.715f;
    float picker_v = 0.937f;
    std::vector<uint32_t> recent_colors;
    bool color_picker_open = false;
    bool dragging_sv = false;
    bool dragging_hue = false;

    // Tool options
    bool smartfill_use_pipette = false;
    ArrowStyle arrow_style = ArrowStyle::Curved;
    ShapeStyle shape_style = ShapeStyle::RoundedRect;
    bool shape_filled = false;
    float stroke_width = 4.0f;
    float highlighter_width = 16.0f;
    bool drop_shadow = true;
    uint8_t pen_opacity = 255;
    uint8_t highlighter_opacity = 102; // 40%
    int font_size = 22;
    bool text_bg_pill = true;
    int step_counter = 1;
    bool fill_box_mode = false; // false = FloodFill, true = FillBox
    int fill_tolerance = 20;
    uint8_t fill_opacity = 255;

    // Viewport & sidebar
    EditorView view;  // the single view state per open image (hook B-5)
    bool sidebar_collapsed = false;
    int layer_filter = 0; // 0=Alle, 1=Masken, 2=Vektor
    int layers_scroll = 0;
    int layers_content_h = 0;

    // Live pipette / cursor state
    bool cursor_on_image = false;
    int cursor_img_x = 0;
    int cursor_img_y = 0;
    float cursor_win_x = 0.0f;
    float cursor_win_y = 0.0f;
    uint32_t hovered_pixel_argb = 0xFF000000u;
    bool has_hovered_pixel = false;
    bool force_show_loupe = false;

    // Interactive drawing / editing
    bool drawing_ann = false;
    AnnotationItem draft_ann{};
    bool dragging_ann = false;
    HandleKind drag_handle = HandleKind::None;
    float drag_last_img_x = 0.0f;
    float drag_last_img_y = 0.0f;
    bool drag_moved = false;

    // Native Win32 inline text editor
    HWND inline_edit = nullptr;
    int editing_ann_idx = -1;
    float inline_img_x = 0.0f;
    float inline_img_y = 0.0f;

    // Cached WYSIWYG composite preview
    uint64_t preview_rev = 1;
    uint64_t rendered_rev = 0;
    std::vector<uint8_t> preview_bgra;
    int preview_w = 0;
    int preview_h = 0;

    // Hover tracking
    int hover_header_id = 0;
    int hover_rail_tool = -1;
    int hover_ctx_id = 0;
    int hover_sb_btn_id = 0;
    int hover_layer_idx = -1;
    int hover_layer_sub = 0; // 0=body, 1=eye, 2=delete
    bool hover_sidebar_toggle = false;
    bool hover_picker_copy = false;
    int hover_studio_swatch = -1;
    int hover_recent_swatch = -1;
    uint64_t hover_tray_slot_id = 0;
    uint64_t hover_tray_close_id = 0;
    bool hover_tray_wipe_all = false;

    // Wave 22: Keyboard-First Rapid Doubt Review & Hold-to-Compare
    int focused_review_idx = -1;
    bool compare_peek_active = false;

    void MarkPreviewDirty() { ++preview_rev; }
    void SyncHsvFromColor() { ArgbToHsv(active_color_argb, picker_h, picker_s, picker_v); }
    void SetColorArgb(uint32_t argb) {
        active_color_argb = (argb & 0x00FFFFFFu) | 0xFF000000u;
        SyncHsvFromColor();
    }
};

struct HeaderBtn {
    int id = 0;
    Gdiplus::RectF rect{};
    std::wstring label;
    int badge_count = 0;
    bool active = false;
    bool primary = false;
    bool disabled = false;
    bool icon_only = false;
    bool has_caret = false;
    bool accent_warn = false;
    uint32_t custom_accent = 0;
};

struct RailBtn {
    StudioTool tool = StudioTool::Select;
    Gdiplus::RectF rect{};
    wchar_t key = L'V';
    const wchar_t* tooltip = L"";
};

struct ContextPill {
    int cmd_id = 0;
    Gdiplus::RectF rect{};
    std::wstring label;
    bool active = false;
    bool is_color_swatch = false;
    bool is_pipette = false;
    bool is_primary = false;
    bool is_info = false;
    bool disabled = false;
    uint32_t swatch_argb = 0;
};

struct SidebarActionBtn {
    int cmd_id = 0;
    Gdiplus::RectF rect{};
    std::wstring label;
    bool highlight = false;
    bool danger = false;
    bool disabled = false;
};

struct LayerRowHit {
    bool is_annotation = false;
    int index = -1;
    Gdiplus::RectF row_rect{};
    Gdiplus::RectF eye_rect{};
    Gdiplus::RectF del_rect{};
};

struct TraySlotView {
    uint64_t id = 0;
    std::wstring label;
    const std::vector<uint8_t>* thumb_bgra = nullptr; // Already-redacted preview pixels ONLY
    int thumb_w = 96;
    int thumb_h = 44;
    int redact_count = 0;
    int review_count = 0;
    bool exported = false;
    bool active = false;
};

struct TraySlotHit {
    uint64_t id = 0;
    Gdiplus::RectF card_rect{};
    Gdiplus::RectF thumb_rect{};
    Gdiplus::RectF close_rect{};
};

struct ColorPickerLayout {
    Gdiplus::RectF popover_rect{};
    Gdiplus::RectF sv_rect{};
    Gdiplus::RectF hue_rect{};
    Gdiplus::RectF preview_rect{};
    Gdiplus::RectF copy_hex_rect{};
    std::array<Gdiplus::RectF, 8> studio_swatches{};
    std::array<Gdiplus::RectF, 6> recent_swatches{};
};

struct StudioLayout {
    int cw = 0;
    int ch = 0;
    int header_h = 48;
    int context_h = 38;
    int rail_w = 54;
    int sidebar_w = 310;
    int status_h = 28;

    Gdiplus::RectF brand_rect{};
    Gdiplus::RectF header_rect{};
    Gdiplus::RectF context_rect{};
    Gdiplus::RectF rail_rect{};
    Gdiplus::RectF canvas_rect{};
    Gdiplus::RectF sidebar_rect{};
    Gdiplus::RectF sidebar_toggle_rect{};
    Gdiplus::RectF status_rect{};

    Gdiplus::RectF seg_bg_rect{};
    Gdiplus::RectF capture_group_rect{};
    Gdiplus::RectF zoom_group_rect{};

    Gdiplus::RectF dsgvo_redact_badge{};
    Gdiplus::RectF dsgvo_review_badge{};
    Gdiplus::RectF dsgvo_safe_badge{};
    std::array<Gdiplus::RectF, 3> filter_pills{};
    Gdiplus::RectF layers_clip_rect{};

    Gdiplus::RectF guard_replace_rect{};
    Gdiplus::RectF guard_back_rect{};
    Gdiplus::RectF canvas_banner_rect{};

    float canvas_scale = 1.0f;
    float canvas_ox = 0.0f;
    float canvas_oy = 0.0f;

    std::vector<HeaderBtn> header_btns;
    std::vector<RailBtn> rail_btns;
    std::vector<ContextPill> ctx_pills;
    std::vector<SidebarActionBtn> sb_actions;
    std::vector<LayerRowHit> layer_rows;
    ColorPickerLayout picker{};

    Gdiplus::RectF tray_strip_rect{};
    Gdiplus::RectF tray_wipe_all_rect{};
    std::vector<TraySlotHit> tray_slots;
};

struct StudioLayoutInput {
    int cw = 1440;
    int ch = 900;
    // Per-monitor DPI / user preference from g_app->ui_scale (1.0 = 96dpi default).
    // Applied to chrome zones (header, sidebar, rail, status) so the studio
    // chrome grows with the display scale instead of staying fixed at 96dpi pixels.
    float ui_scale = 1.0f;
    bool guard_tab = false;
    bool has_image = false;
    int img_w = 0;
    int img_h = 0;
    int delay_sec = 3;
    int guard_open_count = 0;
    bool guard_edit_active = false;
    // A status banner is shown at the top of the canvas.
    bool canvas_banner = false;
    bool all_protect_layers = true;
    int active_protect_layers = 6;
    bool pending_learning = false;
    bool lfm_scanning = false;
    bool can_undo = false;
    bool can_redo = false;
    int redact_style = 0;
    bool hotkey_conflict = false;
    std::vector<TraySlotView> tray_slots;
    size_t tray_total_bytes = 0;
    size_t tray_budget_bytes = 0;
    int tray_max_slots = 5;
    // Control IDs passed from the app shell so header/sidebar buttons emit exact ControlIds
    int id_tab_editor = 0;
    int id_tab_guard = 0;
    int id_capture = 0;
    int id_capture_full = 0;
    int id_capture_delay = 0;
    int id_undo = 0;
    int id_redo = 0;
    int id_zoom_out = 0;
    int id_zoom_in = 0;
    int id_clipboard = 0;
    int id_quick_save = 0;
    int id_save = 0;
    int id_protect = 0;
    int id_shortcuts_ai = 0;
    int id_more_menu = 0;
    int id_automask = 0;
    int id_redact_ambig = 0;
    int id_redact_firstnames = 0;
    int id_deepscan = 0;
    int id_learn_now = 0;
    int id_wipe = 0;
    int id_guard_replace = 0;
    int id_guard_back = 0;
};

// Pure helpers
const wchar_t* StudioToolDisplayName(StudioTool tool);
wchar_t StudioToolShortcutChar(StudioTool tool);
void AddRecentPipetteColor(StudioState& st, uint32_t argb);
bool CopyTextToClipboardW(HWND owner, const std::wstring& text);

// Layout computation (4-zone Studio chrome)
void ComputeStudioLayout(
    const StudioLayoutInput& in,
    StudioState& st,
    const std::vector<PS_Region>& regions,
    StudioLayout& out
);

// Hand-crafted GDI+ vector icons
void DrawStudioToolIcon(
    Gdiplus::Graphics& gr,
    StudioTool tool,
    float cx,
    float cy,
    float sz,
    const Gdiplus::Color& col
);

// Zone renderers
void PaintStudioHeader(
    Gdiplus::Graphics& gr,
    const StudioLayout& lo,
    const StudioLayoutInput& in,
    const StudioState& st,
    const StudioTheme& t
);

void PaintStudioContextBar(
    Gdiplus::Graphics& gr,
    const StudioLayout& lo,
    const StudioState& st,
    const StudioTheme& t
);

void PaintStudioToolRail(
    Gdiplus::Graphics& gr,
    const StudioLayout& lo,
    const StudioState& st,
    const StudioTheme& t
);

void PaintStudioSidebar(
    Gdiplus::Graphics& gr,
    const StudioLayout& lo,
    const StudioLayoutInput& in,
    const StudioState& st,
    const StudioTheme& t,
    const std::vector<PS_Region>& regions,
    bool show_safe,
    int hover_region_idx
);

void PaintStudioStatusBar(
    Gdiplus::Graphics& gr,
    const StudioLayout& lo,
    const StudioState& st,
    const StudioTheme& t,
    int img_w,
    int img_h,
    bool has_image,
    bool raw_zeroed,
    bool net_ok,
    const std::wstring& hotkey_short
);

void PaintStudioSelectionOverlay(
    Gdiplus::Graphics& gr,
    const StudioLayout& lo,
    const StudioState& st,
    const StudioTheme& t,
    int img_w,
    int img_h
);

void PaintPipetteLoupe(
    Gdiplus::Graphics& gr,
    const StudioLayout& lo,
    const StudioState& st,
    const StudioTheme& t,
    const std::vector<uint8_t>& bgra,
    int img_w,
    int img_h
);

void PaintColorPickerPopover(
    Gdiplus::Graphics& gr,
    const StudioLayout& lo,
    const StudioState& st,
    const StudioTheme& t
);

void PaintStudioSessionTray(
    Gdiplus::Graphics& gr,
    const StudioLayout& lo,
    const StudioLayoutInput& in,
    const StudioState& st,
    const StudioTheme& t
);

// Gently centers explicit pan on `reg` only when it currently lies outside the visible canvas viewport.
void CenterCanvasOnReviewRect(
    StudioState& st,
    const StudioLayout& lo,
    const PS_Region& reg
);

// Ensures StudioState::preview_bgra has the up-to-date WYSIWYG composite of
// raw_bgra + redaction previews + visible annotations.
bool EnsureStudioPreviewBuffer(
    StudioState& st,
    const std::vector<uint8_t>& raw_bgra,
    int img_w,
    int img_h,
    const std::vector<PS_Region>& regions
);

} // namespace v3
} // namespace privateshot
