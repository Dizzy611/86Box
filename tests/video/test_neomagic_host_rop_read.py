import contextlib
import io
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

import neomagic_host_rop_read as reader


def capture():
    sources = (bytes(reader.SOURCE_SIZE) + reader.SOURCE_SEED * reader.CASES +
               bytes(reader.SPARSE_SIZE) + reader.SPARSE_SEED * reader.CASES)
    values = ([b"NMHROP01", 0xe3800000, 0x800, 0x800] +
              [value for _ in range(reader.CASES) for value in (0x801, 0x800, 65521)] +
              [1, 0x59, 0x59, 1, 1, 4, 1, 1, 0, 4, 1, 1] +
              [0x1234] * reader.PIXELS + [0xf800] * reader.PIXELS +
              [pixel for case in range(reader.CASES) for pixel in reader.expected_pixels(case)] +
              [1, 1, sources])
    return reader.CAPTURE.pack(*values)


def run_reader(data):
    output = io.StringIO()
    with patch.object(sys, "argv", ["reader", "capture.bin"]), \
         patch.object(Path, "read_bytes", return_value=data), \
         contextlib.redirect_stdout(output):
        reader.main()
    return output.getvalue()


class HostRopReaderTest(unittest.TestCase):
    def test_selected_models_are_distinct(self):
        self.assertNotEqual(reader.expected_pixels(0), reader.expected_pixels(1))
        self.assertNotEqual(reader.expected_pixels(1), reader.expected_pixels(2, clipped=True))
        self.assertNotEqual(reader.expected_pixels(1), reader.expected_pixels(3))
        self.assertNotEqual(reader.expected_pixels(0), reader.expected_pixels(3))

    def test_complete_modeled_capture(self):
        output = run_reader(capture())
        self.assertEqual(output.count("unclipped mismatches=0/1156"), 4)
        self.assertIn("clipped mismatches=5/1156", output)
        self.assertIn("Destination/source restored=True/True; timeout=False", output)

    def test_damaged_and_partial_capture_rejected(self):
        values = list(reader.CAPTURE.unpack(capture()))
        pixel_start = 4 + reader.CASES * 3 + 12
        values[pixel_start + 2 * reader.PIXELS] ^= 1
        with self.assertRaisesRegex(ValueError, "did not complete safely"):
            run_reader(reader.CAPTURE.pack(*values))
        values = list(reader.CAPTURE.unpack(capture()))
        flag_start = 4 + reader.CASES * 3
        values[flag_start + 5] = 2
        values[flag_start + 8] = 1
        values[flag_start + 9] = 1
        values[flag_start + 10] = 0
        values[flag_start + 11] = 0
        with self.assertRaisesRegex(ValueError, "did not complete safely"):
            run_reader(reader.CAPTURE.pack(*values))
        with self.assertRaisesRegex(ValueError, "expected"):
            run_reader(capture()[:-1])


if __name__ == "__main__":
    unittest.main()
