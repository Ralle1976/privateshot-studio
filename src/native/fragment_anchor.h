#pragma once

// Fragment anchor: a damaged piece of a name next to the mailbox that carries it.
//
// Wave 8 measured the shape on the Windows node. In scene S18 (cloud share dialog) the
// fallback front-end read the name 'Tomasz Wisniewski' as the fragment 'Toma=' (x=76,
// y=255) and never read the item as a whole, so no rule started at it. The mailbox in
// the same row was claimed and burned, the fragment lies outside every region and stayed
// readable in the exported file: PASS-II-LEAKS, the first four letters of a surname in
// the clear.
//
// No rule could close that alone, because the fragment carries no structure of its own.
// What proves it is the neighbour: a mailbox is the one structured type whose local part
// is derived from the person's name, so a claimed mailbox in the same printed row is an
// anchor for the letters in front of it. Three conditions, each with a measured reason -
// see src/pipeline/fragment_anchor.py, which this file mirrors:
//
//   1. the token is damaged (a glyph no clean word of that shape has),
//   2. its letter core is a PROPER prefix of the anchor's local part, four letters or more
//      - the leak gate's own dialect (benchmarks/mbert_pass.py), so detector and gate
//      cannot drift apart,
//   3. it sits on the anchor's printed row.
//
// Not claimed: a cleanly read name next to a mailbox (the name rules own that), a
// two-line row, and a claimed FULL_NAME is deliberately not an anchor - a name the model
// claimed can itself be a false alarm, and anchoring on it would amplify one. The
// mailbox is regex-proven, so the anchor cannot be a model error.
//
// Uses the Win32 string folding the engine already uses for its own normaliser
// (NormalizeUtf8German in privateshot_inference.cpp); no network, no model.

#include <string>
#include <unordered_set>
#include <vector>

#include "privateshot_inference.h"

namespace privateshot {

// The comparable form of a text: no non-word characters, lower case, no diacritics.
// Mirror of src/pipeline/text_compare.py::vergleichsnorm - the gate's norm, NOT the
// engine's German transliteration (ToLower): the gate folds 'Müller' to 'muller', and a
// detector that folds it to 'mueller' would not see the leak its own gate reports.
std::string Vergleichsnorm(const std::string& s);

// The comparable form of the half of a mailbox that carries the person; empty when the
// text has no separator ('@', or the comma the recogniser writes for it) - the rule
// guesses nothing.
std::string Personenteil(const std::string& text);

// Does the token carry a glyph that proves the recogniser lost something?
bool IstBeschaedigt(const std::string& text);

// Do the token and the region sit on the same printed row?
bool GleicheZeile(const PS_Token& tok, const PS_Region& region);

// The regions of the fragments this rule claims. `regions` are the regions the
// classifier and the rules before this one already produced; an anchor is one of them
// with data_type == "EMAIL" and action == "REDACT" (a learned release never anchors).
// `consumed` is read and extended, `reg_id` numbers the new regions. A region covers the
// fragment only, never the anchor: a region that swallowed its anchor would hide the
// anchor's own span.
std::vector<PS_Region> FragmentAnkerRegions(
    const std::vector<PS_Token>& tokens,
    std::unordered_set<int>& consumed,
    const std::vector<PS_Region>& regions,
    int& reg_id
);

// Returns 0 when the module behaves as specified.
int RunFragmentAnchorSelfTest();

} // namespace privateshot
