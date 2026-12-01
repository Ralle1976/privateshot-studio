"""PrivateShot Desktop GUI (PySide6 companion to native Win32 PrivateShot.exe).

- Captures desktop directly into RAM (`SecurePixelBuffer`) with no temp disk cache.
- Executes embedded Stage-1 OCR + GLiNER2.5 ONNX Layout Classifier locally.
- Renders interactive review overlay (Red=REDACT, Amber=REVIEW, Green=SAFE).
- Saves ONLY the redacted PNG and immediately zeroes the raw pixel buffer.
"""

from __future__ import annotations

import json
import os
import sys
from pathlib import Path
from typing import List, Optional

import numpy as np
from PIL import Image, ImageDraw, ImageFont
from PySide6.QtCore import QRect, Qt
from PySide6.QtGui import QColor, QImage, QPainter, QPen, QPixmap
from PySide6.QtWidgets import (
    QApplication,
    QFileDialog,
    QHeaderView,
    QLabel,
    QMainWindow,
    QMessageBox,
    QPushButton,
    QScrollArea,
    QSplitter,
    QStatusBar,
    QTableWidget,
    QTableWidgetItem,
    QToolBar,
    QVBoxLayout,
    QWidget,
)

from src.pipeline.memory_guard import NetworkFirewallGuard, SecurePixelBuffer
from src.pipeline.pii_classifier import RedactionRegion
from src.pipeline.redactor import RedactionPipeline

DEFAULT_BUNDLE_VERSION = "unknown"
DEMO_FONT_CANDIDATES = ("segoeui.ttf", "arial.ttf", "calibri.ttf")


def _read_bundle_version(models_dir: Path) -> str:
    """Best-effort manifest read: a missing/broken manifest must not prevent startup."""
    try:
        manifest = json.loads((Path(models_dir) / "model_manifest.json").read_text(encoding="utf-8"))
        return str(manifest.get("pinned_bundle_version", DEFAULT_BUNDLE_VERSION))
    except (OSError, ValueError, AttributeError):
        return DEFAULT_BUNDLE_VERSION


def _load_demo_font(size: int) -> ImageFont.ImageFont:
    fonts_dir = Path(os.environ.get("WINDIR", "")) / "Fonts"
    for name in DEMO_FONT_CANDIDATES:
        path = fonts_dir / name
        if path.is_file():
            try:
                return ImageFont.truetype(str(path), size)
            except OSError:
                continue
    return ImageFont.load_default()


class OverlayCanvas(QLabel):
    """Interactive screenshot review canvas with click-to-toggle and drag-to-redact."""

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setAlignment(Qt.AlignTop | Qt.AlignLeft)
        self._base_pixmap: Optional[QPixmap] = None
        self._regions: List[RedactionRegion] = []
        self._show_safe = True
        self._drag_start = None
        self._drag_end = None
        self.on_region_changed = None

    def set_data(self, rgba: np.ndarray, regions: List[RedactionRegion], show_safe: bool = True):
        if rgba.ndim != 3 or rgba.shape[2] != 4:
            raise ValueError("Overlay canvas expects an HxWx4 RGBA buffer")
        h, w, _ = rgba.shape
        # Honour the buffer stride: QImage must not assume tightly packed rows.
        qimg = QImage(rgba.data, w, h, int(rgba.strides[0]), QImage.Format_RGBA8888).copy()
        self._base_pixmap = QPixmap.fromImage(qimg)
        self._regions = regions
        self._show_safe = show_safe
        self.setFixedSize(w, h)
        self.update()

    def clear_canvas(self):
        self._base_pixmap = None
        self._regions = []
        self.setPixmap(QPixmap())
        self.update()

    def set_show_safe(self, val: bool):
        self._show_safe = val
        self.update()

    def paintEvent(self, event):
        super().paintEvent(event)
        if self._base_pixmap is None:
            return
        painter = QPainter(self)
        painter.drawPixmap(0, 0, self._base_pixmap)

        for r in self._regions:
            rect = QRect(r.x - 2, r.y - 2, r.w + 4, r.h + 4)
            if r.action == "REDACT":
                painter.fillRect(rect, QColor(220, 38, 38, 100))
                painter.setPen(QPen(QColor(220, 38, 38), 2, Qt.SolidLine))
                painter.drawRect(rect)
            elif r.action == "REVIEW":
                painter.fillRect(rect, QColor(245, 158, 11, 90))
                painter.setPen(QPen(QColor(217, 119, 6), 2, Qt.DashLine))
                painter.drawRect(rect)
            elif r.action == "SAFE" and self._show_safe:
                painter.fillRect(rect, QColor(16, 185, 129, 40))
                painter.setPen(QPen(QColor(16, 185, 129), 1, Qt.DotLine))
                painter.drawRect(rect)

        if self._drag_start and self._drag_end:
            sel = QRect(self._drag_start, self._drag_end).normalized()
            painter.fillRect(sel, QColor(220, 38, 38, 90))
            painter.setPen(QPen(QColor(220, 38, 38), 2, Qt.SolidLine))
            painter.drawRect(sel)

    def mousePressEvent(self, event):
        if event.button() == Qt.LeftButton and self._base_pixmap is not None:
            pos = event.position().toPoint()
            for r in self._regions:
                if (r.x - 4) <= pos.x() <= (r.x + r.w + 4) and (r.y - 4) <= pos.y() <= (r.y + r.h + 4):
                    if r.action == "REDACT":
                        r.action = "SAFE"
                    else:
                        r.action = "REDACT"
                    r.user_overridden = True
                    self.update()
                    if self.on_region_changed:
                        self.on_region_changed()
                    return
            self._drag_start = pos
            self._drag_end = pos

    def mouseMoveEvent(self, event):
        if self._drag_start is not None:
            self._drag_end = event.position().toPoint()
            self.update()

    def mouseReleaseEvent(self, event):
        if self._drag_start is not None and self._drag_end is not None:
            sel = QRect(self._drag_start, self._drag_end).normalized()
            self._drag_start = None
            self._drag_end = None
            if sel.width() >= 10 and sel.height() >= 8:
                new_id = max((r.region_id for r in self._regions), default=-1) + 1
                self._regions.append(
                    RedactionRegion(
                        region_id=new_id,
                        x=sel.x(),
                        y=sel.y(),
                        w=sel.width(),
                        h=sel.height(),
                        text="<manual box>",
                        data_type="MANUAL_REDACTION",
                        confidence=1.0,
                        action="REDACT",
                        reason="User-drawn manual redaction",
                        user_overridden=True,
                    )
                )
                if self.on_region_changed:
                    self.on_region_changed()
            self.update()


class PrivateShotWindow(QMainWindow):
    def __init__(self, models_dir: Path):
        super().__init__()
        self.models_dir = models_dir
        self.bundle_version = _read_bundle_version(models_dir)
        self.pipeline = RedactionPipeline(models_dir, intra_op_threads=8)

        self.sec_buf: Optional[SecurePixelBuffer] = None
        self.regions: List[RedactionRegion] = []
        self.show_safe = True

        self.setWindowTitle(f"PrivateShot — Local Offline PII Redactor (Pinned {self.bundle_version})")
        self.resize(1380, 860)

        self._build_ui()

    def _build_ui(self):
        toolbar = QToolBar("Main")
        self.addToolBar(toolbar)

        btn_capture = QPushButton("Capture Screen (RAM)")
        btn_capture.clicked.connect(self.on_capture_screen)
        toolbar.addWidget(btn_capture)

        btn_demo = QPushButton("Load Built-in Demo")
        btn_demo.clicked.connect(self.on_load_demo)
        toolbar.addWidget(btn_demo)

        btn_redact_ambig = QPushButton("Redact All Ambiguous")
        btn_redact_ambig.clicked.connect(self.on_redact_all_ambiguous)
        toolbar.addWidget(btn_redact_ambig)

        btn_toggle_safe = QPushButton("Toggle Safe First-Names")
        btn_toggle_safe.clicked.connect(self.on_toggle_safe)
        toolbar.addWidget(btn_toggle_safe)

        btn_save = QPushButton("Save Redacted PNG & Zero RAM")
        btn_save.clicked.connect(self.on_save_redacted)
        toolbar.addWidget(btn_save)

        btn_wipe = QPushButton("Zero RAM & Reset")
        btn_wipe.clicked.connect(self.on_wipe_ram)
        toolbar.addWidget(btn_wipe)

        splitter = QSplitter(Qt.Horizontal)
        self.canvas = OverlayCanvas()
        self.canvas.on_region_changed = self._refresh_table
        scroll = QScrollArea()
        scroll.setWidget(self.canvas)
        splitter.addWidget(scroll)

        right_panel = QWidget()
        rv = QVBoxLayout(right_panel)
        rv.addWidget(QLabel("Detected Regions (Click box on canvas or row to toggle REDACT/SAFE):"))

        self.table = QTableWidget(0, 6)
        self.table.setHorizontalHeaderLabels(["Action", "Type", "Conf", "Coords (x,y,w,h)", "Text", "Neighborhood Context"])
        self.table.horizontalHeader().setSectionResizeMode(QHeaderView.ResizeToContents)
        self.table.horizontalHeader().setStretchLastSection(True)
        self.table.cellClicked.connect(self._on_table_click)
        rv.addWidget(self.table)
        splitter.addWidget(right_panel)
        splitter.setSizes([900, 460])

        self.setCentralWidget(splitter)
        self.status = QStatusBar()
        self.setStatusBar(self.status)
        self.status.showMessage(
            f"OFFLINE LOCKED | Bundle {self.bundle_version} | CPUExecutionProvider | RAM BUFFER: IDLE"
        )

    def _run_analysis(self, buf: SecurePixelBuffer):
        if self.sec_buf is not None and not self.sec_buf.is_zeroed:
            self.sec_buf.secure_zero()
        self.sec_buf = buf
        res = self.pipeline.analyze_buffer(buf)
        self.regions = res.regions
        self.canvas.set_data(buf.as_numpy(), self.regions, self.show_safe)
        self._refresh_table()
        self.status.showMessage(
            f"OFFLINE LOCKED | Latency: {res.total_ms:.1f} ms (OCR {res.ocr_ms:.1f} ms + GLiNER {res.ner_ms:.1f} ms) | "
            f"RSS: {res.rss_mb:.1f} MB | Regions: {len(res.regions)} | RAW BUFFER: ACTIVE IN RAM"
        )

    def _refresh_table(self):
        self.table.setRowCount(len(self.regions))
        for row, r in enumerate(self.regions):
            self.table.setItem(row, 0, QTableWidgetItem(r.action))
            self.table.setItem(row, 1, QTableWidgetItem(r.data_type))
            self.table.setItem(row, 2, QTableWidgetItem(f"{r.confidence:.2f}"))
            self.table.setItem(row, 3, QTableWidgetItem(f"({r.x},{r.y},{r.w},{r.h})"))
            self.table.setItem(row, 4, QTableWidgetItem(r.text))
            self.table.setItem(row, 5, QTableWidgetItem(r.reason))

    def _on_table_click(self, row: int, _col: int):
        if 0 <= row < len(self.regions):
            r = self.regions[row]
            r.action = "SAFE" if r.action == "REDACT" else "REDACT"
            r.user_overridden = True
            self.canvas.update()
            self._refresh_table()

    def on_capture_screen(self):
        self.hide()
        QApplication.processEvents()
        try:
            buf = self.pipeline.capture_to_ram()
            self._run_analysis(buf)
        finally:
            self.show()

    def on_load_demo(self):
        img = Image.new("RGBA", (960, 560), (246, 248, 251, 255))
        d = ImageDraw.Draw(img)
        fnt = _load_demo_font(16)
        d.text((30, 30), "Slack #eng-ops — PrivateShot Demo", fill=(25, 30, 40, 255), font=fnt)
        d.text((30, 75), "Hey Sarah, please verify Marcus Vance before release.", fill=(30, 35, 45, 255), font=fnt)
        d.text((30, 120), "First Name: Emma   Last Name: Weber", fill=(30, 35, 45, 255), font=fnt)
        d.text((30, 165), "First Name: Lucas", fill=(30, 35, 45, 255), font=fnt)
        d.text((30, 210), "Reviewer: Sarah J.   Doctor: Dr. Kowalski", fill=(30, 35, 45, 255), font=fnt)
        d.text((30, 255), "Email: d.chen@acme.io   IBAN: DE89370400440532013000", fill=(30, 35, 45, 255), font=fnt)
        buf = SecurePixelBuffer.from_rgba_array(np.asarray(img))
        self._run_analysis(buf)

    def on_redact_all_ambiguous(self):
        for r in self.regions:
            if r.action == "REVIEW":
                r.action = "REDACT"
                r.user_overridden = True
        self.canvas.update()
        self._refresh_table()

    def on_toggle_safe(self):
        self.show_safe = not self.show_safe
        self.canvas.set_show_safe(self.show_safe)

    def on_save_redacted(self):
        if self.sec_buf is None or self.sec_buf.is_zeroed:
            return
        out_path, _ = QFileDialog.getSaveFileName(self, "Save Redacted PNG", "redacted_shot.png", "PNG Files (*.png)")
        if not out_path:
            return
        receipt = self.pipeline.commit_and_save_redacted_png(self.sec_buf, self.regions, Path(out_path))
        self.canvas.clear_canvas()
        self.regions = []
        self._refresh_table()
        self.status.showMessage(
            f"Saved {receipt.redacted_count} redactions | RAW BUFFER: ZEROED (0x00 VERIFIED={receipt.raw_buffer_zeroed})"
        )
        QMessageBox.information(
            self,
            "Saved & Zeroed",
            f"Redacted screenshot saved to:\n{receipt.output_path}\n\nRaw RAM buffer zeroed: {receipt.raw_buffer_zeroed}",
        )

    def on_wipe_ram(self):
        if self.sec_buf is not None and not self.sec_buf.is_zeroed:
            ok = self.sec_buf.secure_zero()
            self.canvas.clear_canvas()
            self.regions = []
            self._refresh_table()
            self.status.showMessage(f"RAW BUFFER: ZEROED (0x00 VERIFIED={ok})")


def main():
    root = Path(__file__).resolve().parents[2]
    with NetworkFirewallGuard():
        app = QApplication(sys.argv)
        win = PrivateShotWindow(root / "models")
        win.show()
        sys.exit(app.exec())


if __name__ == "__main__":
    main()
