#!/usr/bin/env python3
"""Tests for the NM2093 control-field capture reader."""

import contextlib
import io
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

import neomagic_fillflags_read as reader


def capture():
    result = [0x1234] * reader.PIXELS
    for row in range(2):
        for col in range(4):
            result[(row + 1) * reader.COLUMNS + col + 8] = 0x5aa5
    sources = (bytes(reader.SOURCE_SIZE) + reader.SOURCE_SEED * reader.CASES +
               bytes(reader.SPARSE_SIZE) + reader.SPARSE_SEED * reader.CASES)
    values = ([b"NMFLG001", 0x08000000, 0x800, 0x800] +
              [value for _ in range(reader.CASES) for value in (0x801, 0x800, 65520)] +
              [1, 0x5a, 0x5a, 1, 1, reader.CASES, 1, 1, 0, reader.CASES, 1, 1] +
              [0x1234] * reader.PIXELS + [0xf800] * reader.PIXELS + result * reader.CASES +
              [1, 1, sources, 1] + [0x4321] * (1 + reader.CASES) * reader.ALT_PIXELS +
              [value for _ in range(reader.CASES) for value in (0x800, 0x800, 65521, 0, 0, 0x1234)] + [0])
    return reader.CAPTURE.pack(*values)


def run_reader(data):
    output = io.StringIO()
    with patch.object(sys, "argv", ["reader", "capture.bin"]), \
         patch.object(Path, "read_bytes", return_value=data), \
         contextlib.redirect_stdout(output):
        reader.main()
    return output.getvalue()


class FillFlagsReaderTests(unittest.TestCase):
    def test_complete_modeled_capture(self):
        output = run_reader(capture())
        self.assertIn("control=601c0a08", output)
        self.assertIn("control=607c0a08", output)
        self.assertEqual(output.count("destination changes=8, outside target=0"), 7)
        self.assertEqual(output.count("Before extent: destination changes=0"), 7)
        self.assertIn("alternate restored=True", output)

    def test_early_trigger_and_guard_change_reported(self):
        values = list(reader.CAPTURE.unpack(capture()))
        pre_start = len(values) - 6 * reader.CASES - 1
        values[pre_start + 3] = 1
        values[pre_start + 5] = 0x5aa5
        pixel_start = 4 + reader.CASES * 3 + 12 + 2 * reader.PIXELS
        values[pixel_start] = 0xffff
        output = run_reader(reader.CAPTURE.pack(*values))
        self.assertIn("Before extent: destination changes=1, alternate changes=0, target word=5aa5", output)
        self.assertIn("outside target=1", output)

    def test_incomplete_and_corrupt_capture_rejected(self):
        data = capture()
        with self.assertRaisesRegex(ValueError, "expected"):
            run_reader(data[:-1])
        values = list(reader.CAPTURE.unpack(data))
        values[0] = b"badmagic"
        with self.assertRaisesRegex(ValueError, "format"):
            run_reader(reader.CAPTURE.pack(*values))
        values = list(reader.CAPTURE.unpack(data))
        flag_start = 4 + reader.CASES * 3
        values[flag_start + 8] = 1
        values[flag_start + 9] = 1
        values[flag_start + 10] = 0
        with self.assertRaisesRegex(ValueError, "did not complete safely"):
            run_reader(reader.CAPTURE.pack(*values))
        values = list(reader.CAPTURE.unpack(data))
        values[-6 * reader.CASES - 1 + 3] = reader.PIXELS + 1
        with self.assertRaisesRegex(ValueError, "change count"):
            run_reader(reader.CAPTURE.pack(*values))
        values = list(reader.CAPTURE.unpack(data))
        values[-1] = 1
        with self.assertRaisesRegex(ValueError, "did not complete safely"):
            run_reader(reader.CAPTURE.pack(*values))


if __name__ == "__main__":
    unittest.main()
