#!/usr/bin/env python3
"""Tests for the NM2093 16-bit host-transfer capture reader."""

import contextlib
import io
from pathlib import Path
import struct
import sys
import unittest
from unittest.mock import patch

import neomagic_host16_read as reader


def capture():
    results = []
    for width, height in reader.SHAPES:
        result = reader.expected_result(width, height, 1600, reader.HOST_DATA[:width * height * 2])
        results.extend(struct.unpack(f"<{reader.PIXELS}H", result))
    sources = (bytes(reader.SOURCE_SIZE) + reader.SOURCE_SEED * reader.CASES +
               bytes(reader.SPARSE_SIZE) + reader.SPARSE_SEED * reader.CASES)
    values = ([b"NMH16001", 0xe3800000, 0x800, 0x800] +
              [value for _ in range(reader.CASES) for value in (0x801, 0x800, 65521)] +
              [1, 0x59, 0x59, 1, 1, 2, 1, 1, 0, 2, 1, 1] +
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


class Host16ReaderTests(unittest.TestCase):
    def test_complete_modeled_capture(self):
        output = run_reader(capture())
        self.assertEqual(output.count("destination stride=1600: 0/8000 byte mismatches"), 2)
        self.assertIn("destination region/source restored=True/True", output)

    def test_hardware_disagreement_is_reported(self):
        data = bytearray(capture())
        first_result = 8 + (3 + reader.CASES * 3) * 4 + 12 + 2 * reader.PIXELS * 2
        data[first_result] ^= 1
        output = run_reader(bytes(data))
        self.assertIn("Changed bytes outside expected rectangle=1", output)
        self.assertIn("1/8000 byte mismatches", output)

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
