#!/usr/bin/env python3
"""Generate deterministic wire_vectors.json for C++/TS parity tests."""

from __future__ import annotations

import json
from pathlib import Path

OUTPUT = Path(__file__).with_name("wire_vectors.json")
UINT_WIDTHS = {"u8": 1, "u16": 2, "u32": 4, "u64": 8, "u128": 16}


def scalar(name: str, kind: str, value: int) -> dict[str, object]:
    data = value.to_bytes(UINT_WIDTHS[kind], "big").hex()
    return {"name": name, "kind": kind, "value_hex": data, "hex": data}


def string(name: str, text: str) -> dict[str, object]:
    payload = text.encode("utf-8")
    data = len(payload).to_bytes(2, "big").hex() + payload.hex()
    return {"name": name, "kind": "string", "text": text, "hex": data}


def frame(
    name: str,
    direction: str,
    command: int,
    payload_hex: str,
    kind: str = "frame",
    control: int = 0,
) -> dict[str, object]:
    payload = bytes.fromhex(payload_hex)
    size, width = (5, 2) if direction == "c2s" else (7, 4)
    total = size + len(payload)
    data = (
        total.to_bytes(width, "big").hex()
        + control.to_bytes(1, "big").hex()
        + command.to_bytes(2, "big").hex()
        + payload.hex()
    )
    return {
        "name": name,
        "kind": kind,
        "direction": direction,
        "command_hex": command.to_bytes(2, "big").hex(),
        "payload_hex": payload.hex(),
        "hex": data,
    }


def build_vectors() -> list[dict[str, object]]:
    return [
        scalar("u8_zero", "u8", 0),
        scalar("u8_max", "u8", 0xFF),
        scalar("u16_1234", "u16", 0x1234),
        scalar("u16_max", "u16", 0xFFFF),
        scalar("u32_89abcdef", "u32", 0x89ABCDEF),
        scalar("u32_max", "u32", 0xFFFFFFFF),
        scalar("u64_0123456789abcdef", "u64", 0x0123456789ABCDEF),
        scalar("u64_max", "u64", 0xFFFFFFFFFFFFFFFF),
        scalar(
            "u128_112233445566778899aabbccddeeff00",
            "u128",
            0x112233445566778899AABBCCDDEEFF00,
        ),
        scalar("u128_max", "u128", (1 << 128) - 1),
        string("string_empty", ""),
        string("string_ascii_hello", "hello"),
        string("string_utf8_chinese", "中文"),
        frame("frame_c2s_payload", "c2s", 0x1234, "aabb"),
        frame("frame_c2s_empty", "c2s", 0x0007, ""),
        frame("frame_s2c_payload", "s2c", 0x5678, "deadbeef"),
        frame("frame_s2c_empty", "s2c", 0x0102, ""),
        frame("frame_s2c_bad_control", "s2c", 0x0001, "",
              kind="frame_invalid", control=1),
    ]


def main() -> None:
    lines = [
        "{",
        '  "schema": "pkqgo-wire-vectors-v1",',
        '  "generator": "tests/fixtures/generate_wire_vectors.py",',
        '  "vectors": [',
    ]
    vectors = build_vectors()
    for index, vector in enumerate(vectors):
        suffix = "," if index + 1 < len(vectors) else ""
        lines.append("    " + json.dumps(vector, ensure_ascii=False) + suffix)
    lines.extend(["  ]", "}"])
    OUTPUT.write_text("\n".join(lines) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
