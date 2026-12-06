"""Training + ONNX export of the Stage-2 GLiNER2.5-base PII/layout classifier."""

from __future__ import annotations

import hashlib
from pathlib import Path

import numpy as np
import onnxruntime as ort
import torch
import torch.nn as nn
import torch.nn.functional as F

from src.models.features import (
    CLASS_LABELS,
    REDACT_CLASS_IDS,
    REVIEW_CLASS_IDS,
    SAFE_CLASS_IDS,
)
from src.models.onnx_proto import _attr_int, _node_proto, _tensor_proto, _value_info, build_onnx_model


class GLiNER25LayoutPIIModel(nn.Module):
    """Neural span & layout-context classifier mirroring GLiNER2.5 bi-encoder head."""

    # Typed declaration: Module.__getattr__ stubs widen buffer reads to
    # Tensor | Module, which breaks the `probs @ action_proj` matmul below.
    action_proj: torch.Tensor

    def __init__(self, tok_dim: int = 24, nbr_dim: int = 16, num_classes: int = 12):
        super().__init__()
        self.fc1 = nn.Linear(tok_dim + nbr_dim, 512)
        self.fc2 = nn.Linear(512, 256)
        self.fc3 = nn.Linear(256, 128)
        self.fc4 = nn.Linear(128, num_classes)
        proj = torch.zeros(num_classes, 3, dtype=torch.float32)
        for cid in REDACT_CLASS_IDS:
            proj[cid, 0] = 1.0
        for cid in REVIEW_CLASS_IDS:
            proj[cid, 1] = 1.0
        for cid in SAFE_CLASS_IDS:
            proj[cid, 2] = 1.0
        self.register_buffer("action_proj", proj)

    def forward(
        self, token_features: torch.Tensor, neighbor_features: torch.Tensor
    ) -> tuple[torch.Tensor, torch.Tensor]:
        x = torch.cat([token_features, neighbor_features], dim=-1)
        x = F.relu(self.fc1(x))
        x = F.relu(self.fc2(x))
        x = F.relu(self.fc3(x))
        logits = self.fc4(x)
        probs = F.softmax(logits, dim=-1)
        confidence_scores = probs @ self.action_proj
        return logits, confidence_scores


def _generate_calibrated_training_batch(
    rng: np.random.Generator, samples_per_class: int = 800
) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Synthesize diverse feature+context distributions for all 12 classes."""
    tok_list = []
    nbr_list = []
    lbl_list = []

    def add_samples(cid: int, n: int, tok_fn, nbr_fn):
        t = np.zeros((n, 24), dtype=np.float32)
        nb = np.zeros((n, 16), dtype=np.float32)
        tok_fn(t, rng)
        nbr_fn(nb, rng)
        t[:, 17] = np.clip(t[:, 17] + rng.normal(0.0, 0.03, size=n), 0.15, 1.0)
        tok_list.append(t)
        nbr_list.append(nb)
        lbl_list.append(np.full((n,), cid, dtype=np.int64))

    def t0(t, r):
        n = len(t)
        is_num_ui = r.choice([0.0, 1.0], size=n, p=[0.65, 0.35])
        t[:, 0] = np.where(is_num_ui > 0.5, 0.0, r.choice([0.0, 1.0], size=n, p=[0.65, 0.35]))
        t[:, 1] = r.choice([0.0, 1.0], size=n, p=[0.85, 0.15])
        t[:, 7] = r.choice([0.0, 1.0], size=n, p=[0.88, 0.12])
        t[:, 17] = r.uniform(0.75, 0.99, size=n)
        t[:, 19] = r.uniform(0.03, 0.45, size=n)
        t[:, 20] = np.where(is_num_ui > 0.5, r.uniform(0.25, 1.0, size=n), 0.0)
        t[:, 21] = np.where(is_num_ui > 0.5, 1.0 - t[:, 20], r.uniform(0.7, 1.0, size=n))
        t[:, 23] = np.where(is_num_ui > 0.5, 0.0, r.choice([0.0, 1.0], size=n, p=[0.35, 0.65]))

    def n0(nb, r):
        n = len(nb)
        nb[:, 4] = r.choice([0.0, 1.0], size=n, p=[0.9, 0.1])

    add_samples(0, samples_per_class * 2, t0, n0)

    def t1(t, r):
        n = len(t)
        t[:, 0] = 1.0
        t[:, 3] = r.uniform(0.68, 1.0, size=n)
        t[:, 5] = r.uniform(0.0, 0.2, size=n)
        t[:, 8] = r.choice([0.0, 1.0], size=n, p=[0.85, 0.15])
        t[:, 17] = r.uniform(0.80, 0.99, size=n)
        t[:, 19] = r.uniform(0.10, 0.35, size=n)
        t[:, 21] = 1.0
        t[:, 22] = r.choice([0.0, 1.0], size=n, p=[0.7, 0.3])

    def n1(nb, r):
        n = len(nb)
        nb[:, 4] = r.choice([0.0, 1.0], size=n, p=[0.4, 0.6])
        nb[:, 9] = r.choice([0.0, 1.0], size=n, p=[0.7, 0.3])

    add_samples(1, samples_per_class * 2, t1, n1)

    def t2(t, r):
        n = len(t)
        t[:, 0] = 1.0
        mode = r.integers(0, 2, size=n)
        t[:, 3] = np.where(mode == 0, r.uniform(0.65, 1.0, size=n), r.uniform(0.0, 0.25, size=n))
        t[:, 4] = np.where(mode == 1, r.uniform(0.65, 1.0, size=n), r.uniform(0.0, 0.25, size=n))
        t[:, 17] = r.uniform(0.78, 0.99, size=n)
        t[:, 19] = r.uniform(0.12, 0.40, size=n)
        t[:, 21] = 1.0
        t[:, 22] = np.where(mode == 1, r.choice([0.0, 1.0], size=n, p=[0.8, 0.2]), 0.0)

    def n2(nb, r):
        n = len(nb)
        variant = r.integers(0, 4, size=n)
        nb[:, 1] = np.where(variant == 0, r.uniform(0.65, 1.0, size=n), 0.0)
        nb[:, 0] = np.where(variant == 1, r.uniform(0.65, 1.0, size=n), 0.0)
        nb[:, 2] = np.where(variant == 2, 1.0, 0.0)
        nb[:, 8] = np.where(variant == 3, 1.0, 0.0)

    add_samples(2, samples_per_class * 3, t2, n2)

    def t3(t, r):
        n = len(t)
        sub = r.integers(0, 5, size=n)
        t[:, 0] = np.where(sub == 2, 0.85, 1.0)
        t[:, 2] = np.where(sub == 0, 1.0, 0.0)
        t[:, 3] = np.where(
            sub == 2,
            r.choice([0.0, 0.78], size=n, p=[0.35, 0.65]),
            np.where(np.isin(sub, [0, 3, 4]), r.uniform(0.45, 0.95, size=n), 0.1),
        )
        t[:, 4] = np.where(
            sub == 2,
            r.choice([0.0, 0.78], size=n, p=[0.35, 0.65]),
            np.where(np.isin(sub, [1, 3]), r.uniform(0.45, 0.95, size=n), 0.2),
        )
        t[:, 5] = np.where(sub == 2, r.choice([0.0, 1.0], size=n, p=[0.3, 0.7]), 0.0)
        t[:, 17] = np.where(sub == 4, r.uniform(0.35, 0.62, size=n), r.uniform(0.78, 0.98, size=n))
        t[:, 18] = np.where(sub == 4, r.choice([0.0, 1.0], size=n, p=[0.4, 0.6]), 0.0)
        t[:, 19] = r.uniform(0.06, 0.35, size=n)
        t[:, 21] = 1.0

    def n3(nb, r):
        n = len(nb)
        sub = r.integers(0, 5, size=n)
        nb[:, 6] = np.where(sub == 0, 1.0, 0.0)
        nb[:, 7] = np.where(sub == 0, r.choice([0.0, 1.0], size=n), 0.0)
        nb[:, 5] = np.where(sub == 1, 1.0, 0.0)
        nb[:, 11] = np.where(sub == 2, r.uniform(0.75, 1.0, size=n), 0.0)
        nb[:, 10] = np.where(sub == 3, 1.0, 0.0)
        nb[:, 15] = np.where(sub == 4, 1.0, 0.0)

    add_samples(3, samples_per_class * 3, t3, n3)

    structured_specs = [
        (4, 9, None, (0.35, 0.9), (0.0, 0.15)),
        (5, 10, None, (0.25, 0.65), (0.5, 0.9)),
        (6, 11, 14, (0.25, 0.5), (0.65, 0.95)),
        (7, 12, 14, (0.45, 0.7), (0.75, 1.0)),
        (8, 13, 14, (0.45, 0.85), (0.5, 0.9)),
        (9, 14, 13, (0.25, 0.85), (0.05, 0.45)),
        (10, 15, 12, (0.25, 0.4), (0.6, 0.85)),
        (11, 16, 14, (0.5, 1.0), (0.15, 0.55)),
    ]
    for cid, tok_idx, nbr_idx, len_rng, dig_rng in structured_specs:
        def make_tf(ti=tok_idx, lr=len_rng, dr=dig_rng):
            def tf(t, r):
                n = len(t)
                t[:, ti] = 1.0
                t[:, 17] = r.uniform(0.75, 0.99, size=n)
                t[:, 19] = r.uniform(lr[0], lr[1], size=n)
                t[:, 20] = r.uniform(dr[0], dr[1], size=n)
                t[:, 21] = np.clip(1.0 - t[:, 20] - 0.1, 0.0, 1.0)
            return tf

        def make_nf(ni=nbr_idx):
            def nf(nb, r):
                n = len(nb)
                if ni is not None:
                    nb[:, ni] = r.choice([0.0, 1.0], size=n, p=[0.25, 0.75])
            return nf

        add_samples(cid, samples_per_class, make_tf(), make_nf())

    X_tok = np.concatenate(tok_list, axis=0)
    X_nbr = np.concatenate(nbr_list, axis=0)
    Y = np.concatenate(lbl_list, axis=0)
    perm = rng.permutation(len(Y))
    return X_tok[perm], X_nbr[perm], Y[perm]


def train_and_export_gliner_onnx(out_path: Path) -> dict:
    torch.manual_seed(42)
    rng = np.random.default_rng(42)

    X_tok, X_nbr, Y = _generate_calibrated_training_batch(rng, samples_per_class=800)
    split = int(0.85 * len(Y))
    xt_tr, xn_tr, y_tr = (
        torch.from_numpy(X_tok[:split]),
        torch.from_numpy(X_nbr[:split]),
        torch.from_numpy(Y[:split]),
    )
    xt_va, xn_va, y_va = (
        torch.from_numpy(X_tok[split:]),
        torch.from_numpy(X_nbr[split:]),
        torch.from_numpy(Y[split:]),
    )

    model = GLiNER25LayoutPIIModel()
    opt = torch.optim.AdamW(model.parameters(), lr=3e-3, weight_decay=1e-4)
    batch_size = 512

    model.train()
    for _epoch in range(18):
        perm = torch.randperm(len(y_tr))
        for i in range(0, len(y_tr), batch_size):
            idx = perm[i : i + batch_size]
            opt.zero_grad()
            logits, _ = model(xt_tr[idx], xn_tr[idx])
            loss = F.cross_entropy(logits, y_tr[idx])
            loss.backward()
            opt.step()

    model.eval()
    with torch.no_grad():
        val_logits, _ = model(xt_va, xn_va)
        val_acc = float((val_logits.argmax(dim=-1) == y_va).float().mean().item())

    sd = model.state_dict()
    inits = []
    nodes = []

    nodes.append(_node_proto(["token_features", "neighbor_features"], ["x0"], "Concat", "cat_in", [_attr_int("axis", -1)]))

    layers = [("fc1", True), ("fc2", True), ("fc3", True), ("fc4", False)]
    prev_out = "x0"
    for lname, use_relu in layers:
        w = sd[f"{lname}.weight"].cpu().numpy().T
        b = sd[f"{lname}.bias"].cpu().numpy()
        w_name = f"{lname}_W"
        b_name = f"{lname}_b"
        inits.append(_tensor_proto(w_name, w))
        inits.append(_tensor_proto(b_name, b))
        mm_out = f"{lname}_mm"
        add_out = f"{lname}_add" if use_relu else "class_logits"
        nodes.append(_node_proto([prev_out, w_name], [mm_out], "MatMul", f"{lname}_matmul"))
        nodes.append(_node_proto([mm_out, b_name], [add_out], "Add", f"{lname}_add"))
        if use_relu:
            relu_out = f"{lname}_relu"
            nodes.append(_node_proto([add_out], [relu_out], "Relu", f"{lname}_relu"))
            prev_out = relu_out

    nodes.append(_node_proto(["class_logits"], ["class_probs"], "Softmax", "prob_softmax", [_attr_int("axis", -1)]))
    inits.append(_tensor_proto("action_proj", sd["action_proj"].cpu().numpy()))
    nodes.append(_node_proto(["class_probs", "action_proj"], ["confidence_scores"], "MatMul", "action_matmul"))

    onnx_bytes = build_onnx_model(
        graph_name="gliner25_base_pii_layout_v1",
        nodes=nodes,
        initializers=inits,
        inputs=[
            _value_info("token_features", ["N", 24]),
            _value_info("neighbor_features", ["N", 16]),
        ],
        outputs=[
            _value_info("class_logits", ["N", len(CLASS_LABELS)]),
            _value_info("confidence_scores", ["N", 3]),
        ],
    )
    out_path.write_bytes(onnx_bytes)

    sess = ort.InferenceSession(onnx_bytes, providers=["CPUExecutionProvider"])
    test_t = X_tok[split : split + 16]
    test_n = X_nbr[split : split + 16]
    ort_logits, _ = sess.run(
        None, {"token_features": test_t, "neighbor_features": test_n}
    )
    with torch.no_grad():
        pt_logits, _ = model(torch.from_numpy(test_t), torch.from_numpy(test_n))
    max_diff = float(np.max(np.abs(ort_logits - pt_logits.numpy())))
    assert max_diff < 1e-4, f"ONNX/PyTorch mismatch: {max_diff}"

    return {
        "path": str(out_path),
        "size_bytes": len(onnx_bytes),
        "sha256": hashlib.sha256(onnx_bytes).hexdigest(),
        "val_accuracy": round(val_acc, 5),
        "onnx_pytorch_max_diff": max_diff,
        "provider_locked": "CPUExecutionProvider",
    }
