// Monomorphization support: turning a generic function declaration into the
// concrete function one call site is written for.
//
// A generic declaration is checked once per instantiation and never on its own:
// its parameters are type variables, so the AST it holds names types the program
// cannot lay out. Instantiation therefore copies the declaration's body, replaces
// every type variable with the concrete type the call site named, and hands the
// copy back to the ordinary checker and lowering pipeline. Because the copy holds
// no type variables, lifetimes, CDMM drop walks, ownership handoff and dispatch
// are computed by the same code paths a hand-written function goes through: a
// generic function is not a second class of function, it is a template for
// ordinary ones.
#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "nirqoba/Common/Type.h"
#include "nirqoba/Frontend/Ast.h"

namespace nirq {

// The concrete type each type variable of one declaration stands for.
using TypeSubstitution = std::unordered_map<std::string, Type>;
// The compile-time integer value each value parameter of one declaration stands
// for (`const N: int`). Values are substituted into expressions and into the
// symbolic lengths of fixed arrays such as `T[N]`.
using ValueSubstitution = std::unordered_map<std::string, long long>;

// Replaces every type variable named by `substitution` with its concrete type,
// through pointers, arrays, containers, tuples, function types and generic
// arguments. A type variable is spelled as a bare named type (`T`), which is what
// the parser produces for an identifier that is not a keyword at that point.
Type substitute_type_variables(const Type& type, const TypeSubstitution& substitution);
Type substitute_type_variables(const Type& type, const TypeSubstitution& substitution,
                               const ValueSubstitution& value_substitution);

// Copies `source` as an ordinary function named `instance_name`: parameters,
// return type, local annotations, casts, constructed aggregates, closure
// signatures and pattern bindings are rewritten with `substitution`. The copy
// carries no type parameters and no bounds - it is concrete - and keeps the
// source's ownership qualifiers, so `owned ptr T` becomes `owned ptr S` and the
// generated drop walk releases an `S` rather than a type variable.
std::unique_ptr<FunctionDecl> instantiate_generic_function(
    const FunctionDecl& source, std::string instance_name,
    const TypeSubstitution& substitution);
std::unique_ptr<FunctionDecl> instantiate_generic_function(
    const FunctionDecl& source, std::string instance_name,
    const TypeSubstitution& substitution,
    const ValueSubstitution& value_substitution);

}  // namespace nirq
