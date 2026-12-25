"""Generates SPIR-V artifacts for the shader hot reload fixture."""
import struct
from pathlib import Path

MAGIC = 0x07230203
OUT = Path(__file__).resolve().parent / "assets" / "spv"

OP_ENTRY_POINT = 15
OP_CAPABILITY = 17
OP_MEMORY_MODEL = 14
OP_TYPE_VOID = 19
OP_TYPE_INT = 21
OP_TYPE_FUNCTION = 33
OP_CONSTANT = 43
OP_SPEC_CONSTANT = 50
OP_FUNCTION = 54
OP_FUNCTION_END = 56
OP_LABEL = 248
OP_RETURN = 253
OP_DECORATE = 71


def inst(op, *operands):
    return [((1 + len(operands)) << 16) | op, *[int(o) & 0xFFFFFFFF for o in operands]]


def string_words(text):
    raw = text.encode("utf-8") + b"\x00"
    while len(raw) % 4 != 0:
        raw += b"\x00"
    return [struct.unpack("<I", raw[i:i + 4])[0] for i in range(0, len(raw), 4)]


def module(spec_default):
    words = [MAGIC, 0x00010500, 0, 9, 0]
    words += inst(OP_CAPABILITY, 1)
    words += inst(OP_MEMORY_MODEL, 0, 1)
    words += inst(OP_ENTRY_POINT, 5, 7, *string_words("main"))
    words += inst(OP_TYPE_VOID, 1)
    words += inst(OP_TYPE_INT, 2, 32, 0)  # id 2: u32
    words += inst(OP_TYPE_FUNCTION, 3, 1)  # id 3: void()
    words += inst(OP_CONSTANT, 2, 4, 1)
    words += inst(OP_SPEC_CONSTANT, 2, 5, spec_default)
    words += inst(OP_DECORATE, 5, 1, 0)  # SpecId 0
    words += inst(OP_FUNCTION, 1, 7, 0, 3)
    words += inst(OP_LABEL, 8)
    words += inst(OP_RETURN)
    words += inst(OP_FUNCTION_END)
    return words


def raw(words):
    return b"".join(struct.pack("<I", w) for w in words)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    a = raw(module(16))
    b = raw(module(32))
    (OUT / "a.spv").write_bytes(a)
    (OUT / "b.spv").write_bytes(b)
    (OUT / "target.spv").write_bytes(a)
    print("hot reload fixtures generated")


if __name__ == "__main__":
    main()
