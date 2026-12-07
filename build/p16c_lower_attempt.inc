// Route an error value to the arm that names its variant. The caller has already
// branched to the dispatch point and stored the error in `error_slot`; this emits
// the discriminator chain and every arm body, each of which leaves control.
void TirBuilder::lower_attempt_routing(const AttemptExpr& attempt, tir::Value error_slot,
                                       tir::Value result_slot, int merge_label,
                                       tir::Function& function) {
  const bool variants_known =
      attempt.error_type().is_adt() || attempt.error_type().is_enum();
  // A plain enum is its own integer value, so its variants are compared as constants
  // of that enum type rather than through a discriminator read.
  const Type compare_type =
      attempt.error_type().is_enum() ? attempt.error_type() : Type::i32_type();

  std::vector<int> arm_labels;
  arm_labels.reserve(attempt.arms().size());
  int default_label = -1;
  for (std::size_t index = 0; index < attempt.arms().size(); ++index) {
    const int label = function.allocate_label();
    arm_labels.push_back(label);
    if (attempt.arms()[index].is_default) default_label = label;
  }

  if (variants_known) {
    // An ADT error carries its variants in a discriminator; a payload-free enum *is*
    // its variant, so the value itself is what the arms compare against.
    tir::Value error_tag = error_slot;
    if (attempt.error_type().is_adt()) {
      error_tag = function.allocate_value(Type::i32_type());
      tir::Op read_tag;
      read_tag.kind = tir::OpKind::AdtTag;
      read_tag.location = attempt.location();
      read_tag.operand = load_value(function, attempt.location(), error_slot);
      read_tag.result = error_tag;
      function.add_operation(std::move(read_tag));
    } else {
      error_tag = load_value(function, attempt.location(), error_slot);
    }

    for (std::size_t index = 0; index < attempt.arms().size(); ++index) {
      const AttemptArm& arm = attempt.arms()[index];
      if (arm.is_default || arm.resolved_tags.empty()) continue;
      // One branch per tag a variant is routed by: `error_type A OR B` sends both
      // discriminators to the same arm without building a boolean first.
      for (const int resolved : arm.resolved_tags) {
        tir::Value constant = function.allocate_value(compare_type);
        tir::Op constant_op;
        constant_op.kind = tir::OpKind::ConstantInt;
        constant_op.location = arm.location;
        constant_op.integer_value = resolved;
        constant_op.result = constant;
        function.add_operation(std::move(constant_op));

        tir::Value equal = function.allocate_value(Type::bool_type());
        tir::Op compare;
        compare.kind = tir::OpKind::Binary;
        compare.binary_op = tir::BinaryOp::Equal;
        compare.location = arm.location;
        compare.lhs = error_tag;
        compare.rhs = constant;
        compare.result = equal;
        function.add_operation(std::move(compare));

        const int next_check = function.allocate_label();
        tir::Op choose_arm;
        choose_arm.kind = tir::OpKind::BranchCond;
        choose_arm.location = arm.location;
        choose_arm.operand = equal;
        choose_arm.true_label = arm_labels[index];
        choose_arm.false_label = next_check;
        function.add_operation(std::move(choose_arm));

        tir::Op next_start;
        next_start.kind = tir::OpKind::Label;
        next_start.label_id = next_check;
        function.add_operation(std::move(next_start));
      }
    }
  }
  {
    tir::Op remainder;
    if (default_label >= 0) {
      remainder.kind = tir::OpKind::Branch;
      remainder.label_id = default_label;
    } else {
      // Exhaustiveness was checked, so no error tag reaches this point. Marking it
      // unreachable keeps the block well formed instead of falling into a merge with
      // an uninitialized result.
      remainder.kind = tir::OpKind::Unreachable;
    }
    remainder.location = attempt.location();
    function.add_operation(std::move(remainder));
  }

  for (std::size_t index = 0; index < attempt.arms().size(); ++index) {
    const AttemptArm& arm = attempt.arms()[index];
    tir::Op arm_start;
    arm_start.kind = tir::OpKind::Label;
    arm_start.label_id = arm_labels[index];
    function.add_operation(std::move(arm_start));
    if (!arm.body) {
      tir::Op leave;
      leave.kind = tir::OpKind::Branch;
      leave.location = arm.location;
      leave.label_id = merge_label;
      function.add_operation(std::move(leave));
      continue;
    }
    attempt_stack_.push_back(AttemptContext{result_slot, merge_label});
    push_scope();
    borrow_scopes_.emplace_back();
    deferred_expressions_.emplace_back();
    scopes_.back().emplace("error", error_slot);
    lower_statement(*arm.body, function);
    if (!block_terminated(function)) {
      tir::Op leave;
      leave.kind = tir::OpKind::Branch;
      leave.location = arm.location;
      leave.label_id = merge_label;
      function.add_operation(std::move(leave));
    }
    deferred_expressions_.pop_back();
    borrow_scopes_.pop_back();
    pop_scope();
    attempt_stack_.pop_back();
  }
}

// `attempt <expr>` with no handler: unwrap on success, bubble on failure. The error
// is stored into the enclosing group's slot and control jumps to its dispatch point,
// so the group's handler sees exactly the value this operation produced.
tir::Value TirBuilder::lower_attempt_bubble(const AttemptExpr& attempt,
                                            tir::Function& function) {
  const Type value_type = attempt.type();
  tir::Value subject = lower_expression(attempt.subject(), function);
  if (!subject.is_valid()) return tir::Value{};

  tir::Value slot = function.allocate_value(value_type);
  tir::Op alloca;
  alloca.kind = tir::OpKind::Alloca;
  alloca.location = attempt.location();
  alloca.slot_name = "__attempt_value";
  alloca.result = slot;
  function.add_operation(std::move(alloca));

  const int ok_label = function.allocate_label();
  const int err_label = function.allocate_label();
  const int merge_label = function.allocate_label();

  tir::Value tag = function.allocate_value(Type::i32_type());
  tir::Op read_tag;
  read_tag.kind = tir::OpKind::AdtTag;
  read_tag.location = attempt.location();
  read_tag.operand = subject;
  read_tag.result = tag;
  function.add_operation(std::move(read_tag));

  tir::Value ok_tag_value = function.allocate_value(Type::i32_type());
  tir::Op ok_constant;
  ok_constant.kind = tir::OpKind::ConstantInt;
  ok_constant.location = attempt.location();
  ok_constant.integer_value = attempt.ok_tag();
  ok_constant.result = ok_tag_value;
  function.add_operation(std::move(ok_constant));

  tir::Value is_ok = function.allocate_value(Type::bool_type());
  tir::Op compare_ok;
  compare_ok.kind = tir::OpKind::Binary;
  compare_ok.binary_op = tir::BinaryOp::Equal;
  compare_ok.location = attempt.location();
  compare_ok.lhs = tag;
  compare_ok.rhs = ok_tag_value;
  compare_ok.result = is_ok;
  function.add_operation(std::move(compare_ok));

  tir::Op choose;
  choose.kind = tir::OpKind::BranchCond;
  choose.location = attempt.location();
  choose.operand = is_ok;
  choose.true_label = ok_label;
  choose.false_label = err_label;
  function.add_operation(std::move(choose));

  tir::Op ok_start;
  ok_start.kind = tir::OpKind::Label;
  ok_start.label_id = ok_label;
  function.add_operation(std::move(ok_start));
  {
    tir::Value payload = function.allocate_value(value_type);
    tir::Op project;
    project.kind = tir::OpKind::AdtProject;
    project.location = attempt.location();
    project.operand = subject;
    project.integer_value = attempt.ok_tag();
    project.field_index = 0;
    project.result = payload;
    function.add_operation(std::move(project));

    tir::Op store;
    store.kind = tir::OpKind::Store;
    store.location = attempt.location();
    store.lhs = slot;
    store.operand = payload;
    store.result = slot;
    function.add_operation(std::move(store));

    tir::Op leave;
    leave.kind = tir::OpKind::Branch;
    leave.location = attempt.location();
    leave.label_id = merge_label;
    function.add_operation(std::move(leave));
  }

  tir::Op err_start;
  err_start.kind = tir::OpKind::Label;
  err_start.label_id = err_label;
  function.add_operation(std::move(err_start));
  if (!error_routes_.empty()) {
    const ErrorRoute route = error_routes_.back();
    int err_tag = -1;
    for (const AdtVariant& variant : attempt.subject().type().adt_variants()) {
      if (variant.name == "Err") err_tag = variant.tag;
    }
    if (err_tag >= 0) {
      tir::Value error_value = function.allocate_value(attempt.error_type());
      tir::Op project_error;
      project_error.kind = tir::OpKind::AdtProject;
      project_error.location = attempt.location();
      project_error.operand = subject;
      project_error.integer_value = err_tag;
      project_error.field_index = 0;
      project_error.result = error_value;
      function.add_operation(std::move(project_error));

      tir::Op error_store;
      error_store.kind = tir::OpKind::Store;
      error_store.location = attempt.location();
      error_store.lhs = route.error_slot;
      error_store.operand = error_value;
      error_store.result = route.error_slot;
      function.add_operation(std::move(error_store));
    }
    tir::Op bubble;
    bubble.kind = tir::OpKind::Branch;
    bubble.location = attempt.location();
    bubble.label_id = route.dispatch_label;
    function.add_operation(std::move(bubble));
  }

  tir::Op merge;
  merge.kind = tir::OpKind::Label;
  merge.label_id = merge_label;
  function.add_operation(std::move(merge));
  return load_value(function, attempt.location(), slot);
}

// `attempt { ... } fetch_error { ... }`. Every `attempt <expr>` in the body lands on
// the dispatch point with its error already stored; the arms recover through
// `resolve` or `fallback`, both of which write the one result slot.
tir::Value TirBuilder::lower_attempt_grouped(const AttemptExpr& attempt,
                                             tir::Function& function) {
  const Type result_type = attempt.type();
  const bool has_value = result_type.is_valid() && !result_type.is_void();

  tir::Value result_slot;
  if (has_value) {
    result_slot = function.allocate_value(result_type);
    tir::Op alloca;
    alloca.kind = tir::OpKind::Alloca;
    alloca.location = attempt.location();
    alloca.slot_name = "__attempt_result";
    alloca.result = result_slot;
    function.add_operation(std::move(alloca));
  }

  tir::Value error_slot = function.allocate_value(attempt.error_type());
  tir::Op error_alloca;
  error_alloca.kind = tir::OpKind::Alloca;
  error_alloca.location = attempt.location();
  error_alloca.slot_name = "error";
  error_alloca.result = error_slot;
  function.add_operation(std::move(error_alloca));

  const int merge_label = function.allocate_label();
  const int dispatch_label = function.allocate_label();

  error_routes_.push_back(ErrorRoute{error_slot, dispatch_label});
  attempt_stack_.push_back(AttemptContext{result_slot, merge_label});
  lower_block(attempt.body(), function);
  if (!block_terminated(function)) {
    tir::Op leave;
    leave.kind = tir::OpKind::Branch;
    leave.location = attempt.location();
    leave.label_id = merge_label;
    function.add_operation(std::move(leave));
  }
  attempt_stack_.pop_back();
  error_routes_.pop_back();

  tir::Op dispatch;
  dispatch.kind = tir::OpKind::Label;
  dispatch.label_id = dispatch_label;
  function.add_operation(std::move(dispatch));
  lower_attempt_routing(attempt, error_slot, result_slot, merge_label, function);

  tir::Op merge;
  merge.kind = tir::OpKind::Label;
  merge.label_id = merge_label;
  function.add_operation(std::move(merge));
  if (!has_value) return tir::Value{};
  return load_value(function, attempt.location(), result_slot);
}

// `attempt <expr> fetch_error { ... }`: one Result resolved where it is written.
tir::Value TirBuilder::lower_attempt(const AttemptExpr& attempt,
                                     tir::Function& function) {
  if (attempt.form() == AttemptForm::Grouped)
    return lower_attempt_grouped(attempt, function);
  if (attempt.form() == AttemptForm::Bubble)
    return lower_attempt_bubble(attempt, function);

  const Type value_type = attempt.type();
  tir::Value subject = lower_expression(attempt.subject(), function);
  if (!subject.is_valid()) return tir::Value{};

  tir::Value slot = function.allocate_value(value_type);
  tir::Op alloca;
  alloca.kind = tir::OpKind::Alloca;
  alloca.location = attempt.location();
  alloca.slot_name = "__attempt_result";
  alloca.result = slot;
  function.add_operation(std::move(alloca));

  const int merge_label = function.allocate_label();
  const int ok_label = function.allocate_label();
  const int err_label = function.allocate_label();

  // Is the Result the success variant?
  tir::Value tag = function.allocate_value(Type::i32_type());
  tir::Op read_tag;
  read_tag.kind = tir::OpKind::AdtTag;
  read_tag.location = attempt.location();
  read_tag.operand = subject;
  read_tag.result = tag;
  function.add_operation(std::move(read_tag));

  tir::Value ok_tag_value = function.allocate_value(Type::i32_type());
  tir::Op ok_constant;
  ok_constant.kind = tir::OpKind::ConstantInt;
  ok_constant.location = attempt.location();
  ok_constant.integer_value = attempt.ok_tag();
  ok_constant.result = ok_tag_value;
  function.add_operation(std::move(ok_constant));

  tir::Value is_ok = function.allocate_value(Type::bool_type());
  tir::Op compare_ok;
  compare_ok.kind = tir::OpKind::Binary;
  compare_ok.binary_op = tir::BinaryOp::Equal;
  compare_ok.location = attempt.location();
  compare_ok.lhs = tag;
  compare_ok.rhs = ok_tag_value;
  compare_ok.result = is_ok;
  function.add_operation(std::move(compare_ok));

  tir::Op choose;
  choose.kind = tir::OpKind::BranchCond;
  choose.location = attempt.location();
  choose.operand = is_ok;
  choose.true_label = ok_label;
  choose.false_label = err_label;
  function.add_operation(std::move(choose));

  // Success: the payload is the value this expression produces.
  tir::Op ok_start;
  ok_start.kind = tir::OpKind::Label;
  ok_start.label_id = ok_label;
  function.add_operation(std::move(ok_start));
  {
    tir::Value payload = function.allocate_value(value_type);
    tir::Op project;
    project.kind = tir::OpKind::AdtProject;
    project.location = attempt.location();
    project.operand = subject;
    project.integer_value = attempt.ok_tag();
    project.field_index = 0;
    project.result = payload;
    function.add_operation(std::move(project));

    tir::Op store;
    store.kind = tir::OpKind::Store;
    store.location = attempt.location();
    store.lhs = slot;
    store.operand = payload;
    store.result = slot;
    function.add_operation(std::move(store));

    tir::Op leave;
    leave.kind = tir::OpKind::Branch;
    leave.location = attempt.location();
    leave.label_id = merge_label;
    function.add_operation(std::move(leave));
  }

  // Failure: store the error value, then route it to the arm that names it.
  tir::Op err_start;
  err_start.kind = tir::OpKind::Label;
  err_start.label_id = err_label;
  function.add_operation(std::move(err_start));

  int err_tag = -1;
  for (const AdtVariant& variant : attempt.subject().type().adt_variants()) {
    if (variant.name == "Err") err_tag = variant.tag;
  }
  tir::Value error_slot = function.allocate_value(attempt.error_type());
  tir::Op error_alloca;
  error_alloca.kind = tir::OpKind::Alloca;
  error_alloca.location = attempt.location();
  error_alloca.slot_name = "error";
  error_alloca.result = error_slot;
  function.add_operation(std::move(error_alloca));
  if (err_tag >= 0) {
    tir::Value error_value = function.allocate_value(attempt.error_type());
    tir::Op project_error;
    project_error.kind = tir::OpKind::AdtProject;
    project_error.location = attempt.location();
    project_error.operand = subject;
    project_error.integer_value = err_tag;
    project_error.field_index = 0;
    project_error.result = error_value;
    function.add_operation(std::move(project_error));

    tir::Op error_store;
    error_store.kind = tir::OpKind::Store;
    error_store.location = attempt.location();
    error_store.lhs = error_slot;
    error_store.operand = error_value;
    error_store.result = error_slot;
    function.add_operation(std::move(error_store));
  }

  lower_attempt_routing(attempt, error_slot, slot, merge_label, function);

  tir::Op merge;
  merge.kind = tir::OpKind::Label;
  merge.label_id = merge_label;
  function.add_operation(std::move(merge));
  return load_value(function, attempt.location(), slot);
}

