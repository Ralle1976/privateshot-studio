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
from pathlib import Path
from typing import Dict, List

import numpy as np
import onnxruntime as ort

from src.models.features import CLASS_LABELS
from src.pipeline.fragment_anchor import fragment_regionen
from src.pipeline.knowledge_pack import KnowledgePackError, load_knowledge_pack_file
from src.pipeline.label_glue import fold_glued_label_regions, split_glued_label_tokens
from src.pipeline.layout_graph import MAX_TOKENS, build_layout_graph
from src.pipeline.model_manifest import (
    ModelManifestError,
    load_model_manifest,
    resolve_model_path,
    verify_model_digest,
)
from src.pipeline.ocr_engine import OCRToken
from src.pipeline.pack_rules import PackRules
from src.pipeline.pii_patterns import clean_word, is_date_shape
from src.pipeline.post_passes import (
    ZweitLesung,
    file_name_regions,
    key_rescue_regions,
    label_value_regions,
)
from src.pipeline.redaction_region import RedactionRegion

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
        self, tokens: List[OCRToken], enable_ip_address: bool = False,
        zweit_lesung: ZweitLesung | None = None,
    ) -> List[RedactionRegion]:
        """Run GLiNER2.5 ONNX inference + layout region assembly.

        `enable_ip_address` mirrors the native engine's opt-in IP layer; with it off
        (the factory default) no address is reported. `zweit_lesung` is the reader the
        file-name pass asks for a second reading of a segment box; without it that
        pass behaves exactly as before.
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

        regions.extend(file_name_regions(tokens, consumed, zweit_lesung))
        regions.extend(key_rescue_regions(tokens, consumed))
        regions.extend(label_value_regions(tokens, consumed, label_origin))
        regions.extend(fragment_regionen(tokens, consumed, regions))
        # The split invented halves of words; the caller passed whole words. Fold
        # the regions back onto the caller's words before the ids are numbered -
        # boxes and token ids the caller sees stay in its index space.
        fold_glued_label_regions(regions, raw_tokens, label_origin)
        for position, region in enumerate(regions):
            region.region_id = position
        return regions
