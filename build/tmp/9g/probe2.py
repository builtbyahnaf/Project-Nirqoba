import io

p = "compiler/lib/TIR/Builder.cpp"
s = io.open(p, encoding="utf-8", newline="").read()
old = ("      std::fprintf(stderr, \"DBG pack name=[%s] releases=%zu elem=%zu\\n\",\r\n"
       "                   si.struct_name().c_str(), pack.release_fields.size(),\r\n"
       "                   pack.aggregate_elements.size());")
new = old + ("\r\n      for (const tir::Value& element : pack.aggregate_elements)\r\n"
             "        std::fprintf(stderr, \"DBG   element type=[%s] owned_string=%d dyn=%d\\n\",\r\n"
             "                     element.type.to_string().c_str(),\r\n"
             "                     element.type.is_owned_string() ? 1 : 0,\r\n"
             "                     element.type.is_dynamic_array() ? 1 : 0);")
assert s.count(old) == 1, s.count(old)
io.open(p, "w", encoding="utf-8", newline="").write(s.replace(old, new))
print("probe2 added")
