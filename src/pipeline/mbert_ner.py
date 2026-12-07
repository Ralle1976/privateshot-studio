"""The multilingual NER as an independent second model for the leak gate.

The leak gate's second OCR front-end (`benchmarks/second_ocr.py`) reads with the
same glyph recogniser weights the shipped engine carries as its ONNX fallback, so
a systematic reading miss is invisible to both. This module runs the engine's
*other* shipped model - the multilingual DistilBERT NER (`AFL-3.0`, embedded in
`PrivateShot.exe` as `IDR_NER_MBERT_P0/P1`) - over the words that reader produced.

It is independent at the decision level, not at the reading level: the weights,
the vocabulary and the architecture share nothing with the glyph recogniser, and
it classifies a person name without knowing the scene's ground truth - a survivor
the exact-match comparison misses (an OCR variant, a fragment, a name outside the
expected list) is still a person to it. What it cannot do is read the picture:
where the second front-end reads nothing, this model sees nothing, and the gate's
void verdict stays void.

Everything about the inference contract is mirrored from the shipped engine's
implementation (`src/native/privateshot_inference.cpp`): the WordPiece encoding
(`WordPieceEncodeWord`), the row context (`ComputeDistilBertScores`), and the
label order (the `id2label` comment there, verified against the checkpoint).
"""
from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path

import numpy as np

from src.pipeline.model_manifest import (
    ModelManifestError,
    load_model_manifest,
    resolve_model_path,
    verify_model_digest,
)

# id2label of the embedded checkpoint, mirrored from the native engine
# (privateshot_inference.cpp, "id2label verified" comment above ComputeDistilBertScores).
# The parity test parses that comment from the C++ source, so a label-order change
# on either side fails the build instead of silently misclassifying.
LABELS: tuple[str, ...] = (
    "O",
    "B-DATE",
    "I-DATE",
    "B-PER",
    "I-PER",
    "B-ORG",
    "I-ORG",
    "B-LOC",
    "I-LOC",
)
PER_INDICES = (3, 4)  # B-PER, I-PER
ORG_INDICES = (5, 6)
LOC_INDICES = (7, 8)

_CLS = 101
_SEP = 102
_UNK = 100
_MAX_SEQ = 128
_BATCH_LIMIT = 32
_NER_MANIFEST_KEY = "system1_multilingual_ner"


@dataclass
class WordScore:
    """The NER's per-word class probabilities, max over the word's subtokens."""

    per: float
    org: float
    loc: float


def mbert_available(models_dir: Path) -> bool:
    """Whether the NER weights and vocabulary are present in this checkout.

    The weights are fetched (`scripts/fetch_models.py`), not committed, so a
    checkout without them must degrade the leak gates honestly - they report
    "unavailable" instead of silently dropping Pass II from the verdict.
    """
    models_dir = Path(models_dir)
    try:
        manifest = load_model_manifest(models_dir)
        entry = manifest["models"][_NER_MANIFEST_KEY]
    except (ModelManifestError, KeyError):
        return False
    return all(
        (models_dir / name).is_file() for name in (*entry.get("file_parts", []), entry.get("vocab_file", ""))
    )


def load_vocab(path: Path) -> dict[str, int]:
    """The WordPiece vocabulary, line-indexed exactly like the native loader.

    The native fills an `unordered_map` with `emplace`, so a token that appears
    twice keeps its FIRST id; a plain assignment would keep the last one. The
    shipped vocabulary has no duplicates, so both agree today - the mirror
    follows the native so that a vocabulary with duplicates cannot diverge
    silently.
    """
    vocab: dict[str, int] = {}
    with open(path, "r", encoding="utf-8") as handle:
        for idx, line in enumerate(handle):
            token = line.rstrip("\r\n")
            if token and token not in vocab:
                vocab[token] = idx
    return vocab


def _is_ascii_punct(ch: str) -> bool:
    return ch in "!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~"


def wordpiece_encode(word: str, vocab: dict[str, int]) -> list[int]:
    """Mirror of the native `WordPieceEncodeWord`.

    A basic piece splits into contiguous ASCII punctuation characters (one piece
    each) and UTF-8 word chunks (cased), then each piece resolves greedily with
    `##` continuations, stepping back one character at a time. A piece the
    vocabulary cannot cover becomes `[UNK]` - never an empty run, so a word can
    never silently disappear from the sequence.
    """
    out: list[int] = []
    if not word or not vocab:
        return out

    pieces: list[str] = []
    i = 0
    while i < len(word):
        ch = word[i]
        if ch <= " ":
            i += 1
            continue
        if _is_ascii_punct(ch):
            pieces.append(ch)
            i += 1
        else:
            j = i
            while j < len(word) and word[j] > " " and not _is_ascii_punct(word[j]):
                j += 1
            pieces.append(word[i:j])
            i = j

    for piece in pieces:
        if len(piece.encode("utf-8")) > 100:
            out.append(_UNK)
            continue
        direct = vocab.get(piece)
        if direct is not None:
            out.append(direct)
            continue
        start = 0
        subs: list[int] = []
        ok = True
        while start < len(piece):
            end = len(piece)
            found = -1
            while end > start:
                sub = ("##" if start > 0 else "") + piece[start:end]
                idx = vocab.get(sub)
                if idx is not None:
                    found = idx
                    break
                end -= 1
            if found < 0:
                ok = False
                break
            subs.append(found)
            start = end
        if not ok:
            out.append(_UNK)
        else:
            out.extend(subs)
    return out


def build_line_rows(
    lines: list[list[str]],
    vocab: dict[str, int],
    max_seq: int = _MAX_SEQ,
) -> tuple[list[list[int]], list[tuple[int, int, int, int]]]:
    """One sequence per text line: [CLS] + word pieces + [SEP], padded later.

    Each line is its own row, so a person name never bleeds an `I-PER` tag across
    unrelated lines - the same clause-boundary idea the native applies between
    disconnected cells. Returns the padded-ready id rows and, per encoded word,
    the `(row, word_index, start, end)` span of its subtokens.
    """
    rows: list[list[int]] = []
    spans: list[tuple[int, int, int, int]] = []
    for row_idx, line in enumerate(lines):
        seq = [_CLS]
        for word_idx, word in enumerate(line):
            wps = wordpiece_encode(word, vocab)
            if not wps:
                continue
            if len(seq) + len(wps) + 1 >= max_seq:
                break  # native behaviour: stop the row, keep what fits
            start = len(seq)
            seq.extend(wps)
            spans.append((row_idx, word_idx, start, len(seq)))
        seq.append(_SEP)
        rows.append(seq)
    return rows, spans


def _softmax_probs(logits_row: np.ndarray, indices: tuple[int, int]) -> float:
    """Softmax mass of `indices` in one subtoken's logit row (native formula)."""
    mx = float(np.max(logits_row))
    exps = np.exp(logits_row.astype(np.float64) - mx)
    total = max(1e-12, float(np.sum(exps)))
    return float(sum(exps[k] for k in indices) / total)


class MbertNerReader:
    """Loads the embedded NER weights and scores words per line.

    The manifest pins the combined ONNX blob and the vocabulary by SHA-256; the
    `p0`/`p1` split exists for the Windows resource compiler and is reassembled
    here in memory the same way the native engine does at startup.
    """

    def __init__(self, models_dir: Path, intra_op_threads: int = 8):
        import onnxruntime as ort

        models_dir = Path(models_dir)
        manifest = load_model_manifest(models_dir)
        entry = manifest["models"][_NER_MANIFEST_KEY]
        blob = b"".join(resolve_model_path(models_dir, part).read_bytes() for part in entry["file_parts"])
        verify_model_digest(blob, entry["sha256"], _NER_MANIFEST_KEY)
        vocab_path = resolve_model_path(models_dir, entry["vocab_file"])
        verify_model_digest(vocab_path.read_bytes(), entry["vocab_sha256"], "ner_vocab")
        self.vocab = load_vocab(vocab_path)

        opts = ort.SessionOptions()
        opts.intra_op_num_threads = max(1, int(intra_op_threads))
        self.session = ort.InferenceSession(blob, sess_options=opts, providers=["CPUExecutionProvider"])

    def word_scores(self, lines: list[list[str]]) -> list[list[WordScore]]:
        """PER/ORG/LOC probability per word, batched over lines.

        Words a line skipped (row budget) keep a zero score - they were never
        classified, and the gate must see "not classified", never "not a name".
        """
        scores = [[WordScore(0.0, 0.0, 0.0) for _ in line] for line in lines]
        if not lines or not self.vocab:
            return scores

        rows, spans = build_line_rows(lines, self.vocab)
        for b0 in range(0, len(rows), _BATCH_LIMIT):
            batch = rows[b0 : b0 + _BATCH_LIMIT]
            logits = self._infer(batch)
            for span in spans:
                row_idx, word_idx, s0, s1 = span
                if not (b0 <= row_idx < b0 + len(batch)):
                    continue
                best = scores[row_idx][word_idx]
                for c in range(s0, s1):
                    lrow = logits[row_idx - b0, c]
                    best.per = max(best.per, _softmax_probs(lrow, PER_INDICES))
                    best.org = max(best.org, _softmax_probs(lrow, ORG_INDICES))
                    best.loc = max(best.loc, _softmax_probs(lrow, LOC_INDICES))
        return scores

    def _infer(self, batch: list[list[int]]) -> np.ndarray:
        """One forward pass over a padded id batch, shape (batch, seq, 9)."""
        seq_max = max(len(row) for row in batch)
        ids = np.zeros((len(batch), seq_max), dtype=np.int64)
        mask = np.zeros((len(batch), seq_max), dtype=np.int64)
        for r, row in enumerate(batch):
            ids[r, : len(row)] = row
            mask[r, : len(row)] = 1
        outputs = self.session.run(["logits"], {"input_ids": ids, "attention_mask": mask})
        logits = outputs[0]
        if logits.ndim != 3 or logits.shape[2] != len(LABELS):
            raise ModelManifestError(f"NER logits have shape {logits.shape}, expected (*, {len(LABELS)})")
        return logits
