import contextlib
import io
from pathlib import Path
import struct
import sys
import unittest
from unittest.mock import patch

import neomagic_host8_read as reader


def capture(unaligned=False, fill=False):
    first, cases = (5, 8) if fill else (3, 2) if unaligned else (0, 3)
    magic = b"NMF80001" if fill else b"NMH8U001" if unaligned else b"NMH8A001"
    sources = (bytes(reader.SOURCE_SIZE) + reader.SOURCE_SEED * cases +
               bytes(reader.SPARSE_SIZE) + reader.SPARSE_SEED * cases)
    results = [word for case in range(first, first + cases)
               for word in struct.unpack(
                   f"<{reader.PIXELS}H",
                   reader.expected_fill_pixels(case, 2) if fill else reader.expected_pixels(case))]
    values = ([magic, 0xe3800000, 0x800, 0x800] +
              [value for _ in range(cases) for value in (0x801, 0x800, 65521)] +
              [1, 0x59, 0x59, 1, 1, cases, 1, 1, 0, cases, 1, 1] +
              [0x1234] * reader.PIXELS + [0x5a5a] * reader.PIXELS +
              results + [1, 1, sources])
    return reader.capture_format(cases).pack(*values)


def run_reader(data):
    output = io.StringIO()
    with patch.object(sys, "argv", ["reader", "capture.bin"]), \
         patch.object(Path, "read_bytes", return_value=data), \
         contextlib.redirect_stdout(output):
        reader.main()
    return output.getvalue()


class Host8ReaderTest(unittest.TestCase):
    def test_candidate_models_are_distinct(self):
        self.assertNotEqual(reader.expected_pixels(0), reader.expected_pixels(1))
        self.assertNotEqual(reader.expected_pixels(1), reader.expected_pixels(2))
        self.assertNotEqual(reader.expected_pixels(3), reader.expected_pixels(3, row_padded=False))

    def test_complete_modeled_capture(self):
        output = run_reader(capture())
        self.assertEqual(output.count("Row-padded model mismatches=0/2312"), 2)
        self.assertIn("Fill model mismatches=0/2312", output)
        self.assertIn("Destination/source restored=True/True; timeout=False", output)
        output = run_reader(capture(unaligned=True))
        self.assertEqual(output.count("Row-padded model mismatches=0/2312"), 2)
        self.assertEqual(output.count("Continuous model mismatches=6/2312"), 2)
        output = run_reader(capture(fill=True))
        self.assertEqual(output.count("2-byte absolute model mismatches=0/2312"), 8)
        self.assertEqual(output.count("Changed guard bytes=0"), 8)
        self.assertNotEqual(reader.expected_fill_pixels(6, 2), reader.expected_fill_pixels(6, 2, False))
        self.assertNotEqual(reader.expected_fill_pixels(5, 2), reader.expected_fill_pixels(5, 4))

    def test_damaged_and_partial_capture_rejected(self):
        layout = reader.capture_format(3)
        values = list(layout.unpack(capture()))
        pixel_start = 4 + 3 * 3 + 12
        values[pixel_start + 2 * reader.PIXELS] ^= 1
        with self.assertRaisesRegex(ValueError, "did not complete safely"):
            run_reader(layout.pack(*values))
        values = list(layout.unpack(capture()))
        flag_start = 4 + 3 * 3
        values[flag_start + 5] = 2
        values[flag_start + 8] = 1
        values[flag_start + 9] = 1
        values[flag_start + 10] = 0
        values[flag_start + 11] = 0
        with self.assertRaisesRegex(ValueError, "did not complete safely"):
            run_reader(layout.pack(*values))
        with self.assertRaisesRegex(ValueError, "expected"):
            run_reader(capture()[:-1])


if __name__ == "__main__":
    unittest.main()
