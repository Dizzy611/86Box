import unittest

import neomagic_cursor_read as reader


def capture(**changes):
    values = dict(magic=b"NMCUR001", bar=0x08000000, status=0x800, mode=3,
                  index=9, lock=0, gr11=0, gr82=0, gr90=0x11,
                  first=0x23, second=0x23, a20=1, complete=1,
                  bytes=bytes(range(24)), words=bytes(range(24)),
                  dwords=bytes(range(24)))
    values.update(changes)
    return reader.CAPTURE.pack(*values.values())


class CursorReadTest(unittest.TestCase):
    def test_complete_capture(self):
        output = reader.describe(capture())
        self.assertIn("100    control    03020100  03020100  03020100", output)
        self.assertIn("114    address    17161514  17161514  17161514", output)
        self.assertIn("not reset defaults", output)

    def test_incomplete_or_invalid_capture(self):
        for invalid in (capture(a20=0), capture(complete=0), capture(status=0x801),
                        capture(status=0xffffffff), capture(bar=0),
                        capture(first=0x11, second=0x22), capture()[:-1]):
            with self.subTest(invalid=invalid):
                with self.assertRaises(ValueError):
                    reader.describe(invalid)
        with self.assertRaisesRegex(ValueError, "unsupported"):
            reader.describe(capture(magic=b"WRONG001"))

    def test_write_capture(self):
        baseline = list(reader.CAPTURE.unpack(capture(magic=b"NMCUW001")))
        written = bytes.fromhex("0000000040010000f00000000000ff00ffff0000470e0000")
        data = reader.WRITE_CAPTURE.pack(*baseline, 1, 1, written, bytes(range(24)))
        output = reader.describe(data)
        self.assertIn("104    x          00000140  07060504", output)
        self.assertIn("write-only state", output)
        with self.assertRaisesRegex(ValueError, "incomplete"):
            reader.describe(reader.WRITE_CAPTURE.pack(*baseline, 1, 0, written, bytes(24)))


if __name__ == "__main__":
    unittest.main()
