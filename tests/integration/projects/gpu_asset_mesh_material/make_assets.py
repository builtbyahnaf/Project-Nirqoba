"""Generates the small BMP used by the mesh/material asset fixture."""
import struct
from pathlib import Path


def bmp24(width, height, pixels):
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
    header = struct.pack("<2sIHHI", b"BM", file_size, 0, 0, 54)
    info = struct.pack(
        "<IIIHHIIIIII", 40, width, height, 1, 24, 0, len(pixel_bytes), 2835, 2835, 0, 0
    )
    return header + info + bytes(pixel_bytes)


def main():
    assets = Path(__file__).resolve().parent / "assets"
    assets.mkdir(exist_ok=True)
    pixels = [
        [(255, 0, 0), (0, 255, 0)],
        [(0, 0, 255), (255, 255, 0)],
    ]
    (assets / "checker.bmp").write_bytes(bmp24(2, 2, pixels))


if __name__ == "__main__":
    main()
