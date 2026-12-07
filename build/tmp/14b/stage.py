import sys
stage = sys.argv[1]

def rd(p):
    with open(p, newline="") as f:
        return f.read().replace("\r\n", "\n")

def wr(p, s):
    with open(p, "w", newline="") as f:
        f.write(s.replace("\n", "\r\n"))

tc = rd("build/tmp/14b/final_tc.cpp")

STR_BLOCK = """    // Text crosses the boundary as itself. A Nirqoba string is one null-terminated
    // buffer, which is exactly what a C `char*` parameter reads, so a byte-pointer
    // parameter borrows the buffer: nothing transfers, nothing is freed, and the
    // string stays valid for the process lifetime.
    const Type text_element =
        parameter_type.is_pointer() ? parameter_type.element_type() : Type::error();
    const bool byte_element =
        (text_element.is_integer() && text_element.bit_width() == 8) ||
        text_element.is_char();
    const bool text_to_byte_pointer =
        byte_element && argument_type.is_string();
    if (text_to_byte_pointer) {
      const_cast<Expr&>(argument).set_ownership(ValueOwnership::Borrowed);
      continue;
    }

"""

ABS_BLOCK = """    // Integer absolute value is exact and needs no float round trip, so `abs`
    // keeps its argument's integer type. The transcendental and rounding
    // functions are float operations by definition and stay f64.
    if (fn_name == "abs" && arg_type.is_valid() && arg_type.is_integer())
      return arg_type;
"""

if stage == "1":
    assert STR_BLOCK in tc and ABS_BLOCK in tc
    tc = tc.replace(STR_BLOCK, "").replace(ABS_BLOCK, "")
elif stage == "2":
    assert STR_BLOCK in tc
    tc = tc.replace(STR_BLOCK, "")
wr("compiler/lib/Sema/TypeChecker.cpp", tc)
print("stage", stage, "written")
