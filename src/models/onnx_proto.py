"""Minimal ONNX ModelProto writer (opset 17, no `onnx` package dependency).

Serializes the small MLP graphs used by PrivateShot directly into protobuf wire
format so model export stays reproducible in offline environments.
"""

from __future__ import annotations

from typing import Sequence

import numpy as np


def _varint(n: int) -> bytes:
    out = bytearray()
    while True:
        b = n & 0x7F
        n >>= 7
        out.append(b | 0x80 if n else b)
        if not n:
            break
    return bytes(out)


def _ld(field: int, data: bytes) -> bytes:
    return _varint((field << 3) | 2) + _varint(len(data)) + data


def _vi(field: int, val: int) -> bytes:
    return _varint((field << 3) | 0) + _varint(val)


def _si(field: int, val: int) -> bytes:
    return _vi(field, val & 0xFFFFFFFFFFFFFFFF)


def _attr_int(name: str, val: int) -> bytes:
    return _ld(1, name.encode("utf-8")) + _vi(20, 2) + _si(3, val)


def _type_proto_float(dims: Sequence[int | str]) -> bytes:
    dim_bytes = b""
    for d in dims:
        if isinstance(d, str):
            dim_bytes += _ld(1, _ld(2, d.encode("utf-8")))
        else:
            dim_bytes += _ld(1, _vi(1, int(d)))
    tensor_type = _vi(1, 1) + _ld(2, dim_bytes)
    return _ld(1, tensor_type)


def _value_info(name: str, dims: Sequence[int | str]) -> bytes:
    return _ld(1, name.encode("utf-8")) + _ld(2, _type_proto_float(dims))


def _tensor_proto(name: str, arr: np.ndarray) -> bytes:
    arr = np.ascontiguousarray(arr, dtype=np.float32)
    data = b"".join(_vi(1, d) for d in arr.shape)
    data += _vi(2, 1)
    data += _ld(8, name.encode("utf-8"))
    data += _ld(9, arr.tobytes())
    return data


def _node_proto(
    inputs: Sequence[str],
    outputs: Sequence[str],
    op_type: str,
    name: str,
    attrs: Sequence[bytes] = (),
) -> bytes:
    b = b"".join(_ld(1, i.encode("utf-8")) for i in inputs)
    b += b"".join(_ld(2, o.encode("utf-8")) for o in outputs)
    b += _ld(3, name.encode("utf-8"))
    b += _ld(4, op_type.encode("utf-8"))
    for a in attrs:
        b += _ld(5, a)
    return b


def build_onnx_model(
    graph_name: str,
    nodes: Sequence[bytes],
    initializers: Sequence[bytes],
    inputs: Sequence[bytes],
    outputs: Sequence[bytes],
    opset: int = 17,
) -> bytes:
    graph = b""
    for n in nodes:
        graph += _ld(1, n)
    graph += _ld(2, graph_name.encode("utf-8"))
    for init in initializers:
        graph += _ld(5, init)
    for inp in inputs:
        graph += _ld(11, inp)
    for out in outputs:
        graph += _ld(12, out)

    opset_import = _ld(1, b"") + _vi(2, opset)
    model = (
        _vi(1, 8)
        + _ld(8, opset_import)
        + _ld(2, b"PrivateShot-ONNX-Exporter")
        + _ld(7, graph)
    )
    return model
