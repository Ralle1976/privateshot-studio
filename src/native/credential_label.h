#pragma once

// A label that names a credential.
//
// Measured on the corpus scene S16: Windows.Media.Ocr dropped the whole API key
// word (the ClearType fringes of light text on a dark panel defeat the
// binarisation) and returned ONE unreadable token for it. The key then stayed
// readable in the redacted screenshot - the credential the product exists to
// remove.
//
// The label is what saves the case: "Artefakt-Schluessel:", "API Key:" or
// "Passwort" say what the word behind them IS, and the picture proves that a
// word is there (the ink blob). The engine cannot read the word, but it does not
// have to: the label is the proof.
//
// The word list is ASCII-folded like the native engine's other word lists
// (NormalizeUtf8German): "Schluessel" and "Schlüssel" both arrive as
// "schluessel".

#include <string>

namespace privateshot {

// True when the label's LAST word names a credential. The label may be a
// compound ("Artefakt-Schluessel", "API Key") - in the "Label: value" shape the
// last word is the field name. `low_clean` must be cleaned and folded.
bool IsCredentialLabel(const std::string& low_clean);

// Returns 0 when the module behaves as specified.
int RunCredentialLabelSelfTest();

} // namespace privateshot
