#pragma once

// A label glued onto its value inside one OCR word.
//
// Measured on the shipped Windows.Media.Ocr front-end (six fonts, rendered scenes): printed
// without a space, 'Telefon:0176 12345678', 'IBAN:DE89 3704 0044 0532 0130 00',
// 'Geburtsdatum:14.03.1968', 'E-Mail:anna.mueller@acme.de', 'Steuer-ID:66 789 012 345',
// 'Strasse:Kirchsteig 9', 'Name:Anna Mueller' and 'API-Key:sk-live-ABCDEFGH1234' all come
// back with the label glued to the first value chunk. Small fonts read the colon as a dot
// ('Tel.0176', 'Steuer-ID.66') or drop it ('API-Keysk-live-ABCDEFGH1234' in five of six).
// Every rule starts at the value word, so the engine produced no region at all and the value
// stayed readable in the redacted screenshot - the leak class of card_glue.h, for every
// structured type but cards.
//
// The engine sees the word split in two; the regions are folded back onto the tokens the
// caller passed in, so token_ids and text stay in its index space.
// Pure string logic: no Win32, no network DLLs.

#include <functional>
#include <string>
#include <vector>

#include "privateshot_inference.h"

namespace privateshot {

// Byte offset where the value starts inside `word` ('Telefon:0176' -> 8, 'Tel.0176' -> 4,
// 'IBANDE89' -> 4), or -1 when the word is not a glued label.
int GluedLabelValueStart(const std::string& word);

// En and em dash as '-': the spelling the stored structural regexes are matched against.
std::string NormalizeStructuralDashes(const std::string& word);

// Splits every glued label token in two. `clean` is the engine's word cleaner (it only trims
// edges); `out_origin` gets the index of the source token for every returned token, in order.
// Words with separator anchors stay as they are, and so do words `keep_whole` claims: a stored
// structural regex has to keep matching the whole word it was learned on. A printed word with
// a second ':' or '=' is not cut either: the leading "::" of an IPv6 literal survives the
// cleaner only in the printed text, and its cleaned word reads as a label with a value.
std::vector<PS_Token> SplitGluedLabelTokens(
    const std::vector<PS_Token>& tokens,
    const std::function<std::string(const std::string&)>& clean,
    const std::function<bool(const std::string&)>& keep_whole,
    std::vector<int>& out_origin
);

// Folds regions that were made over split tokens back onto the source tokens: token_ids are
// source indices again, and such a region covers the whole OCR word and names it as printed.
// There is no pixel anchor between label and value: too much is a cosmetic loss, a readable
// credential is a leak.
void FoldGluedLabelRegions(std::vector<PS_Region>& regions, const std::vector<PS_Token>& tokens,
                           const std::vector<int>& origin);

// Returns 0 when the module behaves as specified.
int RunLabelGlueSelfTest();

} // namespace privateshot
