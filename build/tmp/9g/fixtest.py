import io

p = "tests/unit/lifetime_analysis_test.cpp"
raw = io.open(p, encoding="utf-8", newline="").read()
s = raw.replace("\r\n", "\n")

old = (
    "  // Storage with a release of its own cannot: an arena frees in bulk, so nothing\n"
    "  // here may need a destructor or a collector root.\n"
    "  ASSERT_FALSE(tir::is_arena_eligible_payload(Type::string_type()));\n"
    "  ASSERT_FALSE(tir::is_arena_eligible_payload(Type::owned_string_type()));\n"
    "  ASSERT_FALSE(tir::is_arena_eligible_payload(\n"
    "      Type::dynamic_array_type(Type::int_type())));\n"
)
new = (
    "  // Owned text and a dynamic container are hybrid: they own storage, and the\n"
    "  // arena records a field teardown when it allocates, so the chunk's release\n"
    "  // reclaims the field's buffer before it reclaims the chunk.\n"
    "  ASSERT_TRUE(tir::is_arena_eligible_payload(Type::owned_string_type()));\n"
    "  ASSERT_TRUE(tir::is_arena_eligible_payload(\n"
    "      Type::dynamic_array_type(Type::int_type())));\n"
    "  ASSERT_TRUE(tir::is_arena_eligible_payload(Type::struct_type(\n"
    "      \"AstNode\", {{\"name\", Type::owned_string_type()},\n"
    "                  {\"next\", Type::pointer_type(Type::struct_type(\"AstNode\"))}})));\n"
    "  // A bare `string` is a view of someone else's buffer, so it stays out.\n"
    "  ASSERT_FALSE(tir::is_arena_eligible_payload(Type::string_type()));\n"
)
assert s.count(old) == 1, ("a", s.count(old))
s = s.replace(old, new)

old2 = (
    "  ASSERT_FALSE(tir::is_arena_eligible_payload(Type::struct_type(\n"
    "      \"Text\", {{\"name\", Type::owned_string_type()}})));\n"
)
new2 = (
    "  ASSERT_FALSE(tir::is_arena_eligible_payload(Type::struct_type(\n"
    "      \"Columns\", {{\"rows\", Type::owned_array_type(Type::int_type())}})));\n"
)
assert s.count(old2) == 1, ("b", s.count(old2))
s = s.replace(old2, new2)

old3 = (
    "  ASSERT_FALSE(tir::is_arena_eligible_payload(Type::struct_type(\n"
    "      \"Nodes\", {{\"items\", Type::dynamic_array_type(Type::int_type())}})));\n"
)
assert s.count(old3) == 1, ("c", s.count(old3))
s = s.replace(old3, "")

io.open(p, "w", encoding="utf-8", newline="").write(s.replace("\n", "\r\n"))
print("test updated")
