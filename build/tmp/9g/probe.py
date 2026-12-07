import io

p = "compiler/lib/TIR/Builder.cpp"
s = io.open(p, encoding="utf-8", newline="").read()
old = "      pack.slot_name = si.struct_name();\r\n      pack.result = result;"
new = ("      pack.slot_name = si.struct_name();\r\n      pack.result = result;\r\n"
       "      std::fprintf(stderr, \"DBG pack name=[%s] releases=%zu elem=%zu\\n\",\r\n"
       "                   si.struct_name().c_str(), pack.release_fields.size(),\r\n"
       "                   pack.aggregate_elements.size());")
assert s.count(old) == 1, s.count(old)
io.open(p, "w", encoding="utf-8", newline="").write(s.replace(old, new))
print("probe added")
