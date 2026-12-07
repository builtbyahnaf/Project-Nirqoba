import io

p = "compiler/lib/Lowering/TirToMlir.cpp"
s = io.open(p, encoding="utf-8", newline="").read()
old = ("    if (!handle || !object || !payload.is_struct()) return;\r\n"
       "    const auto found = payload_field_releases_.find(payload.struct_name());")
new = ("    std::fprintf(stderr, \"DBG hook name=[%s] map=%zu\\n\",\r\n"
       "                 payload.struct_name().c_str(), payload_field_releases_.size());\r\n"
       "    for (const auto& entry : payload_field_releases_)\r\n"
       "      std::fprintf(stderr, \"DBG   key=[%s] fields=%zu\\n\", entry.first.c_str(),\r\n"
       "                   entry.second.fields.size());\r\n"
       + old)
assert s.count(old) == 1, s.count(old)
io.open(p, "w", encoding="utf-8", newline="").write(s.replace(old, new))
print("probe3 added")
