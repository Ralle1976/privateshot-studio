#pragma once

// An API key whose OCR word carries a garbled body - the prefix still proves it.
//
// Scene S16 measured the shape on both OCR front-ends: the provider prefix ('ghp_')
// comes back exactly, the random body carries recognition confusions ('(' for 'O',
// '#' for 'Y'), and the clean-read secret regex never matches then - so the
// classifier produced no region and the key stayed readable in the redacted
// screenshot. That is the one credential shape the release left in the clear.
//
// The rule is structural and deterministic: a word that STARTS with an industry
// provider key prefix and still carries a long, mostly token-charset body WITH at
// least one digit is a key. The prefix is the positive control (the OCR demonstrably
// saw the word), the charset ratio tolerates the recogniser's confusion glyphs, and
// the digit separates keys from the rare hyphenated prose word that starts like a
// prefix ('sk-natural-language' is prose; a 12+ character random body carries a
// digit with overwhelming probability, prose almost never does). The caller covers
// the whole word box: too much is a cosmetic loss, a leaked credential is worse.
//
// The prefix families mirror the shipped engine's secret scope
// (RE_API_SECRET in src/pipeline/pii_patterns.py), widened to the full GitHub and
// Slack prefix sets that the clean-read catalogue already knows.
//
// The prefix itself is not immune to the recogniser: the Windows ONNX front-end
// reads the S16 corpus key as 'ghR_...', one glyph off 'ghp_'. A prefix of four
// or more characters therefore tolerates a single substitution; the body guards
// are unchanged.
//
// Mirror of src/pipeline/key_rescue.py (the cross-platform reference).

#include <string>

namespace privateshot {

// True when the word starts with a known provider key prefix, its body is long
// enough, still mostly token charset AND carries at least one digit.
bool DetectGarbledSecretWord(const std::string& text);

// Returns 0 when the module behaves as specified.
int RunKeyRescueSelfTest();

} // namespace privateshot
