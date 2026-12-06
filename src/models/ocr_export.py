"""Training + export of the Stage-1 OCR patch (glyph) recognizer."""

from __future__ import annotations

import hashlib
import os
from pathlib import Path

import numpy as np
import onnxruntime as ort
import torch
import torch.nn as nn
import torch.nn.functional as F
from PIL import Image, ImageDraw, ImageFont

from src.models.features import OCR_GLYPH_CHARS, _extract_glyph_feature
from src.models.onnx_proto import _node_proto, _tensor_proto, _value_info, build_onnx_model

TRAIN_FONTS = ("segoeui.ttf", "segoeuib.ttf", "arial.ttf", "arialbd.ttf", "consola.ttf", "calibri.ttf")
TRAIN_SIZES = (12, 13, 14, 15, 16, 18, 20, 22)


def _load_ui_fonts(fonts_dir: Path) -> list[ImageFont.FreeTypeFont | ImageFont.ImageFont]:
    loaded: list[ImageFont.FreeTypeFont | ImageFont.ImageFont] = []
    for fname in TRAIN_FONTS:
        fpath = fonts_dir / fname
        if fpath.is_file():
            for sz in TRAIN_SIZES:
                loaded.append(ImageFont.truetype(str(fpath), sz))
    if not loaded:
        loaded = [ImageFont.load_default()]
    return loaded


def export_ocr_patch_recognizer(onnx_path: Path, bin_path: Path) -> dict:
    """Train and export 16x16+6 ASCII glyph recognizer ONNX model on UI fonts."""
    torch.manual_seed(1337)
    rng = np.random.default_rng(1337)

    loaded_fonts = _load_ui_fonts(Path(os.environ.get("WINDIR", "")) / "Fonts")

    X_rows = []
    Y_rows = []
    for fnt in loaded_fonts:
        ref_img = Image.new("L", (64, 48), 0)
        ImageDraw.Draw(ref_img).text((8, 8), "Hg", fill=255, font=fnt)
        ref_arr = np.asarray(ref_img, dtype=np.float32) / 255.0
        rys, _ = np.where(ref_arr > 0.12)
        line_top = int(rys.min()) if len(rys) else 8
        line_bot = int(rys.max()) if len(rys) else 24

        for idx, ch in enumerate(OCR_GLYPH_CHARS):
            img = Image.new("L", (48, 48), 0)
            ImageDraw.Draw(img).text((8, 8), ch, fill=255, font=fnt)
            arr = np.asarray(img, dtype=np.float32) / 255.0
            ys, xs = np.where(arr > 0.12)
            if len(xs) == 0:
                continue
            y0, y1 = int(ys.min()), int(ys.max())
            x0, x1 = int(xs.min()), int(xs.max())
            crop = arr[y0 : y1 + 1, x0 : x1 + 1]
            feat = _extract_glyph_feature(crop, line_top, line_bot, y0, y1)
            X_rows.append(feat)
            Y_rows.append(idx)
            noisy = np.clip(crop * rng.uniform(0.88, 1.12), 0.0, 1.0)
            X_rows.append(_extract_glyph_feature(noisy, line_top, line_bot, y0, y1))
            Y_rows.append(idx)

    X = np.array(X_rows, dtype=np.float32)
    Y = np.array(Y_rows, dtype=np.int64)

    class GlyphNet(nn.Module):
        def __init__(self):
            super().__init__()
            self.fc1 = nn.Linear(262, 384)
            self.fc2 = nn.Linear(384, 192)
            self.fc3 = nn.Linear(192, len(OCR_GLYPH_CHARS))

        def forward(self, x):
            x = F.relu(self.fc1(x))
            x = F.relu(self.fc2(x))
            return self.fc3(x)

    net = GlyphNet()
    opt = torch.optim.AdamW(net.parameters(), lr=4e-3, weight_decay=1e-4)
    xt = torch.from_numpy(X)
    yt = torch.from_numpy(Y)
    net.train()
    for _ in range(36):
        perm = torch.randperm(len(yt))
        for i in range(0, len(yt), 256):
            b = perm[i : i + 256]
            opt.zero_grad()
            loss = F.cross_entropy(net(xt[b]), yt[b])
            loss.backward()
            opt.step()

    net.eval()
    with torch.no_grad():
        glyph_acc = float((net(xt).argmax(dim=-1) == yt).float().mean().item())

    sd = net.state_dict()
    w1 = sd["fc1.weight"].cpu().numpy().T
    b1 = sd["fc1.bias"].cpu().numpy()
    w2 = sd["fc2.weight"].cpu().numpy().T
    b2 = sd["fc2.bias"].cpu().numpy()
    w3 = sd["fc3.weight"].cpu().numpy().T
    b3 = sd["fc3.bias"].cpu().numpy()

    nodes = [
        _node_proto(["patch_feat", "ocr_w1"], ["h1_mm"], "MatMul", "ocr_mm1"),
        _node_proto(["h1_mm", "ocr_b1"], ["h1_add"], "Add", "ocr_add1"),
        _node_proto(["h1_add"], ["h1_relu"], "Relu", "ocr_relu1"),
        _node_proto(["h1_relu", "ocr_w2"], ["h2_mm"], "MatMul", "ocr_mm2"),
        _node_proto(["h2_mm", "ocr_b2"], ["h2_add"], "Add", "ocr_add2"),
        _node_proto(["h2_add"], ["h2_relu"], "Relu", "ocr_relu2"),
        _node_proto(["h2_relu", "ocr_w3"], ["logits_mm"], "MatMul", "ocr_mm3"),
        _node_proto(["logits_mm", "ocr_b3"], ["glyph_logits"], "Add", "ocr_add3"),
    ]
    inits = [
        _tensor_proto("ocr_w1", w1),
        _tensor_proto("ocr_b1", b1),
        _tensor_proto("ocr_w2", w2),
        _tensor_proto("ocr_b2", b2),
        _tensor_proto("ocr_w3", w3),
        _tensor_proto("ocr_b3", b3),
    ]
    onnx_bytes = build_onnx_model(
        graph_name="paddleocr_vl_patch_verifier_v2",
        nodes=nodes,
        initializers=inits,
        inputs=[_value_info("patch_feat", ["N", 262])],
        outputs=[_value_info("glyph_logits", ["N", len(OCR_GLYPH_CHARS)])],
    )
    onnx_path.write_bytes(onnx_bytes)

    sess = ort.InferenceSession(onnx_bytes, providers=["CPUExecutionProvider"])
    out = sess.run(None, {"patch_feat": X[:8]})[0]
    assert out.shape == (8, len(OCR_GLYPH_CHARS))

    header = b"PSWT" + (2).to_bytes(4, "little") + (len(OCR_GLYPH_CHARS)).to_bytes(4, "little") + (262).to_bytes(4, "little")
    bin_bytes = header + w1.tobytes() + w2.tobytes() + w3.tobytes()
    bin_path.write_bytes(bin_bytes)

    return {
        "ocr_onnx_size_bytes": len(onnx_bytes),
        "ocr_onnx_sha256": hashlib.sha256(onnx_bytes).hexdigest(),
        "ocr_bin_size_bytes": len(bin_bytes),
        "ocr_bin_sha256": hashlib.sha256(bin_bytes).hexdigest(),
        "glyph_train_acc": round(glyph_acc, 4),
    }
