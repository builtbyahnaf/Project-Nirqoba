"""Generates deterministic SPIR-V fixtures for the GPU shader tooling tests.

The binaries are handcrafted SPIR-V 1.5 modules assembled directly from
instruction words; no GLSL compiler is required or invoked. They exercise the
Nirqoba parser/reflection logic rather than any particular vendor compiler.
"""
import struct
from pathlib import Path

MAGIC = 0x07230203

OP_ENTRY_POINT = 15
OP_CAPABILITY = 17
OP_MEMORY_MODEL = 14
OP_TYPE_VOID = 19
OP_TYPE_INT = 21
OP_TYPE_FLOAT = 22
OP_TYPE_VECTOR = 23
OP_TYPE_IMAGE = 25
OP_TYPE_SAMPLER = 26
OP_TYPE_SAMPLED_IMAGE = 27
OP_TYPE_ARRAY = 28
OP_TYPE_STRUCT = 30
OP_TYPE_POINTER = 32
OP_TYPE_FUNCTION = 33
OP_CONSTANT = 43
OP_FUNCTION = 54
OP_FUNCTION_END = 56
OP_VARIABLE = 59
OP_LABEL = 248
OP_RETURN = 253
OP_DECORATE = 71
OP_MEMBER_DECORATE = 72


def inst(op, *operands):
    return [((1 + len(operands)) << 16) | op, *[int(o) & 0xFFFFFFFF for o in operands]]


def string_words(text):
    raw = text.encode("utf-8") + b"\x00"
    while len(raw) % 4 != 0:
        raw += b"\x00"
    words = []
    for i in range(0, len(raw), 4):
        words.append(struct.unpack("<I", raw[i:i + 4])[0])
    return words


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

    def add_const(self, type_id, value):
        result = self.new_id()
        self.types.append(inst(OP_CONSTANT, type_id, result, value))
        return result

    def decorate(self, target, decoration, *values):
        self.annotations.append(inst(OP_DECORATE, target, decoration, *values))

    def member_decorate(self, struct_id, member, decoration, *values):
        self.annotations.append(inst(OP_MEMBER_DECORATE, struct_id, member, decoration, *values))

    def add_variable(self, ptr_type, storage_class):
        result = self.new_id()
        self.globals.append(inst(OP_VARIABLE, ptr_type, result, storage_class))
        return result

    def entry_point(self, model, fn_id, name, interfaces):
        self.entry_points.append(inst(OP_ENTRY_POINT, model, fn_id, *string_words(name), *interfaces))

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
        body += inst(OP_CAPABILITY, 1)  # Shader
        body += inst(OP_MEMORY_MODEL, 0, 1)  # Logical, GLSL450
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
        header = [MAGIC, 0x00010500, 0, self.next_id, 0]
        return header + body


def build_vertex_module(
    array_length_operand=None,
    bind_uniform=True,
    duplicate_binding_on_storage=False,
    add_second_push=False,
    bad_uniform_constant_type=False,
):
    b = Builder()
    void_t = b.add_type(OP_TYPE_VOID)
    f32 = b.add_type(OP_TYPE_FLOAT, 32)
    u32 = b.add_type(OP_TYPE_INT, 32, 0)
    vec3 = b.add_type(OP_TYPE_VECTOR, f32, 3)
    vec4 = b.add_type(OP_TYPE_VECTOR, f32, 4)
    img = b.add_type(OP_TYPE_IMAGE, f32, 1, 0, 0, 0, 1, 0)
    sampler = b.add_type(OP_TYPE_SAMPLER)
    sampled = b.add_type(OP_TYPE_SAMPLED_IMAGE, img)
    const_two = b.add_const(u32, 2)
    if array_length_operand is None:
        array_len = const_two
    else:
        array_len = array_length_operand
    sampled_array = b.add_type(OP_TYPE_ARRAY, sampled, array_len)
    storage_img = b.add_type(OP_TYPE_IMAGE, f32, 1, 0, 0, 0, 2, 1)

    ubo_struct = b.add_type(OP_TYPE_STRUCT, vec4)
    b.decorate(ubo_struct, 2)  # Block
    b.member_decorate(ubo_struct, 0, 35, 0)  # Offset 0
    storage_struct = b.add_type(OP_TYPE_STRUCT, vec4)
    b.decorate(storage_struct, 2)
    b.member_decorate(storage_struct, 0, 35, 0)
    push_struct = b.add_type(OP_TYPE_STRUCT, vec4)
    b.decorate(push_struct, 2)
    b.member_decorate(push_struct, 0, 35, 0)

    ptr_uniform = b.add_type(OP_TYPE_POINTER, 2, ubo_struct)
    ptr_storage = b.add_type(OP_TYPE_POINTER, 12, storage_struct)
    ptr_push = b.add_type(OP_TYPE_POINTER, 9, push_struct)
    ptr_input = b.add_type(OP_TYPE_POINTER, 1, vec3)
    ptr_output = b.add_type(OP_TYPE_POINTER, 3, vec4)
    if bad_uniform_constant_type:
        ptr_bad = b.add_type(OP_TYPE_POINTER, 0, f32)
        ptr_combined = ptr_bad
        ptr_array = ptr_bad
        ptr_storage_img = ptr_bad
    else:
        ptr_combined = b.add_type(OP_TYPE_POINTER, 0, sampled)
        ptr_array = b.add_type(OP_TYPE_POINTER, 0, sampled_array)
        ptr_storage_img = b.add_type(OP_TYPE_POINTER, 0, storage_img)

    fn_type = b.add_type(OP_TYPE_FUNCTION, void_t)
    fn_id = b.new_id()

    var_uniform = b.add_variable(ptr_uniform, 2)
    var_combined = b.add_variable(ptr_combined, 0)
    var_storage = b.add_variable(ptr_storage, 12)
    var_storage_img = b.add_variable(ptr_storage_img, 0)
    var_array = b.add_variable(ptr_array, 0)
    var_push = b.add_variable(ptr_push, 9)
    var_input = b.add_variable(ptr_input, 1)
    var_output = b.add_variable(ptr_output, 3)

    if bind_uniform:
        b.decorate(var_uniform, 34, 0)
        b.decorate(var_uniform, 33, 0)
    b.decorate(var_combined, 34, 0)
    b.decorate(var_combined, 33, 1)
    b.decorate(var_storage, 34, 0)
    if duplicate_binding_on_storage:
        b.decorate(var_storage, 33, 0)
    else:
        b.decorate(var_storage, 33, 2)
    b.decorate(var_storage_img, 34, 0)
    b.decorate(var_storage_img, 33, 3)
    b.decorate(var_array, 34, 0)
    b.decorate(var_array, 33, 4)
    b.decorate(var_input, 30, 0)
    b.decorate(var_output, 30, 0)

    interfaces = [
        var_uniform, var_combined, var_storage, var_storage_img,
        var_array, var_push, var_input, var_output,
    ]
    if add_second_push:
        var_push2 = b.add_variable(ptr_push, 9)
        interfaces.append(var_push2)

    b.entry_point(0, fn_id, "main", interfaces)
    b.function(fn_id, void_t, fn_type)
    return b.finish()


def build_compute_module():
    b = Builder()
    void_t = b.add_type(OP_TYPE_VOID)
    f32 = b.add_type(OP_TYPE_FLOAT, 32)
    vec4 = b.add_type(OP_TYPE_VECTOR, f32, 4)
    storage_img = b.add_type(OP_TYPE_IMAGE, f32, 1, 0, 0, 0, 2, 1)
    push_struct = b.add_type(OP_TYPE_STRUCT, vec4, vec4)
    b.decorate(push_struct, 2)
    b.member_decorate(push_struct, 0, 35, 0)
    b.member_decorate(push_struct, 1, 35, 16)
    ptr_img = b.add_type(OP_TYPE_POINTER, 0, storage_img)
    ptr_push = b.add_type(OP_TYPE_POINTER, 9, push_struct)
    fn_type = b.add_type(OP_TYPE_FUNCTION, void_t)
    fn_id = b.new_id()
    var_img = b.add_variable(ptr_img, 0)
    var_push = b.add_variable(ptr_push, 9)
    b.decorate(var_img, 34, 0)
    b.decorate(var_img, 33, 0)
    b.entry_point(5, fn_id, "cs_main", [var_img, var_push])
    b.function(fn_id, void_t, fn_type)
    return b.finish()


def to_bytes(words):
    return b"".join(struct.pack("<I", w & 0xFFFFFFFF) for w in words)


def main():
    out = Path(__file__).resolve().parent / "assets" / "spv"
    out.mkdir(parents=True, exist_ok=True)

    base = build_vertex_module()
    (out / "vertex.spv").write_bytes(to_bytes(base))
    (out / "compute.spv").write_bytes(to_bytes(build_compute_module()))

    def variant(name, words):
        (out / name).write_bytes(to_bytes(words))

    magic = list(base); magic[0] = 0x12345678
    variant("bad_magic.spv", magic)
    swapped = list(base); swapped[0] = 0x03022307
    variant("swapped.spv", swapped)
    schema = list(base); schema[4] = 1
    variant("bad_schema.spv", schema)
    version = list(base); version[1] = 0x00020000
    variant("bad_version.spv", version)
    bound = list(base); bound[3] = 0
    variant("bad_bound.spv", bound)

    zero_wc = list(base) + [0]
    variant("bad_frame.spv", zero_wc)
    overrun = list(base) + [((100 << 16) | 0)]
    variant("bad_frame_overrun.spv", overrun)
    operand = list(base) + inst(OP_TYPE_FLOAT, 1)  # missing width
    variant("bad_operand.spv", operand)

    # EntryPoint name word without a NUL terminator inside the instruction.
    nb = Builder()
    nvoid = nb.add_type(OP_TYPE_VOID)
    nfn_type = nb.add_type(OP_TYPE_FUNCTION, nvoid)
    nfn = nb.new_id()
    nb.next_id = nfn + 1
    nb.entry_points.append([(4 << 16) | OP_ENTRY_POINT, 0, nfn, 0x6E69616D])
    nb.function(nfn, nvoid, nfn_type)
    variant("bad_name.spv", nb.finish())

    # No entry point at all.
    ne = Builder()
    nevoid = ne.add_type(OP_TYPE_VOID)
    nefn_type = ne.add_type(OP_TYPE_FUNCTION, nevoid)
    nefn = ne.new_id()
    ne.function(nefn, nevoid, nefn_type)
    variant("no_entry.spv", ne.finish())

    # Entry point references a function id that is never defined.
    missing_fn = list(base)
    ep_index = None
    pos = 5
    while pos < len(missing_fn):
        first = missing_fn[pos]
        wc = first >> 16
        op = first & 0xFFFF
        if op == OP_ENTRY_POINT:
            ep_index = pos
            break
        pos += wc
    if ep_index is not None:
        missing_fn[ep_index + 2] = 9999
    variant("entry_missing_fn.spv", missing_fn)

    variant("missing_deco.spv", build_vertex_module(bind_uniform=False))
    variant("dup_binding.spv", build_vertex_module(duplicate_binding_on_storage=True))
    variant("unknown_array.spv", build_vertex_module(array_length_operand=9999))
    variant("dup_push.spv", build_vertex_module(add_second_push=True))
    variant("bad_type.spv", build_vertex_module(bad_uniform_constant_type=True))

    # Truncated/empty/unaligned binaries.
    (out / "short.spv").write_bytes(b"\x03\x02\x23")
    (out / "empty.spv").write_bytes(b"")
    (out / "unaligned.spv").write_bytes(to_bytes(base) + b"\x00")

    # File-cache fixtures with invalid magic/short header.
    (out / "badcache.bin").write_bytes(b"NOTMAGIC" + b"\x00" * 80)
    (out / "shortcache.bin").write_bytes(b"NRQSCACH")


if __name__ == "__main__":
    main()
