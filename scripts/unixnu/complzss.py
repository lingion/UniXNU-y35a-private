"""Strict decoder for Apple's legacy complzss-wrapped LZSS payloads."""

from __future__ import annotations

import hashlib
from importlib.metadata import PackageNotFoundError, packages_distributions, version
import struct
import zlib


MAGIC = b"complzss"
HEADER_BYTES = 0x180
FORMAT_VERSION = 1
MAX_DECOMPRESSED_BYTES = 256 * 1024 * 1024


def _lzss_decoder_version() -> str:
    """Return the installed version of the distribution providing ``lzss``.

    CI pins the ``lzss`` distribution; other installs ship the same module
    via e.g. ``pylzss``. Resolve the provider instead of assuming its name.
    """
    try:
        return version("lzss")
    except PackageNotFoundError:
        for dist in packages_distributions().get("lzss", []):
            try:
                return f"{dist}=={version(dist)}"
            except PackageNotFoundError:
                continue
    raise RuntimeError("cannot determine the installed lzss decoder distribution")


def decode_complzss(blob: bytes) -> tuple[bytes, dict]:
    """Decode a complete complzss blob and verify its declared size/checksum."""
    if len(blob) < HEADER_BYTES:
        raise ValueError("complzss input is shorter than its 0x180-byte header")
    if blob[:8] != MAGIC:
        raise ValueError(f"expected complzss magic, got {blob[:8].hex()}")

    expected_adler, raw_size, compressed_size, format_version = struct.unpack_from(">4I", blob, 8)
    if format_version != FORMAT_VERSION:
        raise ValueError(f"unsupported complzss version flag: {format_version}")
    if any(blob[24:HEADER_BYTES]):
        raise ValueError("complzss reserved header padding is not zero")
    if raw_size < 1 or raw_size > MAX_DECOMPRESSED_BYTES:
        raise ValueError(f"complzss raw size is outside the allowed range: {raw_size}")
    if compressed_size < 1:
        raise ValueError("complzss compressed stream is empty")

    stream_end = HEADER_BYTES + compressed_size
    if stream_end > len(blob):
        raise ValueError(
            f"complzss stream is truncated: need {compressed_size} bytes, "
            f"have {len(blob) - HEADER_BYTES}"
        )
    compressed = blob[HEADER_BYTES:stream_end]
    trailer = blob[stream_end:]

    try:
        import lzss
    except ImportError as error:
        raise RuntimeError("pinned lzss decoder is not installed") from error

    output = lzss.decompress(compressed)
    if len(output) != raw_size:
        raise ValueError(
            f"complzss decoded size mismatch: header={raw_size}, decoded={len(output)}"
        )
    actual_adler = zlib.adler32(output) & 0xFFFFFFFF
    if actual_adler != expected_adler:
        raise ValueError(
            f"complzss Adler-32 mismatch: header={expected_adler:08x}, "
            f"decoded={actual_adler:08x}"
        )

    return output, {
        "format": "complzss-apple-legacy-lzss",
        "input_bytes": len(blob),
        "input_sha256": hashlib.sha256(blob).hexdigest(),
        "magic_hex": blob[:8].hex(),
        "decoder_package": "lzss",
        "decoder_version": _lzss_decoder_version(),
        "header": {
            "bytes": HEADER_BYTES,
            "format_version": format_version,
            "raw_bytes": raw_size,
            "compressed_bytes": compressed_size,
            "adler32_expected": f"{expected_adler:08x}",
            "adler32_actual": f"{actual_adler:08x}",
            "adler32_match": True,
        },
        "trailer_bytes": len(trailer),
        "trailer_sha256": hashlib.sha256(trailer).hexdigest(),
        "output_bytes": len(output),
        "output_sha256": hashlib.sha256(output).hexdigest(),
    }
