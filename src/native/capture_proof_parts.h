// The parts both capture proofs read the screen with. Internal to the proof:
// its files call them, nothing else does.
#ifndef PRIVATESHOT_CAPTURE_PROOF_PARTS_H
#define PRIVATESHOT_CAPTURE_PROOF_PARTS_H

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

#include "privateshot_inference.h"

namespace privateshot {
namespace proof {

// True when the pixel is `argb`, channel for channel, within two.
bool IsColour(const uint8_t* bgra, UINT argb);
const uint8_t* Pixel(const std::vector<uint8_t>& bgra, int w, int x, int y);

// True when the places of the desk where nothing of the scene lies show the
// colour they should. Another window over the scene would be in the picture.
bool DeskIsIntact(const std::vector<uint8_t>& bgra, int w, int h, UINT argb);

// The part of the screen in `area`, top-down BGRA. False leaves no pixels.
bool CaptureScreen(InferenceEngine& engine, const RECT& area, std::vector<uint8_t>& bgra, int& w, int& h);

// Saves BGRA pixels as a PNG file. The screen has no alpha: the picture gets
// an opaque one.
bool SavePng(std::vector<uint8_t>& bgra, int w, int h, const std::wstring& path);

} // namespace proof
} // namespace privateshot

#endif // PRIVATESHOT_CAPTURE_PROOF_PARTS_H
