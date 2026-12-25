"""Generates deterministic SPIR-V fixtures for the material system CPU test.

Handcrafted SPIR-V 1.5 graphics modules with reflected descriptor bindings and
vertex/fragment interface pairs. No external compiler is used.
"""
import struct
from pathlib import Path

MAGIC = 0x07230203
OUT = Path(__file__).resolve().parent / "assets" / "spv"

OP_MEMORY_MODEL = 14
OP_ENTRY_POINT = 15
OP_CAPABILITY = 17
OP_TYPE_VOID = 19
OP_TYPE_INT = 21
OP_TYPE_FLOAT = 22
OP_TYPE_VECTOR = 23
OP_TYPE_SAMPLED_IMAGE = 27
OP_TYPE_STRUCT = 30
OP_TYPE_POINTER = 32
OP_TYPE_FUNCTION = 33
OP_FUNCTION = 54
OP_FUNCTION_END = 56
OP_VARIABLE = 59
OP_DECORATE = 71
OP_LABEL = 248
OP_RETURN = 253

DECO_BUILTIN = 11
DECO_LOCATION = 30
DECO_BINDING = 33
DECO_DESCRIPTOR_SET = 34

STORAGE_UNIFORM_CONSTANT = 0
STORAGE_UNIFORM = 2
STORAGE_STORAGE_BUFFER = 12
STORAGE_OUTPUT = 3
STORAGE_INPUT = 1

# Binding kinds understood by the fixture builder.
BINDING_UNIFORM = "uniform"
BINDING_STORAGE = "storage"
BINDING_SAMPLED = "sampled"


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

    def decorate(self, target, decoration, *values):
        self.annotations.append(inst(OP_DECORATE, target, decoration, *values))

    def entry_point(self, model, fn_id, name, interfaces):
        self.entry_points.append(inst(OP_ENTRY_POINT, model, fn_id, *string_words(name), *interfaces))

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


def graphics_module(stage, io_items, bindings):
    """Builds a graphics module.

    io_items: list of (location, components[, builtin]) for outputs on the
    vertex stage and inputs on the fragment stage.
    bindings: list of (set, binding, kind).
    """
    b = Builder()
    b.add_type(OP_TYPE_VOID)
    f32 = b.add_type(OP_TYPE_FLOAT, 32)
    u32 = b.add_type(OP_TYPE_INT, 32, 0)
    fn_type = b.add_type(OP_TYPE_FUNCTION, 1)
    interfaces = []
    for item in io_items:
        location = item[0]
        components = item[1]
        builtin = item[2] if len(item) > 2 else None
        vec_ty = b.add_type(OP_TYPE_VECTOR, f32, components)
        storage = STORAGE_OUTPUT if stage == 0 else STORAGE_INPUT
        ptr_ty = b.add_type(OP_TYPE_POINTER, storage, vec_ty)
        var = b.add_variable(ptr_ty, storage)
        if builtin is not None:
            b.decorate(var, DECO_BUILTIN, builtin)
        else:
            b.decorate(var, DECO_LOCATION, location)
        interfaces.append(var)
    for set_index, binding, kind in bindings:
        if kind == BINDING_UNIFORM:
            buffer_ty = b.add_type(OP_TYPE_STRUCT, u32)
            ptr_ty = b.add_type(OP_TYPE_POINTER, STORAGE_UNIFORM, buffer_ty)
            var = b.add_variable(ptr_ty, STORAGE_UNIFORM)
        elif kind == BINDING_STORAGE:
            buffer_ty = b.add_type(OP_TYPE_STRUCT, u32)
            ptr_ty = b.add_type(OP_TYPE_POINTER, STORAGE_STORAGE_BUFFER, buffer_ty)
            var = b.add_variable(ptr_ty, STORAGE_STORAGE_BUFFER)
        elif kind == BINDING_SAMPLED:
            # The reflection parser classifies a pointer to OpTypeSampledImage
            # in storage class 0 as a combined image sampler.
            sampled_ty = b.add_type(OP_TYPE_SAMPLED_IMAGE, u32)
            ptr_ty = b.add_type(OP_TYPE_POINTER, STORAGE_UNIFORM_CONSTANT, sampled_ty)
            var = b.add_variable(ptr_ty, STORAGE_UNIFORM_CONSTANT)
        else:
            raise ValueError(f"unknown binding kind {kind}")
        b.decorate(var, DECO_DESCRIPTOR_SET, set_index)
        b.decorate(var, DECO_BINDING, binding)
        interfaces.append(var)
    fn_id = b.new_id()
    b.entry_point(stage, fn_id, "main", interfaces)
    b.function(fn_id, 1, fn_type)
    return b.finish()


def main():
    # Main pair: matching location-0 vec4 interface. Vertex declares a uniform
    # buffer at binding 0; fragment declares the same uniform plus a combined
    # image sampler at binding 1.
    write_spv(
        "vs_pair.spv",
        graphics_module(0, [(0, 4), (0, 4, 0)], [(0, 0, BINDING_UNIFORM)]),
    )
    write_spv(
        "fs_pair.spv",
        graphics_module(
            4,
            [(0, 4)],
            [(0, 0, BINDING_UNIFORM), (0, 1, BINDING_SAMPLED)],
        ),
    )
    # Fragment only declares the uniform; the layout may carry extra bindings.
    write_spv(
        "fs_uniform_only.spv",
        graphics_module(4, [(0, 4)], [(0, 0, BINDING_UNIFORM)]),
    )
    # Interface failures: missing location-0 input and a component mismatch.
    write_spv(
        "fs_missing.spv",
        graphics_module(
            4,
            [(1, 4)],
            [(0, 0, BINDING_UNIFORM), (0, 1, BINDING_SAMPLED)],
        ),
    )
    write_spv(
        "fs_mismatch.spv",
        graphics_module(
            4,
            [(0, 2)],
            [(0, 0, BINDING_UNIFORM), (0, 1, BINDING_SAMPLED)],
        ),
    )
    # Binding failures: a reflected binding missing from the layout, a wrong
    # descriptor kind, and a non-zero descriptor set.
    write_spv(
        "fs_bad_binding.spv",
        graphics_module(
            4,
            [(0, 4)],
            [(0, 5, BINDING_UNIFORM), (0, 1, BINDING_SAMPLED)],
        ),
    )
    write_spv(
        "vs_bad_kind.spv",
        graphics_module(0, [(0, 4), (0, 4, 0)], [(0, 0, BINDING_STORAGE)]),
    )
    write_spv(
        "vs_set_one.spv",
        graphics_module(0, [(0, 4), (0, 4, 0)], [(1, 0, BINDING_UNIFORM)]),
    )
    print("gpu_material_basics fixtures generated")


if __name__ == "__main__":
    main()
