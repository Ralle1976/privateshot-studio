#pragma once

// A person name that sits INSIDE a larger OCR word - the file name case.
//
// 'Bewerbung_Anna-Lena_Fuchs.pdf' is one word for the OCR. The region model works on
// whole words, so the name inside such a word stayed readable: the only personal data
// the release leaves in the clear (ROADMAP "Next (v3.1.x)").
//
// The rule reuses the engine's own name shapes on the '_'-separated parts, so the
// decision is the same one the engine makes on a standalone word. The geometry needs
// no font metrics: an underscore is a horizontal bar below the baseline, and a bar is
// only a separator when the columns above it are free of ink (the descender of a 'g'
// is ink below the baseline too, but never without its letter above it).
//
// Both sides fail safe. If the bars in the picture do not match the underscores in
// the text, the position cannot be proven and the caller redacts the WHOLE word:
// covering too much is a cosmetic loss, leaving a name readable is a data leak.
//
// Mirror of src/pipeline/name_in_filename.py (the cross-platform reference).

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace privateshot {

// The name inside a word: the character range in the word text.
struct FileNameName {
    int start = 0;
    int end = 0;
};

// One '_'-separated part of a word with its character range.
struct FileNamePart {
    std::string text;
    int start = 0;
    int end = 0;
};

// The name-shape test is owned by the engine; the module asks for it.
using NameShapeTest = bool (*)(const std::string& word);

// The '_'-separated parts of a word; a file extension is cut off the last part.
std::vector<FileNamePart> SplitFileNameParts(const std::string& text);

// The person name inside a file name, or false. A run of at least two consecutive
// name-shaped parts is a name ('Anna-Lena' and 'Fuchs'); one part alone is a guess.
bool DetectFileNameName(const std::string& text, NameShapeTest is_name_shape, FileNameName& out);

// The horizontal bars of the '_' separators inside a word box, as absolute pixel edges.
std::vector<std::pair<int, int>> FindSeparatorBars(
    const uint8_t* bgra, int img_w, int img_h, int x, int y, int w, int h);

// The pixel range of the name inside its word. False when the position cannot be
// proven - the bars in the picture must match the underscores in the text one to one.
bool FileNamePixelRange(
    const std::string& text,
    const FileNameName& name,
    const std::vector<std::pair<int, int>>& bars,
    int token_x,
    int token_w,
    int& left,
    int& right);

// Returns 0 when the module behaves as specified.
int RunFileNameNameSelfTest();

} // namespace privateshot
