from __future__ import annotations

import hashlib
import struct
import unittest
import zlib

from scripts.unixnu.complzss import HEADER_BYTES, MAGIC, decode_complzss


def complzss_blob(output: bytes, *, trailer: bytes = b"") -> bytes:
    # In each standard LZSS flag group, a set low-order bit selects a literal.
    # Split at eight bytes so the fixtures also exercise flag-byte boundaries.
    compressed = bytearray()
    for offset in range(0, len(output), 8):
        group = output[offset:offset + 8]
        compressed.append((1 << len(group)) - 1)
        compressed.extend(group)
    header = MAGIC + struct.pack(
        ">4I", zlib.adler32(output) & 0xFFFFFFFF, len(output), len(compressed), 1,
    ) + bytes(HEADER_BYTES - 24)
    return header + bytes(compressed) + trailer


class ComplzssDecoderTests(unittest.TestCase):
    def test_decodes_legacy_header_and_records_verified_identity(self):
        expected = b"ABCD"
        blob = complzss_blob(expected, trailer=b"extra")

        decoded, report = decode_complzss(blob)

        self.assertEqual(decoded, expected)
        self.assertEqual(report["format"], "complzss-apple-legacy-lzss")
        self.assertEqual(report["decoder_package"], "lzss")
        self.assertEqual(report["header"]["raw_bytes"], len(expected))
        self.assertTrue(report["header"]["adler32_match"])
        self.assertEqual(report["input_sha256"], hashlib.sha256(blob).hexdigest())
        self.assertEqual(report["output_sha256"], hashlib.sha256(expected).hexdigest())
        self.assertEqual(report["trailer_bytes"], 5)

    def test_decodes_literal_groups_across_flag_byte_boundaries(self):
        expected = b"a literal stream longer than eight bytes"
        decoded, report = decode_complzss(complzss_blob(expected))

        self.assertEqual(decoded, expected)
        self.assertEqual(report["header"]["raw_bytes"], len(expected))

    def test_rejects_non_complzss_magic(self):
        with self.assertRaisesRegex(ValueError, "expected complzss magic"):
            decode_complzss(b"bvx2" + bytes(500))

    def test_rejects_unsupported_version(self):
        blob = bytearray(complzss_blob(b"version fixture"))
        struct.pack_into(">I", blob, 20, 2)
        with self.assertRaisesRegex(ValueError, "unsupported complzss version"):
            decode_complzss(bytes(blob))

    def test_rejects_nonzero_reserved_header_padding(self):
        blob = bytearray(complzss_blob(b"padding fixture"))
        blob[24] = 1
        with self.assertRaisesRegex(ValueError, "reserved header padding"):
            decode_complzss(bytes(blob))

    def test_rejects_truncated_compressed_stream(self):
        blob = complzss_blob(b"truncated fixture")
        with self.assertRaisesRegex(ValueError, "stream is truncated"):
            decode_complzss(blob[:-1])

    def test_rejects_raw_size_mismatch(self):
        blob = bytearray(complzss_blob(b"declared size fixture"))
        declared, = struct.unpack_from(">I", blob, 12)
        struct.pack_into(">I", blob, 12, declared + 1)
        with self.assertRaisesRegex(ValueError, "decoded size mismatch"):
            decode_complzss(bytes(blob))

    def test_rejects_adler32_mismatch(self):
        blob = bytearray(complzss_blob(b"checksum fixture"))
        blob[8] ^= 0x01
        with self.assertRaisesRegex(ValueError, "Adler-32 mismatch"):
            decode_complzss(bytes(blob))


if __name__ == "__main__":
    unittest.main()
