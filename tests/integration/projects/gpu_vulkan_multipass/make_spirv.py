"""Generates the handcrafted SPIR-V shaders for the multipass fixture.

Two shader pairs are emitted:

    // quad.vert (vertex color passthrough)
    #version 450
    layout(location = 0) in vec4 inPos;
    layout(location = 1) in vec4 inColor;
    layout(location = 0) out vec4 outColor;
    void main() {
        gl_Position = inPos;
        outColor = inColor;
    }

    // quad.frag
    #version 450
    layout(location = 0) in vec4 inColor;
    layout(location = 0) out vec4 outColor;
    void main() {
        outColor = inColor;
    }

    // tex.vert (fullscreen quad with texture coordinates)
    #version 450
    layout(location = 0) in vec4 inPos;
    layout(location = 1) in vec2 inUV;
    layout(location = 0) out vec2 outUV;
    void main() {
        gl_Position = inPos;
        outUV = inUV;
    }

    // tex.frag
    #version 450
    layout(set = 0, binding = 0) uniform sampler2D tex;
    layout(location = 0) in vec2 inUV;
    layout(location = 0) out vec4 outColor;
    void main() {
        outColor = texture(tex, inUV);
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
OP_TYPE_IMAGE = 25
OP_TYPE_SAMPLER = 26
OP_TYPE_SAMPLED_IMAGE = 27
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
OP_IMAGE_SAMPLE_IMPLICIT_LOD = 87
OP_LABEL = 248
OP_RETURN = 253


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

    def add_type(self, op, *operands):
        result = self.new_id()
        self.types_and_consts.append(inst(op, result, *operands))
        return result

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


def build_quad_vertex_module():
    b = Builder()
    void_t = b.add_type(OP_TYPE_VOID)
    f32_t = b.add_type(OP_TYPE_FLOAT, 32)
    v4_t = b.add_type(OP_TYPE_VECTOR, f32_t, 4)
    u32_t = b.add_type(OP_TYPE_INT, 32, 0)
    per_vertex = b.add_type(OP_TYPE_STRUCT, v4_t)
    ptr_in_v4 = b.add_type(OP_TYPE_POINTER, 1, v4_t)  # Input
    ptr_out_v4 = b.add_type(OP_TYPE_POINTER, 3, v4_t)  # Output
    ptr_out_pv = b.add_type(OP_TYPE_POINTER, 3, per_vertex)
    fn_type = b.add_type(OP_TYPE_FUNCTION, void_t)
    zero_u32 = b.add_const(u32_t, 0)

    in_pos = b.add_variable(ptr_in_v4, 1)
    in_color = b.add_variable(ptr_in_v4, 1)
    out_color = b.add_variable(ptr_out_v4, 3)
    out_pv = b.add_variable(ptr_out_pv, 3)

    b.decorate(per_vertex, 2)  # Block
    b.member_decorate(per_vertex, 0, 11, 0)  # BuiltIn Position
    b.decorate(in_pos, 30, 0)  # Location 0
    b.decorate(in_color, 30, 1)  # Location 1
    b.decorate(out_color, 30, 0)  # Location 0

    fn_id = b.new_id()
    b.entry_point(0, fn_id, "main", [in_pos, in_color, out_color, out_pv])

    words = []
    words += inst(OP_FUNCTION, void_t, fn_id, 0, fn_type)
    lbl = b.new_id()
    words += inst(OP_LABEL, lbl)
    loaded_pos = b.new_id()
    words += inst(OP_LOAD, v4_t, loaded_pos, in_pos)
    gl_pos_ptr = b.new_id()
    words += inst(OP_ACCESS_CHAIN, ptr_out_v4, gl_pos_ptr, out_pv, zero_u32)
    words += inst(OP_STORE, gl_pos_ptr, loaded_pos)
    loaded_col = b.new_id()
    words += inst(OP_LOAD, v4_t, loaded_col, in_color)
    words += inst(OP_STORE, out_color, loaded_col)
    words += inst(OP_RETURN)
    words += inst(OP_FUNCTION_END)
    return b.finish(words)


def build_quad_fragment_module():
    b = Builder()
    void_t = b.add_type(OP_TYPE_VOID)
    f32_t = b.add_type(OP_TYPE_FLOAT, 32)
    v4_t = b.add_type(OP_TYPE_VECTOR, f32_t, 4)
    ptr_in_v4 = b.add_type(OP_TYPE_POINTER, 1, v4_t)
    ptr_out_v4 = b.add_type(OP_TYPE_POINTER, 3, v4_t)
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


def build_tex_vertex_module():
    b = Builder()
    void_t = b.add_type(OP_TYPE_VOID)
    f32_t = b.add_type(OP_TYPE_FLOAT, 32)
    v2_t = b.add_type(OP_TYPE_VECTOR, f32_t, 2)
    v4_t = b.add_type(OP_TYPE_VECTOR, f32_t, 4)
    u32_t = b.add_type(OP_TYPE_INT, 32, 0)
    per_vertex = b.add_type(OP_TYPE_STRUCT, v4_t)
    ptr_in_v4 = b.add_type(OP_TYPE_POINTER, 1, v4_t)  # Input
    ptr_in_v2 = b.add_type(OP_TYPE_POINTER, 1, v2_t)
    ptr_out_v2 = b.add_type(OP_TYPE_POINTER, 3, v2_t)  # Output
    ptr_out_v4 = b.add_type(OP_TYPE_POINTER, 3, v4_t)
    ptr_out_pv = b.add_type(OP_TYPE_POINTER, 3, per_vertex)
    fn_type = b.add_type(OP_TYPE_FUNCTION, void_t)
    zero_u32 = b.add_const(u32_t, 0)

    in_pos = b.add_variable(ptr_in_v4, 1)
    in_uv = b.add_variable(ptr_in_v2, 1)
    out_uv = b.add_variable(ptr_out_v2, 3)
    out_pv = b.add_variable(ptr_out_pv, 3)

    b.decorate(per_vertex, 2)  # Block
    b.member_decorate(per_vertex, 0, 11, 0)  # BuiltIn Position
    b.decorate(in_pos, 30, 0)  # Location 0
    b.decorate(in_uv, 30, 1)  # Location 1
    b.decorate(out_uv, 30, 0)  # Location 0

    fn_id = b.new_id()
    b.entry_point(0, fn_id, "main", [in_pos, in_uv, out_uv, out_pv])

    words = []
    words += inst(OP_FUNCTION, void_t, fn_id, 0, fn_type)
    lbl = b.new_id()
    words += inst(OP_LABEL, lbl)
    loaded_pos = b.new_id()
    words += inst(OP_LOAD, v4_t, loaded_pos, in_pos)
    gl_pos_ptr = b.new_id()
    words += inst(OP_ACCESS_CHAIN, ptr_out_v4, gl_pos_ptr, out_pv, zero_u32)
    words += inst(OP_STORE, gl_pos_ptr, loaded_pos)
    loaded_uv = b.new_id()
    words += inst(OP_LOAD, v2_t, loaded_uv, in_uv)
    words += inst(OP_STORE, out_uv, loaded_uv)
    words += inst(OP_RETURN)
    words += inst(OP_FUNCTION_END)
    return b.finish(words)


def build_tex_fragment_module():
    b = Builder()
    void_t = b.add_type(OP_TYPE_VOID)
    f32_t = b.add_type(OP_TYPE_FLOAT, 32)
    v2_t = b.add_type(OP_TYPE_VECTOR, f32_t, 2)
    v4_t = b.add_type(OP_TYPE_VECTOR, f32_t, 4)
    sampler_t = b.add_type(OP_TYPE_SAMPLER)
    image_t = b.add_type(
        OP_TYPE_IMAGE, f32_t, 1, 0, 0, 0, 1, 0)  # 2D, sampled, unknown format
    sampled_t = b.add_type(OP_TYPE_SAMPLED_IMAGE, image_t)
    ptr_in_v2 = b.add_type(OP_TYPE_POINTER, 1, v2_t)  # Input
    ptr_out_v4 = b.add_type(OP_TYPE_POINTER, 3, v4_t)  # Output
    ptr_combined = b.add_type(OP_TYPE_POINTER, 0, sampled_t)  # UniformConstant
    fn_type = b.add_type(OP_TYPE_FUNCTION, void_t)

    in_uv = b.add_variable(ptr_in_v2, 1)
    out_color = b.add_variable(ptr_out_v4, 3)
    tex = b.add_variable(ptr_combined, 0)

    b.decorate(in_uv, 30, 0)  # Location 0
    b.decorate(out_color, 30, 0)  # Location 0
    b.decorate(tex, 34, 0)  # DescriptorSet 0
    b.decorate(tex, 33, 0)  # Binding 0

    fn_id = b.new_id()
    b.entry_point(4, fn_id, "main", [in_uv, out_color, tex])  # Fragment
    b.execution_mode(fn_id, 7)  # OriginUpperLeft

    words = []
    words += inst(OP_FUNCTION, void_t, fn_id, 0, fn_type)
    lbl = b.new_id()
    words += inst(OP_LABEL, lbl)
    sampled = b.new_id()
    words += inst(OP_LOAD, sampled_t, sampled, tex)
    loaded_uv = b.new_id()
    words += inst(OP_LOAD, v2_t, loaded_uv, in_uv)
    color = b.new_id()
    words += inst(OP_IMAGE_SAMPLE_IMPLICIT_LOD, v4_t, color, sampled, loaded_uv)
    words += inst(OP_STORE, out_color, color)
    words += inst(OP_RETURN)
    words += inst(OP_FUNCTION_END)
    return b.finish(words)


def to_bytes(words):
    return b"".join(struct.pack("<I", w & 0xFFFFFFFF) for w in words)


def main():
    out = Path(__file__).resolve().parent / "assets" / "spv"
    out.mkdir(parents=True, exist_ok=True)
    (out / "quad.vert.spv").write_bytes(to_bytes(build_quad_vertex_module()))
    (out / "quad.frag.spv").write_bytes(to_bytes(build_quad_fragment_module()))
    (out / "tex.vert.spv").write_bytes(to_bytes(build_tex_vertex_module()))
    (out / "tex.frag.spv").write_bytes(to_bytes(build_tex_fragment_module()))


if __name__ == "__main__":
    main()
