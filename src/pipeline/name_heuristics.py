"""Structural name heuristics (no personal-name lists, no network, no ML).

The rules here are purely shape/layout based: dictionary nouns, honorifics, abstract
German suffixes and UI chrome words are filtered out so that only token shapes that
*can* be a person name reach the ONNX classifier.
"""

from __future__ import annotations

from src.pipeline.ocr_engine import OCRToken
from src.pipeline.pii_patterns import RE_INITIAL, clean_word
from src.pipeline.pii_patterns import RE_NAME_WORD as RE_TITLECASE

# Purely common dictionary nouns/adjectives/seasons/colors (zero personal name lists)
AMBIGUOUS_DICTIONARY_WORDS = {
    "woods", "waters", "may", "hall", "april", "june", "west", "north",
    "stone", "baker", "cook", "hunter", "ford", "lane", "hill", "green",
    "brown", "white", "black", "king", "long", "little", "young", "fox",
    "wolf", "winter", "summer", "rose", "lily", "page", "bell", "cross",
    "marsh", "bush", "rice", "clay", "star", "strong", "swift", "frank",
    "brooks", "reed", "chase", "grant", "park", "gray", "grove", "hart",
    "hope", "joy", "lake", "moon", "moss", "noble", "price", "rich", "rock",
    "snow", "steel", "urban", "vale", "wade", "ward", "wells", "wild", "wise",
    "wren", "paris", "london", "apple",
}

HONORIFICS = {"mr", "mrs", "ms", "miss", "dr", "prof", "sir", "madam", "herr", "frau"}
GREETING_OR_ROLE_PREFIX = {
    "hi", "hey", "hello", "dear", "thanks", "assigned", "author", "reviewer",
    "owner", "agent", "nurse", "from", "to", "cc", "by", "ping", "ask",
    "attention", "attn", "hola", "hallo",
}

UI_STOPWORDS = {
    "save", "cancel", "submit", "settings", "profile", "invoice", "dashboard",
    "first", "last", "name", "given", "family", "email", "phone", "address",
    "street", "billing", "shipping", "status", "open", "closed", "comment",
    "comments", "search", "file", "edit", "view", "help", "home", "inbox",
    "sent", "drafts", "trash", "channel", "thread", "slack", "teams", "jira",
    "linear", "patient", "portal", "order", "total", "amount", "balance",
    "account", "transfer", "wire", "bank", "card", "credit", "debit", "expiry",
    "tax", "ssn", "dob", "date", "birth", "born", "created", "updated",
    "assigned", "author", "reviewer", "owner", "manager", "department", "role",
    "title", "company", "organization", "city", "state", "zip", "country",
    "id", "key", "token", "secret", "password", "login", "logout", "sign",
    "click", "here", "please", "verify", "check", "review", "confirm",
    "approve", "reject", "redact", "export", "import", "download", "upload",
    "copy", "paste", "delete", "new", "create", "update", "back", "next",
    "previous", "step", "page", "filter", "sort", "table", "column", "row",
    "header", "footer", "note", "notes", "summary", "details", "overview",
    "analytics", "reports", "users", "members", "team", "admin", "user",
    "agent", "nurse", "doctor", "client", "customer", "vendor", "employee",
    "staff", "contractor", "contract", "agreement", "section", "clause",
    "witness", "signature", "signed", "today", "yesterday", "monday",
    "tuesday", "wednesday", "thursday", "friday", "saturday", "sunday",
    "january", "february", "march", "july", "august", "september",
    "october", "november", "december", "inc", "llc", "ltd", "gmbh", "corp",
    "usa", "uk", "eu", "usd", "eur", "gbp", "http", "https", "json", "api",
    "sdk", "url", "pdf", "png", "ram", "cpu", "gpu", "windows", "linux",
    "mac", "acme", "system", "record", "records", "form",
    "directory", "issue", "ticket", "sprint", "board", "backlog", "done",
    "active", "pending", "verified", "approved", "empty", "none", "blank",
    "n/a", "null", "true", "false", "payload", "debug", "error", "warn",
    "info", "fatal", "stack", "trace", "line", "main", "app",
    "welcome", "hello", "hey", "hi", "dear", "regards", "best", "sincerely",
    "commented", "ago", "mins", "min", "hours", "hour", "days", "day",
    "member", "label", "tag", "tags", "type", "value", "field",
}

NON_NAME_ABSTRACT_SUFFIXES = (
    "ung", "heit", "keit", "schaft", "tion", "taet", "anz", "enz", "nis",
    "plan", "zeit", "liste", "bereich", "modus", "status", "datum", "nummer",
    "fehler", "meldung", "schritt", "schritte", "datei", "dateien", "ordner",
    "konto", "fenster", "leiste", "taste", "anzeige", "ansicht", "speicher",
    "suche", "filter", "hilfe", "system", "version", "abteilung",
    "ische", "liche", "bare", "lose", "hafte", "ierte",
)


def _clean_word(text: str) -> str:
    return clean_word(text)


def has_non_name_abstract_suffix(low: str) -> bool:
    return any(len(low) >= len(suf) + 2 and low.endswith(suf) for suf in NON_NAME_ABSTRACT_SUFFIXES)


def _is_titlecase_word(cw: str) -> bool:
    """Unicode-aware TitleCase test: 'Müller', 'Weiß', 'Ødegård', 'Karl-Heinz'."""
    return bool(cw) and cw[0].isupper() and bool(RE_TITLECASE.match(cw))


def _blocked_low(low: str) -> bool:
    return (
        low in UI_STOPWORDS
        or low in HONORIFICS
        or low in GREETING_OR_ROLE_PREFIX
        or has_non_name_abstract_suffix(low)
    )


def is_name_shape(tok: OCRToken) -> bool:
    cw = _clean_word(tok.text)
    if len(cw) < 3:
        return False
    low = cw.lower()
    if _blocked_low(low):
        return False
    if any(ch.isdigit() for ch in cw):
        return False
    return _is_titlecase_word(cw)


def is_comma_name_candidate(tok: OCRToken) -> bool:
    cw = _clean_word(tok.text)
    if len(cw) < 2:
        return False
    low = cw.lower()
    if _blocked_low(low):
        return False
    if any(ch.isdigit() for ch in cw):
        return False
    return cw[0].isupper() and all(ch.isalpha() or ch in "'-’" for ch in cw)


def is_flexible_name_token(tok: OCRToken) -> bool:
    if is_name_shape(tok):
        return True
    cw = _clean_word(tok.text)
    if len(cw) < 3:
        return False
    low = cw.lower()
    if _blocked_low(low):
        return False
    return cw.isalpha() and cw.isupper()


def is_initial_token(raw: str) -> bool:
    return bool(RE_INITIAL.match(raw.strip(",")))
