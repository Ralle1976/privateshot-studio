// The parts of the file guard's self-test of block P (docs/SPEC_WALL_GUARD.md):
// the picture files it builds in memory, and the checks of the count itself.
// Internal to the self-test: RunFileGuardPictureCountSelfTest() calls the
// parts, nothing else does.
#ifndef PRIVATESHOT_FILE_GUARD_MULTIPICTURE_SELFTEST_PARTS_H
#define PRIVATESHOT_FILE_GUARD_MULTIPICTURE_SELFTEST_PARTS_H

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace privateshot {
namespace guard {
namespace selftest {

// Prints the line of one check and counts the failed ones.
inline void Check(bool ok, const char* what, int& failures) {
    std::printf("[%s] P %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failures;
}

struct Chunk {
    std::string type;
    std::vector<uint8_t> data;
};

uint32_t Crc32(const uint8_t* d, size_t n);
void Put16(std::vector<uint8_t>& v, uint32_t x);
void Put32be(std::vector<uint8_t>& v, uint32_t x);
uint32_t Be32(const std::vector<uint8_t>& v, size_t at);
// A PNG block: length, type, data, check sum.
void PutChunk(std::vector<uint8_t>& v, const char* type, const std::vector<uint8_t>& data);
std::vector<Chunk> SplitPng(const std::vector<uint8_t>& png);
extern const uint8_t kPngSignature[8];
std::vector<uint8_t> AcTL(uint32_t frames);
std::vector<uint8_t> FcTL(uint32_t seq, uint32_t w, uint32_t h);
std::vector<uint8_t> FdAT(uint32_t seq, const std::vector<uint8_t>& frame);
// A still picture as an animation: a picture-count block, a control block in
// front of the picture data, and behind it one control block and one data block
// per further picture. The further pictures repeat the first. With a count of
// zero the file says nothing about its pictures.
std::vector<uint8_t> AsAnimation(const std::vector<uint8_t>& still_png, uint32_t declared_frames);
std::vector<uint8_t> GifHeader();
// One picture of one pixel over a canvas of one pixel.
void GifImage(std::vector<uint8_t>& v);
// A TIFF with two directories of one grey pixel each; the second directory sits at byte 123.
std::vector<uint8_t> TiffTwoPages();
std::vector<uint8_t> WebP(const std::vector<Chunk>& chunks);
std::vector<uint8_t> Bytes(size_t n);
uint32_t NextRandom(uint32_t& seed);
long long MillisSince(std::chrono::steady_clock::time_point t0);

// The count itself: files of every format, broken files, noise. Returns the
// failed checks.
int RunPictureCountTests();

} // namespace selftest
} // namespace guard
} // namespace privateshot

#endif // PRIVATESHOT_FILE_GUARD_MULTIPICTURE_SELFTEST_PARTS_H
