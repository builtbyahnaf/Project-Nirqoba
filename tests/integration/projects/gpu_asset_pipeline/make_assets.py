"""Generates deterministic BMP fixtures for the asset pipeline test.

Kept intentionally small and dependency-free so the fixture does not rely on
checked-in binary blobs.
"""
import struct
from pathlib import Path


def bmp24(width, height, pixels):
    """pixels: list of (r, g, b) rows from top to bottom."""
    row_size = (width * 3 + 3) & ~3
    pixel_bytes = bytearray()
    for y in range(height - 1, -1, -1):
        row = bytearray()
        for x in range(width):
            r, g, b = pixels[y][x]
            row.extend((b, g, r))
        row.extend(b"\x00" * (row_size - len(row)))
        pixel_bytes.extend(row)
    file_size = 54 + len(pixel_bytes)
    header = struct.pack(
        "<2sIHHI",
        b"BM",
        file_size,
        0,
        0,
        54,
    )
    info = struct.pack(
        "<IIIHHIIIIII",
        40,
        width,
        height,
        1,
        24,
        0,
        len(pixel_bytes),
        2835,
        2835,
        0,
        0,
    )
    return header + info + bytes(pixel_bytes)


def main():
    assets = Path(__file__).resolve().parent / "assets"
    assets.mkdir(exist_ok=True)

    # 2x2: distinct colors per corner so decoded orientation is meaningful.
    pixels_2x2 = [
        [(255, 0, 0), (0, 255, 0)],
        [(0, 0, 255), (255, 255, 0)],
    ]
    (assets / "checker.bmp").write_bytes(bmp24(2, 2, pixels_2x2))
    # Same content under another path: duplicate-content detection.
    (assets / "checker_copy.bmp").write_bytes(bmp24(2, 2, pixels_2x2))
    # Same dimensions, different content: key conflict detection.
    pixels_alt = [
        [(1, 2, 3), (4, 5, 6)],
        [(7, 8, 9), (10, 11, 12)],
    ]
    (assets / "checker_alt.bmp").write_bytes(bmp24(2, 2, pixels_alt))
    # 3x2 image to check dimensions and pitch.
    pixels_3x2 = [
        [(10, 20, 30), (40, 50, 60), (70, 80, 90)],
        [(100, 110, 120), (130, 140, 150), (160, 170, 180)],
    ]
    (assets / "wide.bmp").write_bytes(bmp24(3, 2, pixels_3x2))
    # Corrupt header but plausible size.
    (assets / "corrupt.bmp").write_bytes(b"BM" + b"\xff" * 30)
    # Truncated payload.
    (assets / "truncated.bmp").write_bytes(b"BM" + b"\x00" * 6)


if __name__ == "__main__":
    main()
