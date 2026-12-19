"""Independent Python validation of archives created by Nirqoba's archive module."""

from __future__ import annotations

import pathlib
import sys
import tarfile
import zipfile


HELLO = ("hello from nirqoba archive\n" * 20).encode()
BINARY = bytes((index * 37 + 11) % 256 for index in range(512))
UNICODE_TEXT = b"unicode name content\n"
LONG_PATH = ("a" * 50) + "/" + ("b" * 60) + ".txt"
LONG_TEXT = b"long path content\n"


def fail(message: str) -> None:
    print(f"interop verification failed: {message}", file=sys.stderr)
    raise SystemExit(1)


def verify_zip(path: pathlib.Path) -> None:
    with zipfile.ZipFile(path) as archive:
        bad = archive.testzip()
        if bad is not None:
            fail(f"ZIP CRC failure in {bad}")
        names = archive.namelist()
        expected = [
            "docs/",
            "docs/hello.txt",
            "raw/binary.bin",
            "notes/测试.txt",
            LONG_PATH,
        ]
        if names != expected:
            fail(f"ZIP names mismatch: {names!r} != {expected!r}")
        infos = {info.filename: info for info in archive.infolist()}
        if infos["docs/"].is_dir() is not True:
            fail("ZIP docs/ is not a directory entry")
        if archive.read("docs/hello.txt") != HELLO:
            fail("ZIP docs/hello.txt content mismatch")
        if archive.read("raw/binary.bin") != BINARY:
            fail("ZIP raw/binary.bin content mismatch")
        if archive.read("notes/测试.txt") != UNICODE_TEXT:
            fail("ZIP unicode content mismatch")
        if archive.read(LONG_PATH) != LONG_TEXT:
            fail("ZIP long path content mismatch")
        if infos["docs/hello.txt"].date_time != (2023, 11, 14, 22, 13, 20):
            fail(f"ZIP DOS timestamp mismatch: {infos['docs/hello.txt'].date_time!r}")
        if infos["docs/hello.txt"].compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
            fail("ZIP compression method mismatch")


def verify_tar(path: pathlib.Path) -> None:
    with tarfile.open(path, "r:") as archive:
        members = archive.getmembers()
        names = [member.name for member in members]
        expected = [
            "docs",
            "docs/hello.txt",
            "raw/binary.bin",
            "notes/测试.txt",
            LONG_PATH,
        ]
        if names != expected:
            fail(f"TAR names mismatch: {names!r} != {expected!r}")
        by_name = {member.name: member for member in members}
        if by_name["docs"].isdir() is not True:
            fail("TAR docs is not a directory")
        if by_name["docs"].mtime != 1700000000:
            fail(f"TAR directory mtime mismatch: {by_name['docs'].mtime}")
        expected_contents = {
            "docs/hello.txt": HELLO,
            "raw/binary.bin": BINARY,
            "notes/测试.txt": UNICODE_TEXT,
            LONG_PATH: LONG_TEXT,
        }
        for name, content in expected_contents.items():
            info = archive.extractfile(name)
            if info is None or info.read() != content:
                fail(f"TAR content mismatch for {name}")
        if by_name["docs/hello.txt"].mtime != 1700000000:
            fail(f"TAR file mtime mismatch: {by_name['docs/hello.txt'].mtime}")


def main() -> int:
    if len(sys.argv) != 3:
        fail("usage: verify_interop.py <archive.zip> <archive.tar>")
    verify_zip(pathlib.Path(sys.argv[1]))
    verify_tar(pathlib.Path(sys.argv[2]))
    print("python_interop_ok")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
