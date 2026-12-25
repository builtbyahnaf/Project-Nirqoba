"""Generates handcrafted SPIR-V shaders for the instancing fixture.

Equivalent GLSL:

    // inst.vert
    #version 450
    layout(location = 0) in vec4 inPos;
    layout(location = 0) out vec4 outColor;
    void main() {
        float f = float(gl_InstanceIndex);
        gl_Position = vec4(inPos.x + f * 0.5 - 0.75,
                           inPos.y, inPos.z, inPos.w);
        outColor = vec4(f * 0.25, 0.5, 0.75, 1.0);
    }

    // pass.frag
    #version 450
    layout(location = 0) in vec4 inColor;
    layout(location = 0) out vec4 outColor;
    void main() { outColor = inColor; }

For a 64x64 target the horizontal offset maps instance indices 0..3 to
pixel columns 8, 24, 40 and 56, and the red channel becomes 0, 64, 128 and
191. The modules are assembled directly from instruction words so the
fixture does not depend on glslc or glslang being installed.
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
OP_TYPE_STRUCT = 30
OP_TYPE_POINTER = 32
OP_TYPE_FUNCTION = 33
OP_CONSTANT = 43
OP_FUNCTION = 54
OP_FUNCTION_END = 56
OP_VARIABLE = 59
OP_LOAD = 61
OP_STORE = 62
OP_ACCESS_CHAIN = 65
OP_DECORATE = 71
OP_MEMBER_DECORATE = 72
OP_COMPOSITE_CONSTRUCT = 80
OP_CONVERT_STOF = 111
OP_FADD = 129
OP_FMUL = 133
OP_LABEL = 248
OP_RETURN = 253

F0 = 0x00000000
F025 = 0x3E800000
F05 = 0x3F000000
F075 = 0x3F400000
F1 = 0x3F800000
F_NEG_075 = 0xBF400000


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


def build_instanced_vertex_module():
    b = Builder()
    void_t = b.add_type(OP_TYPE_VOID)
    f32_t = b.add_type(OP_TYPE_FLOAT, 32)
    i32_t = b.add_type(OP_TYPE_INT, 32, 1)
    v4_t = b.add_type(OP_TYPE_VECTOR, f32_t, 4)
    per_vertex = b.add_type(OP_TYPE_STRUCT, v4_t)
    ptr_in_v4 = b.add_type(OP_TYPE_POINTER, 1, v4_t)  # Input
    ptr_in_i32 = b.add_type(OP_TYPE_POINTER, 1, i32_t)  # Input
    ptr_out_v4 = b.add_type(OP_TYPE_POINTER, 3, v4_t)  # Output
    ptr_out_pv = b.add_type(OP_TYPE_POINTER, 3, per_vertex)  # Output
    fn_type = b.add_type(OP_TYPE_FUNCTION, void_t)
    zero_u32 = b.add_const(b.add_type(OP_TYPE_INT, 32, 0), 0)
    f_zero = b.add_const(f32_t, F0)
    f_half = b.add_const(f32_t, F05)
    f_neg_075 = b.add_const(f32_t, F_NEG_075)
    f_quarter = b.add_const(f32_t, F025)
    f_075 = b.add_const(f32_t, F075)
    f_one = b.add_const(f32_t, F1)

    in_pos = b.add_variable(ptr_in_v4, 1)
    gl_inst = b.add_variable(ptr_in_i32, 1)
    out_pv = b.add_variable(ptr_out_pv, 3)
    out_color = b.add_variable(ptr_out_v4, 3)

    b.decorate(per_vertex, 2)  # Block
    b.member_decorate(per_vertex, 0, 11, 0)  # BuiltIn Position
    b.decorate(in_pos, 30, 0)  # Location 0
    b.decorate(gl_inst, 11, 43)  # BuiltIn InstanceIndex
    b.decorate(out_color, 30, 0)  # Location 0

    fn_id = b.new_id()
    b.entry_point(0, fn_id, "main", [in_pos, gl_inst, out_pv, out_color])

    words = []
    words += inst(OP_FUNCTION, void_t, fn_id, 0, fn_type)
    lbl = b.new_id()
    words += inst(OP_LABEL, lbl)
    loaded_pos = b.new_id()
    words += inst(OP_LOAD, v4_t, loaded_pos, in_pos)
    loaded_inst = b.new_id()
    words += inst(OP_LOAD, i32_t, loaded_inst, gl_inst)
    inst_f = b.new_id()
    words += inst(OP_CONVERT_STOF, f32_t, inst_f, loaded_inst)
    scaled = b.new_id()
    words += inst(OP_FMUL, f32_t, scaled, inst_f, f_half)
    xoff = b.new_id()
    words += inst(OP_FADD, f32_t, xoff, scaled, f_neg_075)
    off_vec = b.new_id()
    words += inst(
        OP_COMPOSITE_CONSTRUCT, v4_t, off_vec, xoff, f_zero, f_zero, f_zero)
    moved = b.new_id()
    words += inst(OP_FADD, v4_t, moved, loaded_pos, off_vec)
    gl_pos_ptr = b.new_id()
    words += inst(OP_ACCESS_CHAIN, ptr_out_v4, gl_pos_ptr, out_pv, zero_u32)
    words += inst(OP_STORE, gl_pos_ptr, moved)
    red = b.new_id()
    words += inst(OP_FMUL, f32_t, red, inst_f, f_quarter)
    color = b.new_id()
    words += inst(OP_COMPOSITE_CONSTRUCT, v4_t, color, red, f_half, f_075, f_one)
    words += inst(OP_STORE, out_color, color)
    words += inst(OP_RETURN)
    words += inst(OP_FUNCTION_END)
    return b.finish(words)


def build_passthrough_fragment_module():
    b = Builder()
    void_t = b.add_type(OP_TYPE_VOID)
    f32_t = b.add_type(OP_TYPE_FLOAT, 32)
    v4_t = b.add_type(OP_TYPE_VECTOR, f32_t, 4)
    ptr_in_v4 = b.add_type(OP_TYPE_POINTER, 1, v4_t)  # Input
    ptr_out_v4 = b.add_type(OP_TYPE_POINTER, 3, v4_t)  # Output
    fn_type = b.add_type(OP_TYPE_FUNCTION, void_t)

    in_color = b.add_variable(ptr_in_v4, 1)
    out_color = b.add_variable(ptr_out_v4, 3)

    b.decorate(in_color, 30, 0)  # Location 0
    b.decorate(out_color, 30, 0)  # Location 0

    fn_id = b.new_id()
    b.entry_point(4, fn_id, "main", [in_color, out_color])  # Fragment
    b.execution_mode(fn_id, 7)  # OriginUpperLeft

    words = []
    words += inst(OP_FUNCTION, void_t, fn_id, 0, fn_type)
    lbl = b.new_id()
    words += inst(OP_LABEL, lbl)
    loaded = b.new_id()
    words += inst(OP_LOAD, v4_t, loaded, in_color)
    words += inst(OP_STORE, out_color, loaded)
    words += inst(OP_RETURN)
    words += inst(OP_FUNCTION_END)
    return b.finish(words)


def to_bytes(words):
    return b"".join(struct.pack("<I", w & 0xFFFFFFFF) for w in words)


def main():
    out = Path(__file__).resolve().parent / "assets" / "spv"
    out.mkdir(parents=True, exist_ok=True)
    (out / "inst.vert.spv").write_bytes(
        to_bytes(build_instanced_vertex_module()))
    (out / "pass.frag.spv").write_bytes(
        to_bytes(build_passthrough_fragment_module()))


if __name__ == "__main__":
    main()
