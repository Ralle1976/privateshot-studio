"""Stage-2 GLiNER2.5-base ONNX Entity & Layout-Context Classifier.

Executes `models/gliner25_pii_layout.onnx` in-process via ONNX Runtime
(`CPUExecutionProvider` locked, zero external calls) combined with the spatial
token/layout graph from `src/pipeline/layout_graph.py`.

Classification rules:
- Isolated first name ("Hi Sarah,", "Assigned: Alex") -> SAFE (not redacted).
- First + last name together (adjacent, comma-inverted, wrapped, table cells)
  -> FULL_NAME -> REDACT.
- Ambiguous cases (First+Initial, Honorific+Surname, dual-use words, wide gaps,
  truncated/low-confidence OCR) -> AMBIGUOUS_NAME -> REVIEW.
- Structured PII (email, phone, tax id, card, IBAN, street, DOB with label
  context, API keys, IP addresses) -> REDACT.
"""

from __future__ import annotations

import math
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Sequence

import numpy as np
import onnxruntime as ort

from src.models.features import CLASS_LABELS
from src.pipeline.key_rescue import detect_garbled_secret_word
from src.pipeline.knowledge_pack import KnowledgePackError, load_knowledge_pack_file
from src.pipeline.label_glue import fold_glued_label_regions, split_glued_label_tokens
from src.pipeline.label_value import SECRET, values_behind_label
from src.pipeline.layout_graph import MAX_TOKENS, build_layout_graph
from src.pipeline.model_manifest import (
    ModelManifestError,
    load_model_manifest,
    resolve_model_path,
    verify_model_digest,
)
from src.pipeline.name_heuristics import is_name_shape_word
from src.pipeline.name_in_filename import detect_sub_token_name, split_parts, sub_token_pixel_range
from src.pipeline.ocr_engine import OCRToken
from src.pipeline.pack_rules import PackRules
from src.pipeline.pii_patterns import clean_word, fold_german, is_date_shape

STRUCTURED_TYPES = {
    "EMAIL",
    "PHONE_NUMBER",
    "SSN_TAX_ID",
    "CREDIT_CARD",
    "IBAN_ACCOUNT",
    "STREET_ADDRESS",
    "DATE_OF_BIRTH",
    "API_KEY_SECRET",
    "IP_ADDRESS",
}
STRUCTURED_COLUMNS = {
    "EMAIL": 9,
    "PHONE_NUMBER": 10,
    "SSN_TAX_ID": 11,
    "CREDIT_CARD": 12,
    "IBAN_ACCOUNT": 13,
    "STREET_ADDRESS": 14,
    "DATE_OF_BIRTH": 15,
    "API_KEY_SECRET": 16,
}


@dataclass
class RedactionRegion:
    region_id: int
    x: int
    y: int
    w: int
    h: int
    text: str
    data_type: str
    confidence: float
    action: str  # "REDACT" | "REVIEW" | "SAFE"
    reason: str
    token_ids: List[int] = field(default_factory=list)
    user_overridden: bool = False
    # The region covers a part of its word (a name inside a file name). Its edges are
    # pixel anchors, not OCR estimates: the padding around a detected region would eat
    # the separator and the file name around it.
    sub_token: bool = False


def _safe_confidence(value: float) -> float:
    """Clamp model output to a finite [0, 1] value (NaN/inf must never reach a receipt)."""
    try:
        conf = float(value)
    except (TypeError, ValueError):
        return 0.0
    if not math.isfinite(conf):
        return 0.0
    return round(min(1.0, max(0.0, conf)), 4)


class GLiNERLayoutPIIClassifier:
    """In-process GLiNER2.5-base ONNX + Spatial Neighborhood Graph Classifier."""

    def __init__(self, models_dir: Path, intra_op_threads: int = 8):
        self.models_dir = Path(models_dir)
        manifest_path = self.models_dir / "model_manifest.json"
        try:
            manifest = load_model_manifest(self.models_dir)
            meta = manifest["models"]["gliner25_layout_pii"]
            # The manifest names the file: it must not point outside the model directory.
            onnx_path = resolve_model_path(self.models_dir, meta["file"])
            expected = str(meta["sha256"]).lower()
        except (ModelManifestError, KeyError, TypeError) as exc:
            raise RuntimeError(f"Invalid GLiNER model manifest at {manifest_path}: {exc}") from exc

        onnx_bytes = onnx_path.read_bytes()
        verify_model_digest(onnx_bytes, expected, "GLiNER")

        opts = ort.SessionOptions()
        opts.intra_op_num_threads = max(1, int(intra_op_threads))
        opts.inter_op_num_threads = 1
        opts.graph_optimization_level = ort.GraphOptimizationLevel.ORT_ENABLE_ALL

        self.session = ort.InferenceSession(
            onnx_bytes, sess_options=opts, providers=["CPUExecutionProvider"]
        )
        del onnx_bytes

        # The engine loads its seed pack at startup and keeps running without it
        # when the pack refuses to load; a refused pack means empty rules here,
        # never a crash (mirror of the native seed-load fail-open path).
        try:
            self.pack_rules = PackRules.from_pack(
                load_knowledge_pack_file(self.models_dir)
            )
        except (OSError, KnowledgePackError):
            self.pack_rules = PackRules()

    def _build_layout_graph(
        self, tokens: List[OCRToken], enable_ip_address: bool = False
    ) -> tuple[np.ndarray, np.ndarray, Dict[int, dict]]:
        return build_layout_graph(tokens, enable_ip_address)

    def classify(
        self, tokens: List[OCRToken], enable_ip_address: bool = False
    ) -> List[RedactionRegion]:
        """Run GLiNER2.5 ONNX inference + layout region assembly.

        `enable_ip_address` mirrors the native engine's opt-in IP layer; with it off
        (the factory default) no address is reported.
        """
        if not tokens:
            return []
        if len(tokens) > MAX_TOKENS:
            raise ValueError(f"Refusing to classify {len(tokens)} tokens (limit {MAX_TOKENS}).")

        # The recogniser hands a label glued onto its value back as ONE word
        # ('Telefon:0176', 'Passwort.geheim123'). Split those first, like the
        # shipped engine does: every rule below sees a label and a value, and
        # `label_origin` proves which words were one printed word. A page the
        # split would grow past the token limit stays whole - a refused page
        # loses every redaction, a missed claim loses one.
        #
        # Unlike before, this reference now loads the knowledge pack exactly like
        # the engine (same parser, same Zero-PII gate): a word a pack rule fully
        # matches stays whole across the split, and a clean word a rule fully
        # matches is claimed as CUSTOM_PATTERN_REGEX below - default-config
        # parity is exact, the parity suite proves it.
        raw_tokens = tokens
        tokens, label_origin = split_glued_label_tokens(
            tokens, clean_word, keep_whole=self.pack_rules.keep_whole
        )
        if len(tokens) > MAX_TOKENS:
            tokens, label_origin = raw_tokens, list(range(len(raw_tokens)))

        tok_feats, nbr_feats, meta_map = self._build_layout_graph(tokens, enable_ip_address)

        # The engine's forced-type pass runs before stage-2: a clean word a pack
        # rule fully matches is claimed CUSTOM_PATTERN_REGEX with the engine's
        # reason string, skipping already-forced, UI-stopword and >64-char words.
        self.pack_rules.claim_matches(tokens, meta_map)

        logits, conf_scores = self.session.run(
            None,
            {"token_features": tok_feats, "neighbor_features": nbr_feats},
        )

        shifted = logits - np.max(logits, axis=1, keepdims=True)
        exp_l = np.exp(shifted)
        probs = exp_l / np.sum(exp_l, axis=1, keepdims=True)
        pred_ids = np.argmax(probs, axis=1)

        consumed: set[int] = set()
        regions: List[RedactionRegion] = []

        for i, tok in enumerate(tokens):
            if i in consumed:
                continue

            cid = int(pred_ids[i])
            cls_name = CLASS_LABELS[cid]
            p_redact, p_review, p_safe = [float(x) for x in conf_scores[i]]
            meta = meta_map[i]

            if meta["forced_type"]:
                cls_name = meta["forced_type"]
            elif cls_name in ("SAFE_FIRST_NAME_ONLY", "FULL_NAME", "AMBIGUOUS_NAME"):
                # Stage-2 ONNX may not create name classes unless a structural name/form feature fired
                has_name_feat = (
                    tok_feats[i, 3] >= 0.6
                    or tok_feats[i, 4] >= 0.6
                    or any(nbr_feats[i, k] > 0.0 for k in (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11))
                )
                if not has_name_feat:
                    continue

            if cls_name == "NONE":
                continue
            elif cls_name == "SAFE_FIRST_NAME_ONLY":
                if nbr_feats[i, 1] > 0.0 or nbr_feats[i, 0] > 0.0 or nbr_feats[i, 8] > 0.0:
                    cls_name = "FULL_NAME"
                    action = "REDACT"
                    conf = max(p_redact, 0.85)
                else:
                    action = "SAFE"
                    conf = p_safe
            elif cls_name == "AMBIGUOUS_NAME":
                action = "REVIEW"
                conf = p_review
            else:
                if cls_name in STRUCTURED_COLUMNS and meta["forced_type"] is None:
                    if tok_feats[i, STRUCTURED_COLUMNS[cls_name]] < 0.5:
                        continue
                if cls_name == "DATE_OF_BIRTH" and nbr_feats[i, 12] < 0.5:
                    continue
                # A date of birth is a date: the model may label a clock time
                # ('09:21') as DATE_OF_BIRTH, and a chat timestamp is not personal data.
                if cls_name == "DATE_OF_BIRTH" and not is_date_shape(tok.text):
                    continue
                action = "REDACT"
                conf = max(p_redact, float(probs[i, cid]))

            span_ids = list(meta["span_tokens"])
            pair_with = meta["pair_with"]
            if pair_with is not None and pair_with not in span_ids:
                pt = tokens[pair_with]
                same_row_close = abs(pt.cy - tok.cy) <= 14 and abs(pt.x - tok.x2) <= 140
                wrapped_close = 0 < pt.y - tok.y2 <= 40 and abs(pt.x - tok.x) <= 50
                if same_row_close or wrapped_close:
                    span_ids.append(pair_with)

            span_ids = [idx for idx in span_ids if idx not in consumed]
            if not span_ids:
                continue
            consumed.update(span_ids)

            x1 = min(tokens[k].x for k in span_ids)
            y1 = min(tokens[k].y for k in span_ids)
            x2 = max(tokens[k].x2 for k in span_ids)
            y2 = max(tokens[k].y2 for k in span_ids)
            span_text = " ".join(tokens[k].text for k in sorted(span_ids))

            regions.append(
                RedactionRegion(
                    region_id=len(regions),
                    x=x1,
                    y=y1,
                    w=max(1, x2 - x1),
                    h=max(1, y2 - y1),
                    text=span_text,
                    data_type=cls_name,
                    confidence=_safe_confidence(conf),
                    action=action,
                    reason=meta["reason"],
                    token_ids=span_ids,
                )
            )

        regions.extend(self._file_name_regions(tokens, consumed))
        regions.extend(self._key_rescue_regions(tokens, consumed))
        regions.extend(self._label_value_regions(tokens, consumed, label_origin))
        # The split invented halves of words; the caller passed whole words. Fold
        # the regions back onto the caller's words before the ids are numbered -
        # boxes and token ids the caller sees stay in its index space.
        fold_glued_label_regions(regions, raw_tokens, label_origin)
        for position, region in enumerate(regions):
            region.region_id = position
        return regions

    def _file_name_regions(
        self, tokens: List[OCRToken], consumed: set[int]
    ) -> List[RedactionRegion]:
        """A person name inside a file name: 'Bewerbung_Anna-Lena_Fuchs.pdf'.

        For the OCR the whole file name is one word, so the name inside it stayed
        readable. The region covers the name only, anchored at the separators in the
        picture. When the anchors cannot be proven, the whole word is covered instead:
        too much is a cosmetic loss, a readable name is a data leak.
        """
        regions: List[RedactionRegion] = []
        for index, tok in enumerate(tokens):
            if index in consumed or not tok.sep_bars:
                continue
            name = detect_sub_token_name(tok.text, is_name_shape_word)
            if name is None:
                # The recogniser lost a separator: the picture shows more bars
                # than the text has underscores ('Bewerbung_Anna-Lena_Fuchs.pdf'
                # comes back as 'Baverbung/nna-Lena_Fuchs.pdf'), so the parts
                # cannot be trusted and the name rule cannot run. That is the same
                # unprovable position the geometry fails safe on - cover the whole
                # word, but only when it actually carries a name-shaped part, so a
                # plain document file name stays readable.
                if len(tok.sep_bars) <= tok.text.count("_"):
                    continue
                if not any(is_name_shape_word(part) for part, _start, _end in split_parts(tok.text)):
                    continue
                regions.append(
                    RedactionRegion(
                        region_id=-1,
                        x=tok.x,
                        y=tok.y,
                        w=max(1, tok.w),
                        h=max(1, tok.h),
                        text=tok.text,
                        data_type="FULL_NAME",
                        confidence=0.90,
                        action="REDACT",
                        reason="Personenname im Dateinamen (Trenner vom OCR verloren, Wort gesichert geschwaerzt)",
                        token_ids=[index],
                        sub_token=False,
                    )
                )
                continue
            span = sub_token_pixel_range(tok.text, name, tok.sep_bars, tok.x, tok.w)
            if span is None:
                x0, x1 = tok.x, tok.x + tok.w
                sub = False
            else:
                x0, x1 = span
                sub = True
            regions.append(
                RedactionRegion(
                    region_id=-1,
                    x=x0,
                    y=tok.y,
                    w=max(1, x1 - x0),
                    h=max(1, tok.h),
                    text=name.text,
                    data_type="FULL_NAME",
                    confidence=0.90,
                    action="REDACT",
                    reason=("Personenname im Dateinamen (Sub-Token-Region)" if sub
                            else "Personenname im Dateinamen (Wort gesichert geschwaerzt)"),
                    token_ids=[index],
                    sub_token=sub,
                )
            )
        return regions

    def _key_rescue_regions(
        self, tokens: List[OCRToken], consumed: set[int]
    ) -> List[RedactionRegion]:
        """An API key the OCR read with a garbled body: the prefix came back exactly,
        the random body carries confusion glyphs, and the clean-read secret regex
        never matched - so the classifier produced no region and the key stayed
        readable. A word with a provider key prefix and a long, mostly token-charset
        body is a key: the whole word box is covered, too much is a cosmetic loss,
        a leaked credential is worse.
        """
        regions: List[RedactionRegion] = []
        for index, tok in enumerate(tokens):
            if index in consumed:
                continue
            if not detect_garbled_secret_word(tok.text):
                continue
            regions.append(
                RedactionRegion(
                    region_id=-1,
                    x=tok.x,
                    y=tok.y,
                    w=max(1, tok.w),
                    h=max(1, tok.h),
                    text=tok.text,
                    data_type="API_KEY_SECRET",
                    confidence=0.90,
                    action="REDACT",
                    reason="API-Schluessel mit entstelltem OCR-Text (Praefix-Anker)",
                    token_ids=[index],
                )
            )
        return regions

    def _label_value_regions(
        self, tokens: List[OCRToken], consumed: set[int], origin: Sequence[int]
    ) -> List[RedactionRegion]:
        """A value behind the label that names it: a secret, and a login name.

        The shipped engine redacts a value that carries no structure of its own
        when a label in front of it names a secret ('Passwort: geheim123',
        'password=hunter2', 'Authorization: Bearer eyJ...'), and asks the user
        about a login name behind its label ('Benutzername: mmuster71'). The
        reference had no such rule, so every gate that judges through Python
        saw a class of secrets the product removes as nothing at all.

        The rule and its word lists are the native engine's
        (`src/pipeline/label_value.py`); `origin` proves which words the
        label/value split cut out of one printed word.
        """
        regions: List[RedactionRegion] = []
        low = [fold_german(clean_word(token.text)) for token in tokens]
        for value, _label, kind in values_behind_label(
            tokens, low, lambda index: index in consumed, origin
        ):
            token = tokens[value]
            if kind == SECRET:
                data_type, action, confidence = "API_KEY_SECRET", "REDACT", 0.90
                reason = (
                    "Geheimwert hinter einer Geheimnis-Beschriftung "
                    "(der Wert traegt keine eigene Struktur)"
                )
            else:
                data_type, action, confidence = "AMBIGUOUS_NAME", "REVIEW", 0.60
                reason = "Anmeldename hinter einer Anmelde-Beschriftung (Pruefung)"
            regions.append(
                RedactionRegion(
                    region_id=-1,
                    x=token.x,
                    y=token.y,
                    w=max(1, token.w),
                    h=max(1, token.h),
                    text=token.text,
                    data_type=data_type,
                    confidence=confidence,
                    action=action,
                    reason=reason,
                    token_ids=[value],
                )
            )
            consumed.add(value)
        return regions
