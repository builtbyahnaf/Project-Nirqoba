"""Generates handcrafted SPIR-V shaders for the command-ops fixture.

Equivalent GLSL:

    // pos.vert
    #version 450
    layout(location = 0) in vec4 inPos;
    void main() { gl_Position = inPos; }

    // const1.frag
    #version 450
    layout(location = 0) out vec4 outColor;
    void main() { outColor = vec4(0.25, 0.5, 0.75, 1.0); }

    // const4.frag
    #version 450
    layout(location = 0) out vec4 out0;
    layout(location = 1) out vec4 out1;
    layout(location = 2) out vec4 out2;
    layout(location = 3) out vec4 out3;
    void main() {
        out0 = vec4(1.0, 0.0, 0.0, 1.0);
        out1 = vec4(0.0, 1.0, 0.0, 1.0);
        out2 = vec4(0.0, 0.0, 1.0, 1.0);
        out3 = vec4(1.0, 1.0, 0.0, 1.0);
    }

    // compute.comp
    #version 450
    layout(local_size_x = 1, local_size_y = 1, local_size_z = 1) in;
    layout(set = 0, binding = 0) buffer Out { uint values[]; } out_buf;
    layout(push_constant) uniform PC { uint seed; } pc;
    void main() {
        uint i = gl_GlobalInvocationID.x;
        out_buf.values[i] = pc.seed + i;
    }

The modules are assembled directly from instruction words so the fixture does
not depend on glslc or glslang being installed.
"""
import struct
from pathlib import Path

MAGIC = 0x07230203
VERSION_1_5 = 0x00010500

OP_MEMORY_MODEL = 14
OP_ENTRY_POINT = 15
OP_EXECUTION_MODE = 16
OP_CAPABILITY = 17
OP_TYPE_VOID = 19
OP_TYPE_INT = 21
OP_TYPE_FLOAT = 22
OP_TYPE_VECTOR = 23
OP_TYPE_RUNTIME_ARRAY = 29
OP_TYPE_STRUCT = 30
OP_TYPE_POINTER = 32
OP_TYPE_FUNCTION = 33
OP_CONSTANT = 43
OP_CONSTANT_COMPOSITE = 44
OP_FUNCTION = 54
OP_FUNCTION_END = 56
OP_VARIABLE = 59
OP_LOAD = 61
OP_STORE = 62
OP_ACCESS_CHAIN = 65
OP_DECORATE = 71
OP_MEMBER_DECORATE = 72
OP_COMPOSITE_EXTRACT = 81
OP_IADD = 128
OP_LABEL = 248
OP_RETURN = 253

F0 = 0x00000000
F025 = 0x3E800000
F05 = 0x3F000000
F075 = 0x3F400000
F1 = 0x3F800000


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
        self.execution_modes = []
        self.annotations = []
        self.types_and_consts = []
        self.globals = []
        self.functions = []

    def new_id(self):
        value = self.next_id
        self.next_id += 1
        return value

    def add(self, target, op, *operands):
        result = self.new_id()
        target.append(inst(op, result, *operands))
        return result

    def add_type(self, op, *operands):
        return self.add(self.types_and_consts, op, *operands)

    def add_const(self, type_id, value):
        result = self.new_id()
        self.types_and_consts.append(inst(OP_CONSTANT, type_id, result, value))
        return result

    def add_const_composite(self, type_id, parts):
        result = self.new_id()
        self.types_and_consts.append(
            inst(OP_CONSTANT_COMPOSITE, type_id, result, *parts))
        return result

    def add_variable(self, ptr_type, storage_class):
        result = self.new_id()
        self.globals.append(inst(OP_VARIABLE, ptr_type, result, storage_class))
        return result

    def decorate(self, target, decoration, *values):
        self.annotations.append(inst(OP_DECORATE, target, decoration, *values))

    def member_decorate(self, struct_id, member, decoration, *values):
        self.annotations.append(
            inst(OP_MEMBER_DECORATE, struct_id, member, decoration, *values))

    def entry_point(self, model, fn_id, name, interfaces):
        self.entry_points.append(
            inst(OP_ENTRY_POINT, model, fn_id, *string_words(name), *interfaces))

    def execution_mode(self, fn_id, mode, *literals):
        self.execution_modes.append(
            inst(OP_EXECUTION_MODE, fn_id, mode, *literals))

    def finish(self, function_words):
        body = []
        body += inst(OP_CAPABILITY, 1)  # Shader
        body += inst(OP_MEMORY_MODEL, 0, 1)  # Logical, GLSL450
        for e in self.entry_points:
            body += e
        for m in self.execution_modes:
            body += m
        for a in self.annotations:
            body += a
        for t in self.types_and_consts:
            body += t
        for g in self.globals:
            body += g
        body += function_words
        header = [MAGIC, VERSION_1_5, 0, self.next_id, 0]
        return header + body


def build_position_vertex_module():
    b = Builder()
    void_t = b.add_type(OP_TYPE_VOID)
    f32_t = b.add_type(OP_TYPE_FLOAT, 32)
    v4_t = b.add_type(OP_TYPE_VECTOR, f32_t, 4)
    per_vertex = b.add_type(OP_TYPE_STRUCT, v4_t)
    ptr_in_v4 = b.add_type(OP_TYPE_POINTER, 1, v4_t)  # Input
    ptr_out_v4 = b.add_type(OP_TYPE_POINTER, 3, v4_t)  # Output
    ptr_out_pv = b.add_type(OP_TYPE_POINTER, 3, per_vertex)
    fn_type = b.add_type(OP_TYPE_FUNCTION, void_t)
    zero_u32 = b.add_const(b.add_type(OP_TYPE_INT, 32, 0), 0)

    in_pos = b.add_variable(ptr_in_v4, 1)
    out_pv = b.add_variable(ptr_out_pv, 3)

    b.decorate(per_vertex, 2)  # Block
    b.member_decorate(per_vertex, 0, 11, 0)  # BuiltIn Position
    b.decorate(in_pos, 30, 0)  # Location 0

    fn_id = b.new_id()
    b.entry_point(0, fn_id, "main", [in_pos, out_pv])

    words = []
    words += inst(OP_FUNCTION, void_t, fn_id, 0, fn_type)
    lbl = b.new_id()
    words += inst(OP_LABEL, lbl)
    loaded_pos = b.new_id()
    words += inst(OP_LOAD, v4_t, loaded_pos, in_pos)
    gl_pos_ptr = b.new_id()
    words += inst(OP_ACCESS_CHAIN, ptr_out_v4, gl_pos_ptr, out_pv, zero_u32)
    words += inst(OP_STORE, gl_pos_ptr, loaded_pos)
    words += inst(OP_RETURN)
    words += inst(OP_FUNCTION_END)
    return b.finish(words)


def build_const_fragment_module(colors):
    b = Builder()
    void_t = b.add_type(OP_TYPE_VOID)
    f32_t = b.add_type(OP_TYPE_FLOAT, 32)
    v4_t = b.add_type(OP_TYPE_VECTOR, f32_t, 4)
    ptr_out_v4 = b.add_type(OP_TYPE_POINTER, 3, v4_t)
    fn_type = b.add_type(OP_TYPE_FUNCTION, void_t)

    outs = []
    composites = []
    for i, col in enumerate(colors):
        out = b.add_variable(ptr_out_v4, 3)
        b.decorate(out, 30, i)  # Location i
        outs.append(out)
        parts = [b.add_const(f32_t, bits) for bits in col]
        composites.append(b.add_const_composite(v4_t, parts))

    fn_id = b.new_id()
    b.entry_point(4, fn_id, "main", outs)  # Fragment
    b.execution_mode(fn_id, 7)  # OriginUpperLeft

    words = []
    words += inst(OP_FUNCTION, void_t, fn_id, 0, fn_type)
    lbl = b.new_id()
    words += inst(OP_LABEL, lbl)
    for out, comp in zip(outs, composites):
        words += inst(OP_STORE, out, comp)
    words += inst(OP_RETURN)
    words += inst(OP_FUNCTION_END)
    return b.finish(words)


def build_compute_module(local_x=1):
    b = Builder()
    void_t = b.add_type(OP_TYPE_VOID)
    uint_t = b.add_type(OP_TYPE_INT, 32, 0)
    v3uint_t = b.add_type(OP_TYPE_VECTOR, uint_t, 3)
    runtime_u32 = b.add_type(OP_TYPE_RUNTIME_ARRAY, uint_t)
    out_struct = b.add_type(OP_TYPE_STRUCT, runtime_u32)
    ptr_out_struct = b.add_type(OP_TYPE_POINTER, 12, out_struct)  # StorageBuffer
    pc_struct = b.add_type(OP_TYPE_STRUCT, uint_t)
    ptr_pc_struct = b.add_type(OP_TYPE_POINTER, 9, pc_struct)  # PushConstant
    ptr_input_vec = b.add_type(OP_TYPE_POINTER, 1, v3uint_t)  # Input
    ptr_out_uint = b.add_type(OP_TYPE_POINTER, 12, uint_t)
    ptr_pc_uint = b.add_type(OP_TYPE_POINTER, 9, uint_t)
    fn_type = b.add_type(OP_TYPE_FUNCTION, void_t)
    zero_u32 = b.add_const(uint_t, 0)

    out_buf = b.add_variable(ptr_out_struct, 12)
    pc = b.add_variable(ptr_pc_struct, 9)
    gl_inv = b.add_variable(ptr_input_vec, 1)

    b.decorate(runtime_u32, 6, 4)  # ArrayStride 4
    b.decorate(out_struct, 2)  # Block
    b.member_decorate(out_struct, 0, 35, 0)  # Offset 0
    b.decorate(pc_struct, 2)  # Block
    b.member_decorate(pc_struct, 0, 35, 0)  # Offset 0
    b.decorate(out_buf, 34, 0)  # DescriptorSet 0
    b.decorate(out_buf, 33, 0)  # Binding 0
    b.decorate(gl_inv, 11, 28)  # BuiltIn GlobalInvocationId

    fn_id = b.new_id()
    b.entry_point(5, fn_id, "main", [out_buf, pc, gl_inv])  # GLCompute
    b.execution_mode(fn_id, 17, local_x, 1, 1)  # LocalSize

    words = []
    words += inst(OP_FUNCTION, void_t, fn_id, 0, fn_type)
    label_id = b.new_id()
    words += inst(OP_LABEL, label_id)
    loaded_inv = b.new_id()
    words += inst(OP_LOAD, v3uint_t, loaded_inv, gl_inv)
    index_id = b.new_id()
    words += inst(OP_COMPOSITE_EXTRACT, uint_t, index_id, loaded_inv, 0)
    seed_ptr = b.new_id()
    words += inst(OP_ACCESS_CHAIN, ptr_pc_uint, seed_ptr, pc, zero_u32)
    seed_id = b.new_id()
    words += inst(OP_LOAD, uint_t, seed_id, seed_ptr)
    sum_id = b.new_id()
    words += inst(OP_IADD, uint_t, sum_id, seed_id, index_id)
    elem_ptr = b.new_id()
    words += inst(OP_ACCESS_CHAIN, ptr_out_uint, elem_ptr, out_buf, zero_u32, index_id)
    words += inst(OP_STORE, elem_ptr, sum_id)
    words += inst(OP_RETURN)
    words += inst(OP_FUNCTION_END)
    return b.finish(words)


def to_bytes(words):
    return b"".join(struct.pack("<I", w & 0xFFFFFFFF) for w in words)


def main():
    out = Path(__file__).resolve().parent / "assets" / "spv"
    out.mkdir(parents=True, exist_ok=True)
    (out / "pos.vert.spv").write_bytes(to_bytes(build_position_vertex_module()))
    (out / "const1.frag.spv").write_bytes(to_bytes(
        build_const_fragment_module([[F025, F05, F075, F1]])))
    (out / "const4.frag.spv").write_bytes(to_bytes(build_const_fragment_module([
        [F1, F0, F0, F1],
        [F0, F1, F0, F1],
        [F0, F0, F1, F1],
        [F1, F1, F0, F1],
    ])))
    (out / "compute.spv").write_bytes(to_bytes(build_compute_module(1)))


if __name__ == "__main__":
    main()
