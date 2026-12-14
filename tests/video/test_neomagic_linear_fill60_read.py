#!/usr/bin/env python3
"""Tests for the NM2093 600c0a08 capture reader."""

import contextlib
import io
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

import neomagic_linear_fill60_read as reader


def capture():
    early = [0x1234] * reader.PIXELS
    final = early.copy()
    for row in range(2):
        for col in range(4):
            final[(row + 1) * reader.COLUMNS + col + 8] = 0x5aa5
    sources = (bytes(reader.SOURCE_SIZE) + reader.SOURCE_SEED * reader.CASES +
               bytes(reader.SPARSE_SIZE) + reader.SPARSE_SEED * reader.CASES)
    values = ([b"NMF60002", 0xe3800000, 0x800, 0x800] +
              [value for _ in range(reader.CASES) for value in (0x801, 0x800, 65521)] +
              [1, 0x59, 0x59, 1, 1, 2, 1, 1, 0, 2, 1, 1] +
              [0x1234] * reader.PIXELS + [0xf800] * reader.PIXELS + early + final +
              [1, 1, sources, 1] + [0x4321] * (1 + reader.CASES) * reader.ALT_PIXELS)
    return reader.CAPTURE.pack(*values)


def run_reader(data):
    output = io.StringIO()
    with patch.object(sys, "argv", ["reader", "capture.bin"]), \
         patch.object(Path, "read_bytes", return_value=data), \
         contextlib.redirect_stdout(output):
        reader.main()
    return output.getvalue()


class LinearFill60ReaderTests(unittest.TestCase):
    def test_complete_capture(self):
        output = run_reader(capture())
        self.assertIn("Changed words=0", output)
        self.assertIn("Changed words=8, bytes=16, outside 4x2 target=0", output)
        self.assertIn("Destination/source restored=True/True", output)
        self.assertIn("alternate restored=True", output)

    def test_guard_change_is_reported(self):
        data = bytearray(capture())
        first_result = 8 + (3 + reader.CASES * 3) * 4 + 12 + 2 * reader.PIXELS * 2
        data[first_result] ^= 1
        self.assertIn("outside 4x2 target=1", run_reader(bytes(data)))

    def test_alternate_region_change_is_reported(self):
        values = list(reader.CAPTURE.unpack(capture()))
        alt_start = len(values) - (1 + reader.CASES) * reader.ALT_PIXELS
        values[alt_start + reader.ALT_PIXELS + reader.ALT_COLUMNS + 4] = 0x5aa5
        self.assertIn("Alternate X/Y region changed words=1, outside 4x2 target=0",
                      run_reader(reader.CAPTURE.pack(*values)))

    def test_incomplete_capture_rejected(self):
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

    def test_bad_magic_a20_and_status_rejected(self):
        values = list(reader.CAPTURE.unpack(capture()))
        values[0] = b"BADMAGIC"
        with self.assertRaisesRegex(ValueError, "format"):
            run_reader(reader.CAPTURE.pack(*values))
        values = list(reader.CAPTURE.unpack(capture()))
        values[4 + reader.CASES * 3 + 2] ^= 1
        with self.assertRaisesRegex(ValueError, "A20"):
            run_reader(reader.CAPTURE.pack(*values))
        values = list(reader.CAPTURE.unpack(capture()))
        values[5] |= 1
        with self.assertRaisesRegex(ValueError, "non-quiescent"):
            run_reader(reader.CAPTURE.pack(*values))


if __name__ == "__main__":
    unittest.main()
