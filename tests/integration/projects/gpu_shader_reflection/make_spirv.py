"""Generates deterministic SPIR-V fixtures for the 1.129 shader reflection test.

Handcrafted SPIR-V 1.5 modules: compute workgroup LocalSize, specialization
constants, and vertex/fragment interface pairs. No external compiler is used.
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
OP_TYPE_FLOAT = 22
OP_TYPE_VECTOR = 23
OP_TYPE_POINTER = 32
OP_TYPE_FUNCTION = 33
OP_CONSTANT = 43
OP_SPEC_CONSTANT_TRUE = 48
OP_SPEC_CONSTANT_FALSE = 49
OP_SPEC_CONSTANT = 50
OP_FUNCTION = 54
OP_FUNCTION_END = 56
OP_VARIABLE = 59
OP_LABEL = 248
OP_RETURN = 253
OP_DECORATE = 71

DECO_SPEC_ID = 1
DECO_BUILTIN = 11
DECO_LOCATION = 30

STORAGE_INPUT = 1
STORAGE_OUTPUT = 3
MODE_LOCAL_SIZE = 17


def inst(op, *operands):
    return [((1 + len(operands)) << 16) | op, *[int(o) & 0xFFFFFFFF for o in operands]]


def string_words(text):
    raw = text.encode("utf-8") + b"\x00"
    while len(raw) % 4 != 0:
        raw += b"\x00"
    return [struct.unpack("<I", raw[i:i + 4])[0] for i in range(0, len(raw), 4)]


class Builder:
    def __init__(self):
        self.next_id = 1
        self.entry_points = []
        self.modes = []
        self.annotations = []
        self.types = []
        self.globals = []
        self.functions = []

    def new_id(self):
        value = self.next_id
        self.next_id += 1
        return value

    def add_type(self, op, *operands):
        result = self.new_id()
        self.types.append(inst(op, result, *operands))
        return result

    def add_const(self, type_id, value):
        result = self.new_id()
        self.types.append(inst(OP_CONSTANT, type_id, result, value))
        return result

    def decorate(self, target, decoration, *values):
        self.annotations.append(inst(OP_DECORATE, target, decoration, *values))

    def entry_point(self, model, fn_id, name, interfaces):
        self.entry_points.append(inst(OP_ENTRY_POINT, model, fn_id, *string_words(name), *interfaces))

    def execution_mode(self, fn_id, mode, *operands):
        self.modes.append(inst(OP_EXECUTION_MODE, fn_id, mode, *operands))

    def add_variable(self, ptr_type, storage_class):
        result = self.new_id()
        self.globals.append(inst(OP_VARIABLE, ptr_type, result, storage_class))
        return result

    def function(self, fn_id, return_type, fn_type):
        label = self.new_id()
        words = []
        words += inst(OP_FUNCTION, return_type, fn_id, 0, fn_type)
        words += inst(OP_LABEL, label)
        words += inst(OP_RETURN)
        words += inst(OP_FUNCTION_END)
        self.functions.append(words)

    def finish(self):
        body = []
        body += inst(OP_CAPABILITY, 1)
        body += inst(OP_MEMORY_MODEL, 0, 1)
        for e in self.entry_points:
            body += e
        for m in self.modes:
            body += m
        for a in self.annotations:
            body += a
        for t in self.types:
            body += t
        for g in self.globals:
            body += g
        for f in self.functions:
            body += f
        return [MAGIC, 0x00010500, 0, self.next_id, 0] + body


def write_spv(name, words):
    OUT.mkdir(parents=True, exist_ok=True)
    raw = b"".join(struct.pack("<I", w) for w in words)
    (OUT / name).write_bytes(raw)


def compute_module(
    local_size=None,
    spec_constants=(),
    duplicate_spec_id=None,
    with_spec_id_decoration=True,
    storage_binding=True,
):
    b = Builder()
    b.add_type(OP_TYPE_VOID)
    u32 = b.add_type(OP_TYPE_INT, 32, 0)
    fn_type = b.add_type(OP_TYPE_FUNCTION, 1)  # void()
    # spec_constants: list of (kind, default, spec_id or None)
    # kind: "u32" | "true" | "false"
    for kind, default, spec_id in spec_constants:
        rid = b.new_id()
        if kind == "true":
            b.types.append(inst(OP_SPEC_CONSTANT_TRUE, u32, rid))
        elif kind == "false":
            b.types.append(inst(OP_SPEC_CONSTANT_FALSE, u32, rid))
        else:
            b.types.append(inst(OP_SPEC_CONSTANT, u32, rid, default))
        if spec_id is not None and with_spec_id_decoration:
            b.decorate(rid, DECO_SPEC_ID, spec_id)
    if duplicate_spec_id is not None:
        rid = b.new_id()
        b.types.append(inst(OP_SPEC_CONSTANT, u32, rid, 3))
        b.decorate(rid, DECO_SPEC_ID, duplicate_spec_id)
        rid2 = b.new_id()
        b.types.append(inst(OP_SPEC_CONSTANT, u32, rid2, 4))
        b.decorate(rid2, DECO_SPEC_ID, duplicate_spec_id)
    interfaces = []
    if storage_binding:
        ptr_ssbo = b.add_type(OP_TYPE_POINTER, 12, u32)
        ssbo = b.add_variable(ptr_ssbo, 12)
        b.decorate(ssbo, 34, 0)  # DescriptorSet
        b.decorate(ssbo, 33, 0)  # Binding
        interfaces.append(ssbo)
    fn_id = b.new_id()
    b.entry_point(5, fn_id, "main", interfaces)
    if local_size is not None:
        b.execution_mode(fn_id, MODE_LOCAL_SIZE, *local_size)
    b.function(fn_id, 1, fn_type)
    return b.finish()


def vertex_module(outputs):
    """outputs: list of (location, components[, builtin]). Components 4 -> vec4."""
    b = Builder()
    b.add_type(OP_TYPE_VOID)
    f32 = b.add_type(OP_TYPE_FLOAT, 32)
    fn_type = b.add_type(OP_TYPE_FUNCTION, 1)
    interfaces = []
    for item in outputs:
        location = item[0]
        components = item[1]
        builtin = item[2] if len(item) > 2 else None
        vec_ty = b.add_type(OP_TYPE_VECTOR, f32, components)
        ptr_ty = b.add_type(OP_TYPE_POINTER, STORAGE_OUTPUT, vec_ty)
        var = b.add_variable(ptr_ty, STORAGE_OUTPUT)
        if builtin is not None:
            b.decorate(var, DECO_BUILTIN, builtin)
        else:
            b.decorate(var, DECO_LOCATION, location)
        interfaces.append(var)
    fn_id = b.new_id()
    b.entry_point(0, fn_id, "main", interfaces)
    b.function(fn_id, 1, fn_type)
    return b.finish()


def fragment_module(inputs):
    b = Builder()
    b.add_type(OP_TYPE_VOID)
    f32 = b.add_type(OP_TYPE_FLOAT, 32)
    fn_type = b.add_type(OP_TYPE_FUNCTION, 1)
    interfaces = []
    for location, components in inputs:
        vec_ty = b.add_type(OP_TYPE_VECTOR, f32, components)
        ptr_ty = b.add_type(OP_TYPE_POINTER, STORAGE_INPUT, vec_ty)
        var = b.add_variable(ptr_ty, STORAGE_INPUT)
        b.decorate(var, DECO_LOCATION, location)
        interfaces.append(var)
    fn_id = b.new_id()
    b.entry_point(4, fn_id, "main", interfaces)
    b.function(fn_id, 1, fn_type)
    return b.finish()


def main():
    # Main compute module: LocalSize 8x4x1 with three spec constants (two with
    # SpecId, one without) and one storage buffer binding.
    write_spv(
        "compute_ls.spv",
        compute_module(
            local_size=(8, 4, 1),
            spec_constants=[
                ("u32", 16, 0),
                ("true", 1, 1),
                ("false", 0, 2),
                ("u32", 99, None),
            ],
        ),
    )
    # Same module without LocalSize.
    write_spv(
        "compute_no_ls.spv",
        compute_module(local_size=None, spec_constants=[("u32", 7, 3)]),
    )
    # LocalSize that exceeds the 128-workgroup-invocation minimum limit.
    write_spv(
        "compute_ls_overflow.spv",
        compute_module(local_size=(256, 1, 1)),
    )
    # Duplicate SpecId 5.
    write_spv(
        "compute_dup_spec.spv",
        compute_module(local_size=(1, 1, 1), duplicate_spec_id=5),
    )
    # Vertex outputs: location 0 vec4, location 1 vec2, builtin Position.
    write_spv(
        "vs_io.spv",
        vertex_module([(0, 4), (1, 2), (0, 4, 0)]),
    )
    write_spv("fs_io_ok.spv", fragment_module([(0, 4), (1, 2)]))
    write_spv("fs_missing.spv", fragment_module([(0, 4)]))
    write_spv("fs_mismatch.spv", fragment_module([(0, 2), (1, 2)]))
    write_spv("fs_extra.spv", fragment_module([(0, 4), (1, 2), (5, 4)]))
    print("gpu_shader_reflection fixtures generated")


if __name__ == "__main__":
    main()
