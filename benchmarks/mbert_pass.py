"""Pass II of the leak gates: the multilingual NER reads the second front-end's words.

The first pass of both leak gates compares the second front-end's words against the
expected names with an exact normalised match. That comparison is blind to two leak
shapes: a word the burn only split (`Bergmann` half burned reads `Berg` or `germann`)
and a survivor variant the front-end garbled differently after the burn. Pass II runs
the engine's independent second model - the multilingual DistilBERT NER the shipped
binary embeds (`src/pipeline/mbert_ner.py`, mirrored from the native contract) - over
the words read from the *redacted* file and asks a question the exact match cannot:
is any of this still a person?

**Measured on this corpus** (Linux fonts stand-ins and Windows ClearType behave alike
here because the scores come from the weights, not the renderer; wave 8 calibration):

| Wort | per | Bedeutung |
|---|---|---|
| `Maximilian`, `Zimmermann`, `Yilmaz`, ... | 0.996-1.000 | echte Namen, beide Korpora |
| `Birte` (S19, einzelne Instanz) | 0.317 | derselbe Name, anderer Kontext |
| `Rdchuld`, `Lau&eit` (C6-Fallen) | 0.894, 0.769 | verhunzte Interface-Woerter |
| `Sparplan` (S17) | 0.558 | Produktname |

There is no threshold that separates names from garbled words - so the gate decision
needs two conditions, not one: a word is a **leak** only when the NER calls it a
person (`SCHWELLE_PER`) **and** it fuzzy-matches a name that was readable before the
burn. Garbled interface words fail the second condition by construction, which keeps
`C6` clean. Every other PER-tagged word is reported as a **finding** (`funde`) - it
can be a name outside the ground truth, it can be a false tag; it is evidence, never
a verdict. Pass II can therefore only make the gates stricter, never certify a scene
the first two gates would have failed.

What Pass II does not claim: it cannot read the picture. Where the second front-end
reads nothing, it sees nothing, and the void verdict stays void. It classifies
*person names*; a secret behind its label (`Sommer24`) is the label-value rule's
class, and the pixel gate stays the hard, deterministic proof.
"""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from second_ocr import normalize

from src.pipeline.mbert_ner import MbertNerReader, mbert_available

# Measured on the app-capture corpus (see module docstring): every ground-truth name
# the second front-end reads scores 0.996 or higher. 0.5 keeps a wide margin to the
# names while staying below every survivor shape worth catching; the fuzzy match
# against the readable-before names is what filters the garbled false tags.
SCHWELLE_PER = 0.5

# A fuzzy match needs at least this many shared characters: fragments shorter than
# four letters ("tim" inside "optimierung") carry too little signal for a verdict
# that comes from an independent model.
MIN_TREFFER_LAENGE = 4


def _ein_zeichen_abweichung(a: str, b: str) -> bool:
    """Whether a and b differ by at most one insertion, deletion or substitution.

    The exact match sees a survivor only when the front-end read it the same way
    before and after the burn. A name the recogniser garbled differently after
    the burn ('Tomasz' -> 'Tornasz') is the same name - one glyph off - and the
    substring rules are blind to it.

    The first glyph has to survive: a garbled name keeps its first letter (the
    leftmost glyph is the best-read one), and the guard keeps an unrelated word
    that happens to be one letter away from a name out of the verdict.
    """
    if not a or not b or a[0] != b[0]:
        return False
    if a == b:
        return True
    la, lb = len(a), len(b)
    if abs(la - lb) > 1:
        return False
    if la == lb:
        return sum(1 for x, y in zip(a, b) if x != y) == 1
    kurz, lang = (a, b) if la < lb else (b, a)
    i = j = 0
    uebersprungen = 0
    while i < len(kurz) and j < len(lang):
        if kurz[i] == lang[j]:
            i += 1
            j += 1
            continue
        uebersprungen += 1
        if uebersprungen > 1:
            return False
        j += 1
    return True


def fuzzy_treffer(form: str, bekannte: set[str]) -> str | None:
    """The readable-before name this word is a readable piece of, if any.

    A burned name survives as a *piece* of the word the front-end read before it
    was burned, so the comparison is prefix, suffix or contained substring - with
    a proportionality bound on inner fragments, so a name and a coincidence cannot
    look alike. A name the recogniser read differently after the burn ('Tomasz'
    -> 'Tornasz') is the same name with one glyph off, so one insertion, deletion
    or substitution counts as well. Returns the matched name, never a boolean:
    the leak report names what survived.

    Deterministic: the exact name wins, then the alphabetically first match.
    Set order follows the process's hash seed, so an unsorted walk reported
    different survivors for the same file from run to run. An exact known name
    is that name at any length: the floor guards fragments of a word, and a word
    that is the whole name is none.
    """
    if not form or not bekannte:
        return None
    if form in bekannte:
        return form
    for k in sorted(bekannte):
        kurz, lang = (form, k) if len(form) <= len(k) else (k, form)
        if len(kurz) < MIN_TREFFER_LAENGE:
            continue
        if lang.startswith(kurz) or lang.endswith(kurz):
            return k
        if kurz in lang and len(lang) <= 2 * len(kurz) + 2:
            return k
    for k in sorted(bekannte):
        if len(form) >= MIN_TREFFER_LAENGE and _ein_zeichen_abweichung(form, k):
            return k
    return None


class MbertPass:
    """Loads the NER once per suite run and judges the post-burn words."""

    def __init__(self, models_dir: Path):
        self._models_dir = Path(models_dir)
        self._leser: MbertNerReader | None = None
        self._geladen = False

    @property
    def verfuegbar(self) -> bool:
        """Whether this checkout carries the fetched NER weights."""
        return mbert_available(self._models_dir)

    def leser(self) -> MbertNerReader | None:
        if not self._geladen:
            # The gate's fixed start: single-threaded inference has no parallel
            # reduction order, so Pass II cannot depend on the run's sequence.
            self._leser = MbertNerReader(self._models_dir, intra_op_threads=1) if self.verfuegbar else None
            self._geladen = True
        return self._leser

    def pruefe(self, zeilen: list[list[str]], bekannte_formen: set[str]) -> dict:
        """Pass II over one image's words, grouped by line.

        `bekannte_formen` holds the normalised forms of the names the second
        front-end read in the pre-burn image (the first pass's positive control).
        Without the weights the verdict is `verfuegbar: False` - the suites print
        that instead of pretending Pass II ran.
        """
        leser = self.leser()
        if leser is None:
            return {"verfuegbar": False, "leaks": [], "funde": []}
        bewertungen = leser.word_scores(zeilen)
        leaks: list[tuple[str, str, float]] = []
        funde: list[tuple[str, float]] = []
        for zeile, bewertet in zip(zeilen, bewertungen):
            for wort, wertung in zip(zeile, bewertet):
                if wertung.per < SCHWELLE_PER:
                    continue
                treffer = fuzzy_treffer(normalize(wort), bekannte_formen)
                if treffer:
                    leaks.append((wort, treffer, round(wertung.per, 3)))
                else:
                    funde.append((wort, round(wertung.per, 3)))
        return {"verfuegbar": True, "leaks": leaks, "funde": funde}
