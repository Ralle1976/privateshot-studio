#pragma once

// A printed value behind the label that names it: a secret, and a login name.
//
// Measured on the shipped engine (token path): 78 pairings of thirteen secret labels with
// six values that carry no structure of their own ('Passwort: geheim123', 'Kennwort: abc',
// 'API-Key: xK9#mQ2', 'Token: 1234') gave no region for 58 with the label apart and for 65
// with it glued. Only a value a rule could read was claimed (an 'sk-live-' prefix, a phone
// number, a mail address, a surname), and the token classifier's own API_KEY_SECRET verdict
// is dropped without that structure. The word stayed readable in the redacted screenshot.
//
// An ink blob behind such a label was already covered (credential_label.h). A printed word
// was not. The label is the proof here as well, and what keeps an interface text readable
// is the word behind the label: 'Passwort: vergessen?', 'Token: abgelaufen' and
// 'API-Key: erstellen' are words of the interface, not values. Those words are listed;
// every other word directly behind the label is taken. A value of two words ('Passwort:
// Sommer 2024') is taken whole: the words after the first need secret substance - a digit,
// both cases, a symbol - because plain words behind a value are the sentence around it.
//
// Pure string logic: no Win32, no network DLLs.

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "privateshot_inference.h"

namespace privateshot {

enum class LabelValueKind { kSecret, kLogin };

struct LabelledValue {
    int value;  // the printed word behind the label
    int label;  // the label
    LabelValueKind kind;
};

// True when a tail of the label that starts at a word boundary names a secret ('Passwort:',
// 'DB_PASSWORD=', '"access_token":'). Narrower than credential_label.h: a bare 'key', 'auth'
// or 'zugang' also names a hotkey, a header and an entrance. `low_clean` is cleaned, folded.
bool IsSecretLabel(const std::string& low_clean);

// True for the label of a login name ('Benutzername:', 'Username:', 'Login:').
bool IsLoginLabel(const std::string& low_clean);

// The word behind such a label is an interface text, not a value.
bool IsInterfaceWordBehindLabel(const std::string& low_clean);

// Printed words that stand directly behind their label: 'Passwort: geheim123',
// 'password=hunter2', 'Authorization: Bearer eyJ...', and the glued spellings the
// recogniser makes of them ('Passwort:geheim123', 'Passwort.geheim123', 'Passwortgeheim123'
// - cut by label_glue.h, so label and value share an entry in `origin`). `low_clean` holds
// the cleaned, folded words; `claimed` says whether a rule already has the word, so a value
// with a type of its own keeps that type. A secret takes up to two more words of secret
// substance behind it; a login name is one word, and several plain words behind the label
// are a sentence, to every rule.
std::vector<LabelledValue> ValuesBehindLabel(
    const std::vector<PS_Token>& tokens,
    const std::vector<std::string>& low_clean,
    const std::vector<int>& origin,
    const std::function<bool(int)>& claimed
);

// Returns 0 when the module behaves as specified.
int RunLabelValueSelfTest();

} // namespace privateshot
