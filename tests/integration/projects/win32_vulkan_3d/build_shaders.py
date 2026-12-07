#!/usr/bin/env python3
"""Writes GLSL 450 triangle shaders and compiles them to SPIR-V (.spv).

Uses `glslc` when available (on PATH or under VULKAN_SDK). When no Vulkan SDK
shader compiler is installed on the host, assembles identical SPIR-V 1.0 binary
modules directly so the Vulkan hardware driver can still validate and run the
exact same pipeline and Mat4 push-constant transform.
"""

import os
import shutil
import struct
import subprocess
from pathlib import Path

VERT_GLSL = """#version 450

layout(push_constant) uniform PushConstants {
    mat4 mvp;
} pc;

layout(location = 0) out vec4 fragColor;

vec4 positions[3] = vec4[](
    vec4( 0.0, -0.5, 0.0, 1.0),
    vec4( 0.5,  0.5, 0.0, 1.0),
    vec4(-0.5,  0.5, 0.0, 1.0)
);

vec4 colors[3] = vec4[](
    vec4(1.0, 0.2, 0.2, 1.0),
    vec4(0.2, 1.0, 0.3, 1.0),
    vec4(0.2, 0.4, 1.0, 1.0)
);

void main() {
    gl_Position = pc.mvp * positions[gl_VertexIndex];
    fragColor = colors[gl_VertexIndex];
}
"""

FRAG_GLSL = """#version 450

layout(location = 0) in vec4 fragColor;
layout(location = 0) out vec4 outColor;

void main() {
    outColor = fragColor;
}
"""


def find_glslc():
    on_path = shutil.which("glslc")
    if on_path:
        return on_path
    sdk = os.environ.get("VULKAN_SDK")
    if sdk:
        candidate = Path(sdk) / "Bin" / "glslc.exe"
        if candidate.exists():
            return str(candidate)
    return None


def encode_string(text):
    raw = text.encode("utf-8") + b"\x00"
    while len(raw) % 4 != 0:
        raw += b"\x00"
    return list(struct.unpack("<" + "I" * (len(raw) // 4), raw))


def encode_float(val):
    return struct.unpack("<I", struct.pack("<f", float(val)))[0]


def spv_op(opcode, *words):
    return [((len(words) + 1) << 16) | opcode, *words]


def assemble_spirv_module(bound, instructions):
    header = [0x07230203, 0x00010000, 0, bound, 0]
    body = []
    for ins in instructions:
        body.extend(ins)
    words = header + body
    return struct.pack("<" + "I" * len(words), *words)


def build_frag_spv():
    # IDs
    main_id = 1
    t_void = 2
    t_fn = 3
    t_f32 = 4
    t_v4 = 5
    t_ptr_in_v4 = 6
    t_ptr_out_v4 = 7
    v_in = 8
    v_out = 9
    lbl = 10
    loaded = 11

    ins = [
        spv_op(17, 1),  # OpCapability Shader
        spv_op(14, 0, 1),  # OpMemoryModel Logical GLSL450
        spv_op(15, 4, main_id, *encode_string("main"), v_in, v_out),  # OpEntryPoint Fragment
        spv_op(16, main_id, 7),  # OpExecutionMode OriginUpperLeft
        spv_op(71, v_in, 30, 0),  # OpDecorate %v_in Location 0
        spv_op(71, v_out, 30, 0),  # OpDecorate %v_out Location 0
        spv_op(19, t_void),  # OpTypeVoid
        spv_op(33, t_fn, t_void),  # OpTypeFunction
        spv_op(22, t_f32, 32),  # OpTypeFloat 32
        spv_op(23, t_v4, t_f32, 4),  # OpTypeVector v4f32
        spv_op(32, t_ptr_in_v4, 1, t_v4),  # OpTypePointer Input v4f32
        spv_op(32, t_ptr_out_v4, 3, t_v4),  # OpTypePointer Output v4f32
        spv_op(59, t_ptr_in_v4, v_in, 1),  # OpVariable Input
        spv_op(59, t_ptr_out_v4, v_out, 3),  # OpVariable Output
        spv_op(54, t_void, main_id, 0, t_fn),  # OpFunction
        spv_op(248, lbl),  # OpLabel
        spv_op(61, t_v4, loaded, v_in),  # OpLoad
        spv_op(62, v_out, loaded),  # OpStore
        spv_op(253),  # OpReturn
        spv_op(56),  # OpFunctionEnd
    ]
    return assemble_spirv_module(12, ins)


def build_vert_spv():
    # Types & IDs
    main_id = 1
    t_void = 2
    t_fn = 3
    t_f32 = 4
    t_v4 = 5
    t_m4 = 6
    t_i32 = 7
    t_u32 = 8
    c_u32_3 = 9
    t_arr3_v4 = 10
    t_per_vertex = 11
    t_ptr_out_pv = 12
    v_per_vertex = 13
    t_push_block = 14
    t_ptr_pc_block = 15
    v_push = 16
    t_ptr_in_i32 = 17
    v_vert_idx = 18
    t_ptr_out_v4 = 19
    v_out_color = 20
    t_ptr_pc_m4 = 21
    t_ptr_fn_arr3 = 22
    t_ptr_fn_v4 = 23

    c_i32_0 = 24
    c_f0 = 25
    c_f1 = 26
    c_f05 = 27
    c_fn05 = 28
    c_f02 = 29
    c_f03 = 30
    c_f04 = 31

    c_p0 = 32
    c_p1 = 33
    c_p2 = 34
    c_positions = 35

    c_c0 = 36
    c_c1 = 37
    c_c2 = 38
    c_colors = 39

    lbl = 40
    var_pos = 41
    var_col = 42
    p_mvp = 43
    mvp_val = 44
    idx_val = 45
    p_pos_i = 46
    pos_val = 47
    clip_pos = 48
    p_gl_pos = 49
    p_col_i = 50
    col_val = 51

    ins = [
        spv_op(17, 1),  # OpCapability Shader
        spv_op(14, 0, 1),  # OpMemoryModel Logical GLSL450
        spv_op(15, 0, main_id, *encode_string("main"), v_per_vertex, v_vert_idx, v_out_color),
        spv_op(71, t_per_vertex, 2),  # OpDecorate %PerVertex Block
        spv_op(72, t_per_vertex, 0, 11, 0),  # OpMemberDecorate %PerVertex 0 BuiltIn Position
        spv_op(71, t_push_block, 2),  # OpDecorate %PushBlock Block
        spv_op(72, t_push_block, 0, 5),  # ColMajor
        spv_op(72, t_push_block, 0, 35, 0),  # Offset 0
        spv_op(72, t_push_block, 0, 7, 16),  # MatrixStride 16
        spv_op(71, v_vert_idx, 11, 42),  # BuiltIn VertexIndex
        spv_op(71, v_out_color, 30, 0),  # Location 0

        spv_op(19, t_void),
        spv_op(33, t_fn, t_void),
        spv_op(22, t_f32, 32),
        spv_op(23, t_v4, t_f32, 4),
        spv_op(24, t_m4, t_v4, 4),
        spv_op(21, t_i32, 32, 1),
        spv_op(21, t_u32, 32, 0),
        spv_op(43, t_u32, c_u32_3, 3),
        spv_op(28, t_arr3_v4, t_v4, c_u32_3),
        spv_op(30, t_per_vertex, t_v4),
        spv_op(32, t_ptr_out_pv, 3, t_per_vertex),
        spv_op(59, t_ptr_out_pv, v_per_vertex, 3),
        spv_op(30, t_push_block, t_m4),
        spv_op(32, t_ptr_pc_block, 9, t_push_block),
        spv_op(59, t_ptr_pc_block, v_push, 9),
        spv_op(32, t_ptr_in_i32, 1, t_i32),
        spv_op(59, t_ptr_in_i32, v_vert_idx, 1),
        spv_op(32, t_ptr_out_v4, 3, t_v4),
        spv_op(59, t_ptr_out_v4, v_out_color, 3),
        spv_op(32, t_ptr_pc_m4, 9, t_m4),
        spv_op(32, t_ptr_fn_arr3, 7, t_arr3_v4),
        spv_op(32, t_ptr_fn_v4, 7, t_v4),

        spv_op(43, t_i32, c_i32_0, 0),
        spv_op(43, t_f32, c_f0, encode_float(0.0)),
        spv_op(43, t_f32, c_f1, encode_float(1.0)),
        spv_op(43, t_f32, c_f05, encode_float(0.5)),
        spv_op(43, t_f32, c_fn05, encode_float(-0.5)),
        spv_op(43, t_f32, c_f02, encode_float(0.2)),
        spv_op(43, t_f32, c_f03, encode_float(0.3)),
        spv_op(43, t_f32, c_f04, encode_float(0.4)),

        spv_op(44, t_v4, c_p0, c_f0, c_fn05, c_f0, c_f1),
        spv_op(44, t_v4, c_p1, c_f05, c_f05, c_f0, c_f1),
        spv_op(44, t_v4, c_p2, c_fn05, c_f05, c_f0, c_f1),
        spv_op(44, t_arr3_v4, c_positions, c_p0, c_p1, c_p2),

        spv_op(44, t_v4, c_c0, c_f1, c_f02, c_f02, c_f1),
        spv_op(44, t_v4, c_c1, c_f02, c_f1, c_f03, c_f1),
        spv_op(44, t_v4, c_c2, c_f02, c_f04, c_f1, c_f1),
        spv_op(44, t_arr3_v4, c_colors, c_c0, c_c1, c_c2),

        spv_op(54, t_void, main_id, 0, t_fn),
        spv_op(248, lbl),
        spv_op(59, t_ptr_fn_arr3, var_pos, 7, c_positions),
        spv_op(59, t_ptr_fn_arr3, var_col, 7, c_colors),
        spv_op(65, t_ptr_pc_m4, p_mvp, v_push, c_i32_0),
        spv_op(61, t_m4, mvp_val, p_mvp),
        spv_op(61, t_i32, idx_val, v_vert_idx),
        spv_op(65, t_ptr_fn_v4, p_pos_i, var_pos, idx_val),
        spv_op(61, t_v4, pos_val, p_pos_i),
        spv_op(145, t_v4, clip_pos, mvp_val, pos_val),  # OpMatrixTimesVector
        spv_op(65, t_ptr_out_v4, p_gl_pos, v_per_vertex, c_i32_0),
        spv_op(62, p_gl_pos, clip_pos),
        spv_op(65, t_ptr_fn_v4, p_col_i, var_col, idx_val),
        spv_op(61, t_v4, col_val, p_col_i),
        spv_op(62, v_out_color, col_val),
        spv_op(253),
        spv_op(56),
    ]
    return assemble_spirv_module(52, ins)


def main():
    root = Path(__file__).resolve().parent
    shaders_dir = root / "shaders"
    shaders_dir.mkdir(exist_ok=True)
    vert_src = shaders_dir / "triangle.vert"
    frag_src = shaders_dir / "triangle.frag"
    vert_src.write_text(VERT_GLSL, encoding="utf-8")
    frag_src.write_text(FRAG_GLSL, encoding="utf-8")

    vert_spv = root / "vert.spv"
    frag_spv = root / "frag.spv"

    glslc = find_glslc()
    if glslc:
        subprocess.run([glslc, str(vert_src), "-o", str(vert_spv)], check=True)
        subprocess.run([glslc, str(frag_src), "-o", str(frag_spv)], check=True)
    else:
        vert_spv.write_bytes(build_vert_spv())
        frag_spv.write_bytes(build_frag_spv())


if __name__ == "__main__":
    main()