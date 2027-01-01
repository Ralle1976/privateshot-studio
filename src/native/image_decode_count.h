#pragma once

// How many pictures an image file holds (block P, docs/SPEC_WALL_GUARD.md).
// The decoders of Windows open the first picture of a GIF, a TIFF, a PNG with
// an animation or a WebP with motion and say nothing about the rest. The guard
// checks that first picture only, so it must not call such a file clean, replace
// it or write a copy of it. The number comes from the bytes of the file: from an
// own walk over its block chain - on every node, without a decoder - and for GIF
// and TIFF from each of the two readers of Windows, asked for itself.

#include <cstddef>
#include <cstdint>
#include <string>

namespace privateshot {
namespace pictures {

struct Count {
    // The signature of the bytes is one of the formats the guard reads. The name
    // of the file says nothing here.
    bool is_image = false;
    // 0: the number could not be determined. It is never read as one.
    int total = 0;
    // What each reading counted; 0: it gave no number.
    int own_walk = 0;
    int gdiplus = 0;
    int wic = 0;

    bool IsSingle() const { return is_image && total == 1; }
};

// The own walk over the block chain of the bytes: GIF, TIFF, PNG and WebP are
// read block by block, every length checked against the rest of the file; JPEG
// and BMP are one picture by construction. Gives 0 when the number cannot be
// determined. Nothing is searched inside picture data.
int CountByWalk(const uint8_t* data, size_t len);

// The count as the guard uses it. GIF and TIFF: the largest of the three
// numbers, and without a number from the own walk the number is not
// determinable, whatever a reader would show. The other formats: the own walk
// alone.
Count CountPictures(const uint8_t* data, size_t len);

// The same over a file on disk. False when the file cannot be read.
bool CountPicturesInFile(const std::wstring& path, Count& out);

// The reason the guard gives when it refuses to write a file with several
// pictures, or one whose number nobody knows: names the number or says that it
// is not determinable. From the catalog, so every refusal reads the same.
std::wstring RefusalText(const Count& count);

} // namespace pictures
} // namespace privateshot
