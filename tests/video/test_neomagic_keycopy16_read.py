#!/usr/bin/env python3
"""Tests for the NM2093 16-bit keyed-copy capture reader."""

import contextlib
import io
from pathlib import Path
import struct
import sys
import unittest
from unittest.mock import patch

import neomagic_keycopy16_read as reader


def capture():
    results = []
    for key in reader.KEYS:
        result = reader.expected_result(key, "16-bit")
        results.extend(struct.unpack(f"<{reader.PIXELS}H", result))
    sources = (bytes(reader.SOURCE_SIZE) + reader.SOURCE_SEED * reader.CASES +
               bytes(reader.SPARSE_SIZE) + reader.SPARSE_SEED * reader.CASES)
    values = ([b"NMK16001", 0xe3800000, 0x800, 0x800] +
              [value for _ in range(reader.CASES) for value in (0x800, 0x800, 65521)] +
              [1, 0x59, 0x59, 1, 1, 3, 1, 1, 0, 3, 1, 1] +
              [0x1234] * reader.PIXELS + [0xf800] * reader.PIXELS + results +
              [1, 1, sources])
    return reader.CAPTURE.pack(*values)


def run_reader(data):
    output = io.StringIO()
    with patch.object(sys, "argv", ["reader", "capture.bin"]), \
         patch.object(Path, "read_bytes", return_value=data), \
         contextlib.redirect_stdout(output):
        reader.main()
    return output.getvalue()


class KeyCopy16ReaderTests(unittest.TestCase):
    def test_complete_modeled_capture(self):
        output = run_reader(capture())
        self.assertIn("unkeyed comparison: 0/8000 byte mismatches", output)
        self.assertEqual(output.count("16-bit comparison: 0/8000 byte mismatches"), 2)
        self.assertIn("destination region/source restored=True/True", output)
        for mode in ("16-bit-byte-swapped", "low-byte", "high-byte", "per-byte"):
            self.assertNotEqual(reader.expected_result(0x5a3c, mode),
                                reader.expected_result(0x5a3c, "16-bit"))
        self.assertEqual(reader.expected_result(0x5a3c, "16-bit-byte-swapped"),
                         reader.expected_result(0x5a3c, "unkeyed"))
        self.assertNotEqual(reader.expected_result(0x3c00, "16-bit-byte-swapped"),
                            reader.expected_result(0x3c00, "unkeyed"))

    def test_hardware_disagreement_is_reported(self):
        data = bytearray(capture())
        first_result = 8 + (3 + reader.CASES * 3) * 4 + 12 + 2 * reader.PIXELS * 2
        data[first_result] ^= 1
        output = run_reader(bytes(data))
        self.assertIn("Changed bytes outside expected rectangle=1", output)
        self.assertIn("1/8000 byte mismatches", output)

    def test_wide_key_capture(self):
        cases, pixels = 4, 4 * reader.COLUMNS
        layout = struct.Struct(
            f"<8s{3 + cases * 3}I12B{(2 + cases) * pixels + 2}H"
            f"{(1 + cases) * (reader.SOURCE_SIZE + reader.SPARSE_SIZE)}s"
        )
        results = []
        for key, mode in ((0, "16-bit"), (0x5a3c, "unkeyed"),
                          (0x5a3c, "unkeyed"), (0x5a3c, "16-bit")):
            result = reader.expected_result(key, mode, pixels)
            results.extend(struct.unpack(f"<{pixels}H", result))
        sources = (bytes(reader.SOURCE_SIZE) + reader.SOURCE_SEED * cases +
                   bytes(reader.SPARSE_SIZE) + reader.SPARSE_SEED * cases)
        values = ([b"NMK16W01", 0xe3800000, 0x800, 0x800] +
                  [value for _ in range(cases) for value in (0x800, 0x800, 65521)] +
                  [1, 0x59, 0x59, 1, 1, 4, 1, 1, 0, 4, 1, 1] +
                  [0x1234] * pixels + [0xf800] * pixels + results + [1, 1, sources])
        output = run_reader(layout.pack(*values))
        self.assertIn("dword 5a3c5a3ch", output)
        self.assertIn("Entire 6400-byte destination region/source restored=True/True", output)
        self.assertEqual(output.count("16-bit comparison: 0/6400 byte mismatches"), 2)
        self.assertEqual(output.count("unkeyed comparison: 0/6400 byte mismatches"), 2)

    def test_reciprocal_key_capture(self):
        cases, pixels = 4, 4 * reader.COLUMNS
        layout = struct.Struct(
            f"<8s{3 + cases * 3}I12B{(2 + cases) * pixels + 2}H"
            f"{(1 + cases) * (reader.SOURCE_SIZE + reader.SPARSE_SIZE)}s"
        )
        keys = (None, 0, 0x5a3c, 0x3c5a)
        results = []
        for key in keys:
            result = reader.expected_result(key, "16-bit-byte-swapped", pixels,
                                            reader.SWAP_SOURCE_PIXELS)
            results.extend(struct.unpack(f"<{pixels}H", result))
        source_seed = struct.pack("<16H", *reader.SWAP_SOURCE_PIXELS)
        sources = (bytes(reader.SOURCE_SIZE) + source_seed * cases +
                   bytes(reader.SPARSE_SIZE) + reader.SPARSE_SEED * cases)
        values = ([b"NMK16S01", 0xe3800000, 0x800, 0x800] +
                  [value for _ in range(cases) for value in (0x800, 0x800, 65521)] +
                  [1, 0x59, 0x59, 1, 1, 4, 1, 1, 0, 4, 1, 1] +
                  [0x1234] * pixels + [0xf800] * pixels + results + [1, 1, sources])
        output = run_reader(layout.pack(*values))
        self.assertIn("word 5a3ch", output)
        self.assertIn("word 3c5ah", output)
        self.assertEqual(output.count("16-bit-byte-swapped comparison: 0/6400 byte mismatches"), 3)
        modes = ("16-bit", "16-bit-byte-swapped", "low-byte", "high-byte",
                 "per-byte", "per-byte-swapped", "unkeyed")
        for key in keys[2:]:
            candidates = [bytes(reader.expected_result(key, mode, pixels, reader.SWAP_SOURCE_PIXELS))
                          for mode in modes]
            self.assertEqual(len(set(candidates)), len(modes))
        swapped = reader.expected_result(0x5a3c, "16-bit-byte-swapped", pixels,
                                         reader.SWAP_SOURCE_PIXELS)
        direct = reader.expected_result(0x5a3c, "16-bit", pixels, reader.SWAP_SOURCE_PIXELS)
        self.assertEqual(swapped[1600 + 16 + 6:1600 + 16 + 10], b"\x3c\x5a\x34\x12")
        self.assertEqual(direct[1600 + 16 + 6:1600 + 16 + 10], b"\x34\x12\x5a\x3c")

    def test_truncated_and_incomplete_capture_rejected(self):
        data = capture()
        with self.assertRaisesRegex(ValueError, "expected"):
            run_reader(data[:-1])
        values = list(reader.CAPTURE.unpack(data))
        flag_start = 4 + reader.CASES * 3
        values[flag_start + 8] = 1
        values[flag_start + 9] = 1
        values[flag_start + 10] = 0
        values[flag_start + 11] = 0
        with self.assertRaisesRegex(ValueError, "did not complete safely"):
            run_reader(reader.CAPTURE.pack(*values))


if __name__ == "__main__":
    unittest.main()
