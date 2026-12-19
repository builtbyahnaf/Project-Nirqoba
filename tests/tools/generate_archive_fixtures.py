"""Generates deterministic ZIP/TAR fixtures with Python's zipfile/tarfile.

Run from the repository root:
    python tests/tools/generate_archive_fixtures.py
The generated files are committed under tests/integration/positive/ and
tests/integration/negative/ so the Nirqoba tests do not need Python at run time.
"""

from __future__ import annotations

import io
import pathlib
import struct
import tarfile
import zipfile
import zlib

ROOT = pathlib.Path(__file__).resolve().parents[2]
POSITIVE = ROOT / "tests" / "integration" / "positive" / "std_archive_external" / "fixtures"
NEGATIVE = ROOT / "tests" / "integration" / "negative" / "std_archive_negative" / "fixtures"


def zip_info(name: str, compress_type: int, *, mode: int = 0o100644, date_time=(2024, 1, 2, 3, 4, 6)) -> zipfile.ZipInfo:
    info = zipfile.ZipInfo(name, date_time=date_time)
    info.compress_type = compress_type
    info.create_system = 3
    info.external_attr = mode << 16
    return info


def write_zip(path: pathlib.Path, entries: list[tuple[zipfile.ZipInfo, bytes]]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(path, "w") as archive:
        for info, data in entries:
            archive.writestr(info, data)


class Unseekable(io.RawIOBase):
    def __init__(self) -> None:
        self.data = bytearray()

    def writable(self) -> bool:
        return True

    def write(self, b) -> int:
        self.data.extend(b)
        return len(b)


def build_positive_zip() -> None:
    entries = [
        (zip_info("dir/", zipfile.ZIP_STORED, mode=0o40755, date_time=(2024, 1, 2, 3, 4, 6)), b""),
        (zip_info("dir/hello.txt", zipfile.ZIP_DEFLATED, date_time=(2024, 1, 2, 3, 4, 6)),
         b"hello from python zip\n" * 20),
        (zip_info("stored.txt", zipfile.ZIP_STORED, date_time=(2023, 11, 14, 22, 13, 20)),
         b"stored payload 0123456789\n"),
        (zip_info("unicode/\u6d4b\u8bd5.txt", zipfile.ZIP_DEFLATED), "utf8 name content\n".encode()),
        (zip_info("empty.txt", zipfile.ZIP_STORED), b""),
    ]
    write_zip(POSITIVE / "python_basic.zip", entries)

    # A non-seekable target makes Python emit data-descriptor entries (flag 3)
    # with zero sizes/CRC in the local header and real values in the central
    # directory; the archive API must read the central directory values.
    sink = Unseekable()
    with zipfile.ZipFile(sink, "w", compression=zipfile.ZIP_DEFLATED) as archive:
        archive.writestr("descriptor.txt", b"descriptor payload " * 3)
    (POSITIVE / "python_descriptor.zip").write_bytes(bytes(sink.data))


def build_positive_tar() -> None:
    path = POSITIVE / "python_basic.tar"
    with tarfile.open(path, "w", format=tarfile.USTAR_FORMAT) as archive:
        directory = tarfile.TarInfo("dir")
        directory.type = tarfile.DIRTYPE
        directory.mode = 0o755
        directory.mtime = 1700000000
        archive.addfile(directory)

        for name, data, mtime in [
            ("dir/hello.txt", b"hello from python tar\n" * 20, 1700000000),
            ("readme.txt", b"read me first\n", 1600000000),
            ("long/" + "a" * 60 + "/" + "b" * 60 + ".txt", b"long path tar payload\n", 1650000000),
            ("notes/\u6d4b\u8bd5.txt", "tar utf8 name\n".encode(), 1700000000),
        ]:
            info = tarfile.TarInfo(name)
            info.size = len(data)
            info.mode = 0o644
            info.mtime = mtime
            archive.addfile(info, io.BytesIO(data))


def _single_stored_zip(name: str, data: bytes) -> bytes:
    buffer = io.BytesIO()
    with zipfile.ZipFile(buffer, "w") as archive:
        info = zip_info(name, zipfile.ZIP_STORED)
        archive.writestr(info, data)
    return buffer.getvalue()


def build_negative_zip() -> None:
    # Traversal, absolute, drive, UNC, backslash traversal, reserved device.
    for filename, bad_name in [
        ("zip_traversal.zip", "../evil.txt"),
        ("zip_absolute.zip", "/abs.txt"),
        ("zip_drive.zip", "C:/drive.txt"),
        ("zip_unc.zip", "\\\\server\\share\\unc.txt"),
        ("zip_backslash_traversal.zip", "..\\evil.txt"),
        ("zip_reserved.zip", "docs/CON.txt"),
    ]:
        write_zip(NEGATIVE / filename, [
            (zip_info("good.txt", zipfile.ZIP_STORED), b"good file\n"),
            (zip_info(bad_name, zipfile.ZIP_STORED), b"bad file\n"),
        ])

    # Symlink entry: unix S_IFLNK mode in external attributes.
    write_zip(NEGATIVE / "zip_symlink.zip", [
        (zip_info("good.txt", zipfile.ZIP_STORED), b"good file\n"),
        (zip_info("link", zipfile.ZIP_STORED, mode=0o120777), b"target.txt"),
    ])

    # Case-folded duplicate destination names (Windows collision).
    write_zip(NEGATIVE / "zip_duplicate_case.zip", [
        (zip_info("Readme.txt", zipfile.ZIP_STORED), b"one\n"),
        (zip_info("readme.txt", zipfile.ZIP_STORED), b"two\n"),
    ])

    # File/directory prefix conflict: a file `block` and child `block/child.txt`.
    write_zip(NEGATIVE / "zip_prefix_conflict.zip", [
        (zip_info("block", zipfile.ZIP_STORED), b"file\n"),
        (zip_info("block/child.txt", zipfile.ZIP_STORED), b"child\n"),
    ])

    # First entry is valid, second has a corrupted payload byte so preflight
    # CRC verification fails and no output (not even good.txt) may remain.
    bad_crc = bytearray(_single_stored_zip("bad.txt", b"bad content payload\n"))
    marker = bad_crc.find(b"bad content payload")
    assert marker >= 0
    bad_crc[marker] ^= 0x20
    buffer = io.BytesIO()
    with zipfile.ZipFile(buffer, "w") as archive:
        archive.writestr(zip_info("good.txt", zipfile.ZIP_STORED), b"good file\n")
    good_only = buffer.getvalue()
    # Build combined archive using zipfile then patch the bad entry data.
    combined_path = NEGATIVE / "zip_bad_crc.zip"
    write_zip(combined_path, [
        (zip_info("good.txt", zipfile.ZIP_STORED), b"good file\n"),
        (zip_info("bad.txt", zipfile.ZIP_STORED), b"bad content payload\n"),
    ])
    combined = bytearray(combined_path.read_bytes())
    # Locate the bad payload inside the local entry data (last occurrence is
    # not in headers); replace first byte with a different value.
    pos = combined.find(b"bad content payload")
    assert pos >= 0
    combined[pos] ^= 0x20
    combined_path.write_bytes(bytes(combined))

    # Unsupported compression method (bzip2).
    write_zip(NEGATIVE / "zip_unsupported_method.zip", [
        (zip_info("data.txt", zipfile.ZIP_BZIP2), b"bzip2 payload\n" * 10),
    ])

    # Encrypted flag bit set in local and central headers of a stored entry.
    encrypted = bytearray(_single_stored_zip("secret.txt", b"secret payload\n"))
    encrypted[6] |= 1  # local general purpose flag bit 0
    eocd = encrypted.rfind(b"PK\x05\x06")
    cd_offset = struct.unpack_from("<I", encrypted, eocd + 16)[0]
    encrypted[cd_offset + 8] |= 1  # central general purpose flag bit 0
    (NEGATIVE / "zip_encrypted.zip").write_bytes(bytes(encrypted))

    # Truncated archive (cut in the middle of the central directory / data).
    basic = _single_stored_zip("data.txt", b"truncated payload " * 20)
    (NEGATIVE / "zip_truncated.zip").write_bytes(basic[: len(basic) // 2])

    # Local header name differs from the central directory name.
    mismatch = bytearray(_single_stored_zip("alpha.txt", b"local header mismatch\n"))
    # Local name starts at offset 30; change its first byte.
    mismatch[30] = ord("b")
    (NEGATIVE / "zip_local_name_mismatch.zip").write_bytes(bytes(mismatch))

    # Deflate bomb: highly compressible zeros with a high expansion ratio.
    bomb_data = b"\x00" * 300000
    buffer = io.BytesIO()
    with zipfile.ZipFile(buffer, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        archive.writestr("bomb.bin", bomb_data)
    (NEGATIVE / "zip_bomb.zip").write_bytes(buffer.getvalue())


def build_negative_tar() -> None:
    def make_tar(entries: list[tuple[tarfile.TarInfo, bytes | None]]) -> bytes:
        buffer = io.BytesIO()
        with tarfile.open(fileobj=buffer, mode="w", format=tarfile.USTAR_FORMAT) as archive:
            for info, data in entries:
                if data is not None:
                    info.size = len(data)
                    archive.addfile(info, io.BytesIO(data))
                else:
                    archive.addfile(info)
        return buffer.getvalue()

    def file_info(name: str, *, mtime: int = 1700000000) -> tarfile.TarInfo:
        info = tarfile.TarInfo(name)
        info.mode = 0o644
        info.mtime = mtime
        return info

    traversal = make_tar([
        (file_info("good.txt"), b"good tar file\n"),
        (file_info("../evil.txt"), b"bad tar file\n"),
    ])
    (NEGATIVE / "tar_traversal.tar").write_bytes(traversal)

    symlink = tarfile.TarInfo("link")
    symlink.type = tarfile.SYMTYPE
    symlink.linkname = "good.txt"
    (NEGATIVE / "tar_symlink.tar").write_bytes(make_tar([
        (file_info("good.txt"), b"good tar file\n"),
        (symlink, None),
    ]))

    hardlink = tarfile.TarInfo("hard")
    hardlink.type = tarfile.LNKTYPE
    hardlink.linkname = "good.txt"
    (NEGATIVE / "tar_hardlink.tar").write_bytes(make_tar([
        (file_info("good.txt"), b"good tar file\n"),
        (hardlink, None),
    ]))

    basic = make_tar([(file_info("data.txt"), b"truncated tar payload " * 40)])
    (NEGATIVE / "tar_truncated.tar").write_bytes(basic[:512 + 100])

    corrupted = bytearray(make_tar([(file_info("alpha.txt"), b"header checksum test\n")]))
    corrupted[0] = ord("b")  # name changes without updating the header checksum
    (NEGATIVE / "tar_bad_checksum.tar").write_bytes(bytes(corrupted))


def main() -> None:
    POSITIVE.mkdir(parents=True, exist_ok=True)
    NEGATIVE.mkdir(parents=True, exist_ok=True)
    build_positive_zip()
    build_positive_tar()
    build_negative_zip()
    build_negative_tar()
    print("generated archive fixtures in", POSITIVE.parent, "and", NEGATIVE.parent)


if __name__ == "__main__":
    main()
