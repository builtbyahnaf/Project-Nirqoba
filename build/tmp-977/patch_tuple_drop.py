import pathlib

B = pathlib.Path("compiler/lib/TIR/Builder.cpp")
s = B.read_text()

old = """      tir::Value result = function.allocate_value(tup_type);
      tir::Op pack;
      pack.kind = tir::OpKind::AggregatePack;
      pack.location = tup.location();
      pack.aggregate_elements = std::move(elem_vals);
      pack.result = result;
      function.add_operation(std::move(pack));
      return result;
"""
new = """      tir::Value result = function.allocate_value(tup_type);
      tir::Op pack;
      pack.kind = tir::OpKind::AggregatePack;
      pack.location = tup.location();
      pack.aggregate_elements = std::move(elem_vals);
      pack.result = result;
      // An owning element becomes the tuple's responsibility the same way a
      // struct field does: the pack carries the release its position needs, so
      // destroying the tuple frees what it holds and a reassignment drops the
      // value it replaces.
      if (tup_type.is_tuple()) {
        const std::vector<Type> element_types = tup_type.tuple_elements();
        for (std::size_t i = 0;
             i < tup.elements().size() && i < pack.aggregate_elements.size();
             ++i) {
          const Type element_type = i < element_types.size()
                                        ? element_types[i]
                                        : pack.aggregate_elements[i].type;
          std::string release;
          if (!managed_field_release(element_type, function,
                                     pack.aggregate_elements[i], release))
            continue;
          // A named owner moves into the element: its own cleanup stands down so
          // the tuple's teardown is the only one that releases it.
          const Expr& element = *tup.elements()[i];
          if (element.kind() == Expr::Kind::Name) {
            const tir::Value source =
                lookup_slot(static_cast<const NameExpr&>(element).name());
            if (source.is_valid()) suppress_automatic_cleanup(source);
          }
          pack.release_fields.push_back(static_cast<int>(i));
          pack.release_callees.push_back(std::move(release));
        }
      }
      function.add_operation(std::move(pack));
      return result;
"""
if old not in s:
    raise SystemExit("tuple pack marker missing")
B.write_text(s.replace(old, new, 1), newline="\n")
print("tuple drop metadata added")
