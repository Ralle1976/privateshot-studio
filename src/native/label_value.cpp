#include "label_value.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <map>
#include <unordered_set>

namespace privateshot {
namespace {

// The engine's token for ink it could not read. That case is credential_label.h's.
const char* const kInkText = "\xEF\xBF\xBD";

bool IsInk(const PS_Token& t) { return t.text == kInkText; }

// Letters and digits, counted as characters: '1234' has four, '****' none, 'x' one.
int Substance(const std::string& s) {
    int n = 0;
    for (unsigned char c : s) {
        if (std::isalnum(c) != 0 || c >= 0xC0) ++n;
    }
    return n;
}

// A word the recogniser gave a word of its own that is only a separator: the '=' of
// 'password = geheim123'.
bool IsSeparatorOnly(const std::string& text) {
    bool any = false;
    for (unsigned char c : text) {
        if (c == '=' || c == ':') any = true;
        else if (std::isspace(c) == 0) return false;
    }
    return any;
}

// The scheme of an authorization header stands between the label and the secret.
bool IsSchemeWord(const std::string& low_clean) {
    return low_clean == "bearer" || low_clean == "basic" || low_clean == "digest";
}

char LastPrinted(const std::string& text) {
    for (size_t k = text.size(); k-- > 0;) {
        const unsigned char c = static_cast<unsigned char>(text[k]);
        if (std::isspace(c) == 0) return static_cast<char>(c);
    }
    return '\0';
}

// Every tail that starts at a word boundary, separators read as '-': 'db_password' is
// 'password', 'API-Key' is 'api-key' and not the bare 'key', 'passwordrequired' is none.
// The '=' of a split word is still on the label: the cleaner does not trim it.
bool HasLabelTail(const std::string& low_clean, const std::unordered_set<std::string>& words) {
    static const std::string kSeparators = "-_/:.= ";
    std::string norm;
    for (char c : low_clean) {
        if (kSeparators.find(c) != std::string::npos) {
            if (!norm.empty() && norm.back() != '-') norm += '-';
        } else {
            norm += c;
        }
    }
    while (!norm.empty() && norm.back() == '-') norm.pop_back();
    for (size_t start = norm.size(); start-- > 0;) {
        if (start > 0 && norm[start - 1] != '-') continue;
        if (words.count(norm.substr(start)) > 0) return true;
    }
    return false;
}

const std::unordered_set<std::string>& SecretLabelWords() {
    static const std::unordered_set<std::string> s = {
        "passwort", "passwoerter", "password", "kennwort", "passphrase", "pwd",
        "einmalpasswort", "einmalcode", "wiederherstellungscode", "transaktionscode",
        "apikey", "api-key", "api-secret", "accesstoken", "access-token", "refreshtoken",
        "refresh-token", "sessionkey", "session-key", "secretkey", "secret-key", "privatekey",
        "private-key", "clientsecret", "client-secret", "authtoken", "auth-token",
        "secret", "token", "authorization", "jwt", "otp", "pin", "cvv", "cvc", "zugangscode",
        "sicherheitscode",
    };
    return s;
}

const std::unordered_set<std::string>& LoginLabelWords() {
    static const std::unordered_set<std::string> s = {
        "benutzer", "benutzername", "benutzer-id", "nutzername", "username", "user-name",
        "user", "userid", "user-id", "login", "loginname", "anmeldename",
    };
    return s;
}

// What an interface says about a secret instead of showing it, folded as the engine folds
// ('zuruecksetzen'). A word that is not in here is a value, whatever it looks like: the
// common ones in configuration files ('postgres', 'changeme', 'admin') are words too, and
// a list of values has no end. A sentence behind the label starts with one of these as well.
const std::unordered_set<std::string>& InterfaceWordsBehindLabel() {
    static const std::unordered_set<std::string> s = {
        // German: what a form, a status line and a mail say about the secret
        "vergessen", "vergisst", "zuruecksetzen", "zurueckgesetzt", "zuruecksetzend",
        "aendern", "aendere", "geaendert", "aenderung", "aenderungen", "anzeigen", "angezeigt",
        "eingeben", "eingegeben", "eingabe", "wiederholen", "wiederholt", "wiederholung",
        "bestaetigen", "bestaetigt", "bestaetigung", "erstellen", "erstellt", "erzeugen",
        "erzeugt", "generieren", "generiert", "ungueltig", "gueltig", "falsch", "inkorrekt",
        "korrekt", "richtig", "erforderlich", "optional", "pflicht", "freiwillig", "notwendig",
        "gespeichert", "speichern", "merken", "uebernehmen", "uebernommen", "kopiert", "kopieren",
        "sichtbar", "unsichtbar", "verbergen", "versteckt", "verdeckt", "maskiert", "zeigen",
        "verwalten", "verwaltung", "entfernen", "geloescht", "loeschen", "deaktiviert",
        "aktiviert", "aktivieren", "deaktivieren", "aktiv", "inaktiv", "festgelegt",
        "festlegen", "gesetzt", "vergeben", "vergabe", "geschuetzt", "ungeschuetzt",
        "verschluesselt", "schutz", "keins", "kein", "keine", "keiner", "nichts", "leer",
        "fehlt", "fehlend", "vorhanden", "unbekannt", "bekannt", "neu", "neues", "neuer",
        "neue", "neueste", "alt", "altes", "alter", "alte", "aelteste", "aktuell", "aktuelle",
        "aktuellen", "momentan", "erfolgreich", "fehlgeschlagen", "gescheitert", "fehler",
        "fehlerhaft", "sicher", "unsicher", "schwach", "stark", "abgelaufen", "abgelaufene",
        "laeuft", "ablauf", "richtlinie", "richtlinien", "regel", "regeln", "einstellung",
        "einstellungen", "sicherheit", "manager", "feld", "hinweis", "konto", "portal",
        "server", "seite", "link", "support", "service", "schluessel", "benutzername",
        "benutzer", "mail", "funktion", "option", "optionen", "anfordern", "zusenden",
        "senden", "erhalten", "benoetigt", "brauchen", "benutzen", "verwenden", "nutzen",
        "pruefen", "stimmt", "stimmen", "uebereinstimmen", "anmelden", "abmelden",
        "registrieren", "einloggen", "ausloggen",
        // German: the words a sentence behind the label starts with
        "bitte", "danke", "sorry", "hallo", "liebe", "lieber", "guten", "morgen", "tag",
        "nicht", "niemals", "nie", "immer", "jetzt", "erneut", "wieder", "noch", "oder",
        "und", "mit", "ohne", "fuer", "bis", "von", "vom", "zum", "zur", "bei", "beim",
        "nach", "vor", "ueber", "unter", "zwischen", "durch", "gegen", "als", "wie", "wenn",
        "weil", "dass", "das", "der", "die", "dem", "den", "ein", "eine", "einer", "eines",
        "einen", "einem", "dieser", "diese", "dieses", "diesen", "mein", "dein", "sein",
        "unser", "ihr", "euer", "sich", "selbst", "man", "es", "er", "sie", "wir", "ich",
        "du", "war", "ist", "sind", "waren", "wird", "werden", "wurde", "wurden", "hat",
        "haben", "hatte", "hatten", "kann", "koennen", "konnte", "muss", "muessen", "soll",
        "sollte", "hier", "dort", "dann", "per", "via", "aus", "im", "ins", "am", "auf",
        "an", "zu", "des", "seit",
        // German: the measure of a secret is not the secret ('Passwort: 6-stellig')
        "mindestens", "maximal", "hoechstens", "stellig", "zeichen", "ziffern", "buchstaben",
        // English
        "forgotten", "forgot", "reset", "change", "changed", "invalid", "expired", "missing",
        "required", "optional", "hidden", "shown", "show", "hide", "masked", "new", "old",
        "current", "none", "empty", "blank", "null", "unknown", "failed", "failure",
        "success", "successful", "generated", "created", "updated", "saved", "copied",
        "deleted", "removed", "enabled", "disabled", "active", "inactive", "yes", "no",
        "never", "always", "mandatory", "managed", "correct", "incorrect", "wrong", "match",
        "matches", "matching", "mismatch", "strength", "policy", "remember", "enter",
        "retype", "confirm", "create", "generate", "update", "edit", "manage", "reveal",
        "set", "unset", "true", "false", "on", "off", "pending", "revoked", "suspended",
        "locked", "unlocked", "verified", "unverified", "confirmed", "last", "used", "ago",
        "today", "yesterday", "yet", "already", "again", "not", "is", "was", "has", "have",
        "been", "are", "were", "will", "would", "should", "must", "this", "that", "these",
        "those", "the", "and", "or", "if", "then", "please", "thanks", "thank", "hello",
        "dear", "hi", "hey", "your", "you", "we", "our", "they", "their", "it", "its",
        "account", "name", "username", "email", "login", "link", "page", "field", "settings",
        "help", "error", "don't", "doesn't", "can't", "won't", "isn't", "wasn't",
        "at", "least", "digits", "characters", "copy",
    };
    return s;
}

// A word after the first that belongs to the same value: 'Sommer 2024', 'geheim 123'.
// Only one that carries secret substance - a digit, both cases, a symbol. Plain words
// behind the value are the sentence around it ('gilt nicht').
bool CarriesSecretSubstance(const std::string& text) {
    bool upper = false;
    bool lower = false;
    for (const unsigned char c : text) {
        if (std::isdigit(c) != 0) return true;
        if (std::isupper(c) != 0) upper = true;
        if (std::islower(c) != 0) lower = true;
        if (std::strchr("!@#$%^&*+=?~\\|\"<>{}[]_", c) != nullptr) return true;
    }
    return upper && lower;
}

bool IsLabelWord(const std::string& low_clean) {
    return HasLabelTail(low_clean, SecretLabelWords()) || HasLabelTail(low_clean, LoginLabelWords());
}

} // namespace

bool IsSecretLabel(const std::string& low_clean) {
    return HasLabelTail(low_clean, SecretLabelWords());
}

bool IsLoginLabel(const std::string& low_clean) {
    return HasLabelTail(low_clean, LoginLabelWords());
}

bool IsInterfaceWordBehindLabel(const std::string& low_clean) {
    const std::unordered_set<std::string>& words = InterfaceWordsBehindLabel();
    if (words.count(low_clean) > 0) return true;
    // '6-stellig', '8-zeichen': a number in front of the measure word
    const size_t dash = low_clean.rfind('-');
    return dash != std::string::npos && dash > 0 && low_clean.find_first_not_of("0123456789") == dash
        && words.count(low_clean.substr(dash + 1)) > 0;
}

__declspec(noinline) std::vector<LabelledValue> ValuesBehindLabel(
    const std::vector<PS_Token>& tokens,
    const std::vector<std::string>& low_clean,
    const std::vector<int>& origin,
    const std::function<bool(int)>& claimed
) {
    std::vector<LabelledValue> out;
    if (low_clean.size() != tokens.size() || origin.size() != tokens.size()) return out;

    std::map<int, std::vector<int>> lines;
    for (size_t i = 0; i < tokens.size(); ++i) {
        lines[tokens[i].line_id].push_back(static_cast<int>(i));
    }
    for (auto& kv : lines) {
        std::vector<int>& row = kv.second;
        std::sort(row.begin(), row.end(), [&](int a, int b) { return tokens[a].x < tokens[b].x; });
        for (size_t p = 1; p < row.size(); ++p) {
            const int i = row[p];
            const PS_Token& value = tokens[i];
            if (claimed(i) || IsInk(value) || Substance(low_clean[i]) < 2) continue;
            // A label is no value: in 'Benutzername: Passwort: x' only the last word has one.
            if (LastPrinted(value.text) == ':' || IsLabelWord(low_clean[i])) continue;
            if (IsSchemeWord(low_clean[i]) || IsInterfaceWordBehindLabel(low_clean[i])) continue;

            // The label in front, over a separator the recogniser gave a word of its own and
            // over the scheme of an authorization header.
            int q = static_cast<int>(p) - 1;
            bool in_between = false;
            for (int step = 0; step < 3 && q >= 0; --q, ++step) {
                const size_t qi = static_cast<size_t>(q);
                if (!IsSeparatorOnly(tokens[row[qi]].text) && !IsSchemeWord(low_clean[row[qi]])) break;
                in_between = true;
            }
            if (q < 0) continue;
            const PS_Token& label = tokens[row[static_cast<size_t>(q)]];
            const std::string& label_low = low_clean[row[static_cast<size_t>(q)]];
            if (IsInk(label) || label.block_id != value.block_id) continue;
            const bool secret = IsSecretLabel(label_low);
            if (!secret && !IsLoginLabel(label_low)) continue;
            // A glued word proves its own boundary: label_glue.h cut it where the value
            // starts, with a separator, with the dot the recogniser read for it, or with
            // none at all. Two words need the separator: without it they are a heading and
            // the text under it.
            const bool glued = origin[row[static_cast<size_t>(q)]] == origin[i];
            const char last = LastPrinted(label.text);
            if (!glued && !in_between && last != ':' && last != '=') continue;
            const int gap = value.x - label.x2();
            if (gap < -label.h || gap > std::max(24, 6 * label.h)) continue;
            if (std::abs(value.cy() - label.cy()) > label.h) continue;
            const int label_id = row[static_cast<size_t>(q)];
            out.push_back({ i, label_id, secret ? LabelValueKind::kSecret : LabelValueKind::kLogin });
            // The words of a value that consists of more than one, at most two more. A
            // login name is one word.
            const size_t first = out.size();
            if (!secret) continue;
            const PS_Token* prev = &value;
            for (size_t n = p + 1; n < row.size() && out.size() < first + 2; ++n) {
                const int j = row[n];
                const PS_Token& next = tokens[static_cast<size_t>(j)];
                if (claimed(j) || IsInk(next) || next.block_id != value.block_id) break;
                if (Substance(low_clean[static_cast<size_t>(j)]) < 2 || LastPrinted(next.text) == ':') break;
                if (IsLabelWord(low_clean[static_cast<size_t>(j)]) || IsInterfaceWordBehindLabel(low_clean[static_cast<size_t>(j)])) break;
                if (!CarriesSecretSubstance(next.text)) break;
                if (next.x - prev->x2() > std::max(24, 2 * next.h)) break;
                if (std::abs(next.cy() - prev->cy()) > next.h) break;
                out.push_back({ j, label_id, LabelValueKind::kSecret });
                prev = &next;
            }
        }
    }
    return out;
}

int RunLabelValueSelfTest() {
    if (!IsSecretLabel("passwort")) return 1;
    // A compound is read as a compound: the bare 'key' names a hotkey.
    if (!IsSecretLabel("api-key")) return 2;
    if (!IsSecretLabel("db_password")) return 3;
    if (!IsSecretLabel("accesstoken")) return 4;
    if (!IsSecretLabel("x-private-key")) return 5;
    if (IsSecretLabel("key")) return 6;
    if (IsSecretLabel("auth")) return 7;
    if (IsSecretLabel("benutzername")) return 8;
    if (IsSecretLabel("passwordrequired")) return 9;
    if (IsSecretLabel("passwordexpire")) return 10;
    if (IsSecretLabel("keyboard")) return 11;
    if (!IsLoginLabel("benutzername")) return 12;
    if (!IsLoginLabel("login")) return 13;
    if (IsLoginLabel("passwort")) return 14;
    if (!IsInterfaceWordBehindLabel("vergessen")) return 15;
    if (IsInterfaceWordBehindLabel("geheim123")) return 16;

    const auto word = [](const char* text, int x, int w, int line) {
        PS_Token t;
        t.text = text;
        t.x = x;
        t.y = 40 + line * 36;
        t.w = w;
        t.h = 14;
        t.line_id = line;
        t.block_id = 0;
        return t;
    };
    const std::vector<PS_Token> tokens = {
        word("Passwort:", 40, 80, 0), word("geheim123", 126, 90, 0),    // apart, a space
        word("Kennwort:", 40, 80, 1), word("abc", 120, 30, 1),          // apart, no gap
        word("Passwort:", 40, 80, 2), word("vergessen?", 126, 90, 2),   // the interface
        word("Token:", 40, 60, 3), word("1234", 100, 40, 3),
        word("Passwort:", 40, 80, 4), word("123", 126, 30, 4),
        word("password", 40, 80, 5), word("=", 126, 10, 5), word("hunter2", 142, 70, 5),
        word("API-Key", 40, 70, 6), word("xK9#mQ2", 300, 70, 6),        // too far for the label
        word("Passwort", 40, 70, 7),                                      // a label without a value
        word("x", 40, 10, 8), word("Passwort:", 60, 80, 8), word("y", 146, 10, 8),
        word("Passwort", 40, 70, 9), word("geheim123", 116, 90, 9),      // two words, no separator
        word("Passwort.", 40, 80, 10), word("Sommer2024", 120, 100, 10), // a dot, apart
        word("Benutzername:", 40, 110, 11), word("mmuster71", 156, 90, 11),
        word("Login:", 40, 60, 12), word("anmelden", 106, 80, 12),       // the interface
        word("Authorization:", 40, 110, 13), word("Bearer", 156, 60, 13), word("eyJhbGciOi.abc", 222, 130, 13),
        word("Benutzername:", 40, 110, 14), word("Passwort", 156, 80, 14), // a label is no value
        word("Passwort:", 40, 80, 15), word("Sommer", 126, 70, 15), word("2024", 202, 50, 15), // two words, one value
        word("Passwort:", 40, 80, 16), word("geheim123", 126, 90, 16), word("gilt", 222, 40, 16), word("nicht", 268, 50, 16),
        word("Passwort:", 40, 80, 17), word("geheim", 126, 60, 17), word("123", 192, 30, 17), word("anzeigen", 228, 80, 17),
        word("Benutzername:", 40, 110, 18), word("mm", 156, 20, 18), word("71", 182, 20, 18), // a login name is one word
        word("Passwort:", 40, 80, 19), word("6-stellig", 126, 90, 19),  // the measure of the secret
        word("Passwort:", 40, 80, 20), word("mindestens", 126, 90, 20),
    };
    const std::vector<std::string> low = {
        "passwort", "geheim123", "kennwort", "abc", "passwort", "vergessen", "token", "1234",
        "passwort", "123", "password", "", "hunter2", "api-key", "xk9#mq2", "passwort", "x",
        "passwort", "y", "passwort", "geheim123", "passwort.", "sommer2024", "benutzername",
        "mmuster71", "login", "anmelden", "authorization", "bearer", "eyjhbgcioi.abc",
        "benutzername", "passwort",
        "passwort", "sommer", "2024", "passwort", "geheim123", "gilt", "nicht",
        "passwort", "geheim", "123", "anzeigen", "benutzername", "mm", "71",
        "passwort", "6-stellig", "passwort", "mindestens",
    };
    std::vector<int> origin(tokens.size());
    for (size_t k = 0; k < origin.size(); ++k) origin[k] = static_cast<int>(k);
    const auto none = [](int) { return false; };
    const auto taken = [&](int id) { return id == 9; };
    constexpr int kS = static_cast<int>(LabelValueKind::kSecret);
    constexpr int kL = static_cast<int>(LabelValueKind::kLogin);
    const auto brief = [](const std::vector<LabelledValue>& found) {
        std::vector<std::pair<int, int>> out;
        for (const LabelledValue& lv : found) out.emplace_back(lv.value, static_cast<int>(lv.kind));
        return out;
    };
    using Found = std::vector<std::pair<int, int>>;

    // The separator printed on the label or standing as a word of its own, and the scheme
    // word of a header skipped. Then a value of two words taken whole, the plain words
    // behind a value left alone, a login name as one word, and the measure of a secret.
    // The rows before are two words without a separator, and a dot that belongs to the
    // label alone: a heading and the text under it.
    const auto expect = [kS, kL](std::initializer_list<int> values, std::initializer_list<int> logins) {
        Found out;
        for (int v : values) {
            const bool login = std::find(logins.begin(), logins.end(), v) != logins.end();
            out.emplace_back(v, login ? kL : kS);
        }
        return out;
    };
    const std::initializer_list<int> kLogins = {24, 44};

    Found found = brief(ValuesBehindLabel(tokens, low, origin, none));
    if (found != expect({1, 3, 7, 9, 12, 24, 29, 33, 34, 36, 40, 41, 44}, kLogins)) return 17;

    // A rule that already has the word keeps it.
    found = brief(ValuesBehindLabel(tokens, low, origin, taken));
    if (found != expect({1, 3, 7, 12, 24, 29, 33, 34, 36, 40, 41, 44}, kLogins)) return 18;

    // Glued by label_glue.h: label and value come out of one printed word, and that word is
    // the proof - with the dot the recogniser read, and with no separator at all.
    origin[20] = origin[19];
    origin[22] = origin[21];
    found = brief(ValuesBehindLabel(tokens, low, origin, taken));
    if (found != expect({1, 3, 7, 12, 20, 22, 24, 29, 33, 34, 36, 40, 41, 44}, kLogins)) return 19;
    return 0;
}

} // namespace privateshot
