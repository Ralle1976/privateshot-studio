// Runs the name rule of the file guard's own output on any host with a C++17 compiler.
//
// IsRedactedCopyName needs no Windows, so its cases live with it. Built and run by
// tests/test_guard_own_output.py; never part of PrivateShot.exe.
#include "file_guard_output_name.h"

#include <cstdio>
#include <iterator>

namespace {

struct Case {
    const wchar_t* path;
    bool own;
};

const Case kCases[] = {
    {L"C:\\vault\\beleg_geschwaerzt.png", true},
    {L"C:\\vault\\beleg_geschwaerzt (2).png", true},
    {L"C:\\vault\\beleg_geschwaerzt (31).pdf", true},
    {L"beleg_geschwaerzt_3748291.png", true},
    {L"bericht_2024_geschwaerzt.docx", true},
    {L"/srv/vault/mail_geschwaerzt.pdf", true},
    {L"C:\\vault\\BELEG_GESCHWAERZT.PNG", true},
    {L"C:\\vault\\Beleg_Geschwaerzt (2).pdf", true},
    {L"BELEG_GESCHWAERZT_12345.PNG", true},
    {L"Beleg_GeScHwAeRzT.JPG", true},
    {L"beleg.png", false},
    {L"beleg_geschwaerzt_v2.png", false},
    {L"BELEG_GESCHWAERZT_V2.PNG", false},
    {L"geschwaerzt.png", false},
    {L"GESCHWAERZT.PNG", false},
    {L"_GESCHWAERZT.PNG", false},
    {L"beleg (2).png", false},
    {L"beleg_geschwaerzt (zwei).png", false},
    {L"BELEG_GESCHWAERZT (ZWEI).PNG", false},
    {L"beleg_geschwaerzt_.png", false},
    {L".geschwaerzt", false},
};

} // namespace

int main() {
    int failed = 0;
    for (const Case& c : kCases) {
        const bool got = IsRedactedCopyName(c.path);
        // ASCII only, so the line reads the same in every locale
        std::string path;
        for (const wchar_t* p = c.path; *p; ++p) path.push_back(static_cast<char>(*p));
        std::printf("%s own output name? %s -> %s\n", got == c.own ? "[OK]  " : "[FAIL] ", path.c_str(), got ? "yes" : "no");
        if (got != c.own) ++failed;
    }
    const int total = static_cast<int>(std::size(kCases));
    std::printf("file guard output name: %d of %d cases right\n", total - failed, total);
    return failed == 0 ? 0 : 1;
}
