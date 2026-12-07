#include "credential_label.h"

#include <unordered_set>

namespace privateshot {

namespace {

// Words that name a credential. A label built from one of them tells the engine
// what the word behind it is - also when the OCR could not read that word at all.
const std::unordered_set<std::string>& CredentialLabelWords() {
    static const std::unordered_set<std::string> s = {
        "schluessel", "schluessels", "privateschluessel", "privatkey", "privatekey",
        "key", "keys", "apikey", "api-key", "accesskey", "access-key", "sessionkey",
        "token", "tokens", "accesstoken", "access-token", "refreshtoken", "refresh-token", "sessiontoken",
        "secret", "secrets", "secretkey", "secret-key",
        "passwort", "passwoerter", "password", "passwords", "kennwort", "passphrase",
        "credential", "credentials", "zugangsdaten", "zugang", "auth", "authorization"
    };
    return s;
}

} // namespace

bool IsCredentialLabel(const std::string& low_clean) {
    if (low_clean.empty()) return false;
    std::string last;
    size_t start = 0;
    for (size_t i = 0; i <= low_clean.size(); ++i) {
        const char c = (i < low_clean.size()) ? low_clean[i] : ' ';
        if (c == '-' || c == '_' || c == ' ' || c == '/' || c == ':' || c == '.') {
            if (i > start) last = low_clean.substr(start, i - start);
            start = i + 1;
        }
    }
    return CredentialLabelWords().count(last) > 0;
}

int RunCredentialLabelSelfTest() {
    // Labels that name a credential - including the German compound and the
    // folded form of "Schlüssel".
    if (!IsCredentialLabel("artefakt-schluessel")) return 1;
    if (!IsCredentialLabel("schluessel")) return 2;
    if (!IsCredentialLabel("api key")) return 3;
    if (!IsCredentialLabel("key:")) return 4;
    if (!IsCredentialLabel("passwort")) return 5;
    if (!IsCredentialLabel("password")) return 6;
    if (!IsCredentialLabel("zugangsdaten")) return 7;
    if (!IsCredentialLabel("token")) return 8;
    if (!IsCredentialLabel("access-token")) return 9;
    if (!IsCredentialLabel("secret:")) return 10;
    if (!IsCredentialLabel("credential")) return 11;

    // Labels that are no credentials: the word must be the LAST one, and it must
    // be the word itself - a prefix is not enough.
    if (IsCredentialLabel("")) return 12;
    if (IsCredentialLabel("schluesselhalter")) return 13;
    if (IsCredentialLabel("keynote")) return 14;
    if (IsCredentialLabel("monkey")) return 15;
    if (IsCredentialLabel("tokenize")) return 16;
    if (IsCredentialLabel("secretariat")) return 17;
    if (IsCredentialLabel("artikel")) return 18;
    if (IsCredentialLabel("neustadt")) return 19;
    if (IsCredentialLabel("max bergmann")) return 20;
    return 0;
}

} // namespace privateshot
