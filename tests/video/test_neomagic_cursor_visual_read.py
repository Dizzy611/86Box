import unittest

import neomagic_cursor_visual_read as reader


def capture(background=False, edge=False, **changes):
    values = dict(magic=b"NMCUV001", bar=0x08000000, status=0x800,
                  index=9, lock=0, gr11=0, gr82=0, active_gr82=1,
                  first=0x12, second=0x12, a20=1, saved=1, stage1=1,
                  stage2=1, image_restored=1, rect_restored=1, registers=bytes(24))
    values.update(changes)
    if edge:
        values["magic"] = b"NMCUE001"
        items = list(values.values())
        items[14:14] = [1, 1]
        return reader.EDGE_CAPTURE.pack(*items)
    if background:
        values["magic"] = b"NMCUB001"
        items = list(values.values())
        items.insert(14, 1)
        return reader.BACKGROUND_CAPTURE.pack(*items)
    return reader.CAPTURE.pack(*values.values())

def address_capture():
    data = list(reader.EDGE_CAPTURE.unpack(capture(edge=True)))
    data[0] = b"NMCUA001"
    data.insert(12, 1)
    return reader.ADDRESS_CAPTURE.pack(*data)

def near_address_capture():
    data = list(reader.ADDRESS_CAPTURE.unpack(address_capture()))
    data[0] = b"NMCUC001"
    data[16:16] = [1, 1, 1]
    return reader.NEAR_ADDRESS_CAPTURE.pack(*data)

def latch_address_capture():
    data = list(reader.NEAR_ADDRESS_CAPTURE.unpack(near_address_capture()))
    data[0] = b"NMCUL001"
    data.insert(16, 1)
    data[20:20] = [1, 0, 1]
    return reader.LATCH_ADDRESS_CAPTURE.pack(*data)


class CursorVisualReadTest(unittest.TestCase):
    def test_completed_capture(self):
        output = reader.describe(capture())
        self.assertIn("2 stages reached", output)
        self.assertIn("Visible behavior requires", output)

    def test_completed_background_capture(self):
        self.assertIn("3 stages reached", reader.describe(capture(background=True)))

    def test_completed_edge_capture(self):
        self.assertIn("4 stages reached", reader.describe(capture(edge=True)))

    def test_completed_topleft_capture(self):
        data = bytearray(capture(edge=True))
        data[:8] = b"NMCUT001"
        self.assertIn("4 stages reached", reader.describe(data))

    def test_completed_address_capture(self):
        output = reader.describe(address_capture())
        self.assertIn("3 stages reached", output)
        self.assertIn("Both cursor test images verified", output)
        self.assertIn("Both saved images", output)

    def test_completed_near_address_capture(self):
        output = reader.describe(near_address_capture())
        self.assertIn("3 stages reached", output)
        self.assertIn("images verified after each stage", output)

    def test_completed_address_swap_capture(self):
        data = bytearray(near_address_capture())
        data[:8] = b"NMCUS001"
        self.assertIn("3 stages reached", reader.describe(data))

    def test_completed_address_latch_capture(self):
        output = reader.describe(latch_address_capture())
        self.assertIn("4 stages reached", output)
        self.assertIn("GR82 disabled/re-enabled=00/01", output)

    def test_incomplete_capture_rejected(self):
        for data in (capture(saved=0), capture(stage2=0), capture(image_restored=0),
                     capture(rect_restored=0), capture(gr82=1), capture(status=0x801),
                     capture(first=0, second=1), capture(active_gr82=0), capture()[:-1],
                     capture(background=True)[:-1], capture(edge=True)[:-1],
                     address_capture()[:-1], near_address_capture()[:-1],
                     latch_address_capture()[:-1]):
            with self.subTest(data=data):
                with self.assertRaises(ValueError):
                    reader.describe(data)

    def test_incomplete_latch_capture_rejected(self):
        for offset, value in ((13, 0), (17, 0), (18, 1), (19, 0)):
            data = bytearray(latch_address_capture())
            data[16 + offset] = value
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                    reader.describe(data)

    def test_unstable_near_address_images_rejected(self):
        for offset in (13, 14, 15):
            data = bytearray(near_address_capture())
            data[8 + 4 + 4 + offset] = 0
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                    reader.describe(data)

    def test_incomplete_address_capture_rejected(self):
        for offset in (9, 12, 14):
            data = bytearray(address_capture())
            data[8 + 4 + 4 + offset] = 0
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                    reader.describe(data)

    def test_incomplete_third_stage_rejected(self):
        data = bytearray(capture(background=True))
        data[8 + 4 + 4 + 11] = 0
        with self.assertRaises(ValueError):
            reader.describe(data)

    def test_incomplete_edge_stages_rejected(self):
        for offset in (11, 12):
            data = bytearray(capture(edge=True))
            data[8 + 4 + 4 + offset] = 0
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                reader.describe(data)


if __name__ == "__main__":
    unittest.main()
