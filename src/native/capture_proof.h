#pragma once

#include <windows.h>
#include <objidl.h>

#include <cstdint>
#include <string>
#include <vector>

#include <gdiplus.h>

#include "capture_scene.h"
#include "privateshot_inference.h"
#include "scroll_capture.h"

namespace privateshot {
namespace proof {

// True when this session has a desktop the scene can be shown on.
bool HasDesktop();

// A page of a fictional report as a PNG file: the file a user opens.
bool WriteSampleImage(const std::wstring& path);

// The capture overlay over the scene, the document window hovered. The picture
// is what the user sees at that moment; the pointer is not moved.
bool RenderWindowHoverProof(InferenceEngine& engine, const RECT& backdrop, const RECT& document, const std::wstring& out_png);

// A scroll capture of the scene's list, ended from a timer by the pill's Done
// button. The picture of the capture in progress goes to session_png. The strip
// is handed out only when every row of it is a row of the list.
scrollcap::ScrollCaptureResult RunScrollProofCapture(InferenceEngine& engine, const RECT& backdrop, const RECT& scrolling,
                                                     const std::wstring& session_png);

// Reads the status banner back from an editor picture: nothing may lie over
// it. False names the first pixel of another colour.
bool BannerReadBack(const char* picture, const std::vector<uint8_t>& bgra, int w, int h, const Gdiplus::RectF& banner);

// Reads a button of the canvas back from an editor picture: the rows under its
// label have to be its own colour, so nothing lies over it. False names the
// first pixel of another colour.
bool ButtonReadBack(const char* picture, const char* button, const std::vector<uint8_t>& bgra, int w, int h, const Gdiplus::RectF& rect, UINT argb);

} // namespace proof
} // namespace privateshot
