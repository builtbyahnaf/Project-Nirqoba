"""Generates a deterministic SPIR-V compute module for the 1.129 pipeline test.

The module declares LocalSize 8x4x1, two specialization constants (SpecId 0
u32 default 16 and SpecId 1 bool default true) and one storage buffer.
"""
import struct
from pathlib import Path

MAGIC = 0x07230203
OUT = Path(__file__).resolve().parent / "assets" / "spv"

OP_ENTRY_POINT = 15
OP_EXECUTION_MODE = 16
OP_CAPABILITY = 17
OP_MEMORY_MODEL = 14
OP_TYPE_VOID = 19
OP_TYPE_INT = 21
OP_TYPE_POINTER = 32
OP_TYPE_FUNCTION = 33
OP_SPEC_CONSTANT_TRUE = 48
OP_SPEC_CONSTANT = 50
OP_FUNCTION = 54
OP_FUNCTION_END = 56
OP_VARIABLE = 59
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


def compute_module():
    words = [MAGIC, 0x00010500, 0, 20, 0]
    words += inst(OP_CAPABILITY, 1)
    words += inst(OP_MEMORY_MODEL, 0, 1)
    words += inst(OP_TYPE_VOID, 1)
    words += inst(OP_TYPE_INT, 2, 32, 0)
    words += inst(OP_TYPE_POINTER, 3, 12, 2)
    words += inst(OP_VARIABLE, 3, 4, 12)
    words += inst(OP_DECORATE, 4, 34, 0)
    words += inst(OP_DECORATE, 4, 33, 0)
    words += inst(OP_TYPE_FUNCTION, 5, 1)
    words += inst(OP_SPEC_CONSTANT, 2, 6, 16)
    words += inst(OP_DECORATE, 6, 1, 0)
    words += inst(OP_SPEC_CONSTANT_TRUE, 2, 7)
    words += inst(OP_DECORATE, 7, 1, 1)
    words += inst(OP_ENTRY_POINT, 5, 8, *string_words("main"), 4)
    words += inst(OP_EXECUTION_MODE, 8, 17, 8, 4, 1)
    words += inst(OP_FUNCTION, 1, 8, 0, 5)
    words += inst(OP_LABEL, 9)
    words += inst(OP_RETURN)
    words += inst(OP_FUNCTION_END)
    return words


def raw(words):
    return b"".join(struct.pack("<I", w) for w in words)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "compute.spv").write_bytes(raw(compute_module()))
    print("gpu_pipeline_compute fixture generated")


if __name__ == "__main__":
    main()
