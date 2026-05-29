#pragma once

#include "parse.hpp"

#include <string>
#include <vector>

namespace axiom {

enum class TypeKind {
    Unknown,
    Void,
    Any,
    Function,
    Integer,
    Float,
    Number,
    Boolean,
    Character,
    String,
    Null,
    List,
    Tuple,
    Map,
    Set,
    Vector,
    Matrix,
    Error,
    XML,
    JSON,
    YAML,
    CSV,
    Union,
    Interface,
    Struct,
};

struct Type {
    TypeKind kind = TypeKind::Unknown;
    std::string name;
    std::vector<Type> arguments;
    bool optional = false;

    static Type unknown();
    static Type any();
    static Type void_type();
    static Type function();
    static Type primitive(TypeKind kind);
    static Type struct_type(std::string name);
    static Type list(Type element = Type::any());
    static Type tuple(std::vector<Type> elements);
    static Type map(Type key = Type::primitive(TypeKind::String), Type value = Type::any());
    static Type set(Type element = Type::any());
    static Type vector();
    static Type matrix();
    static Type error();
    static Type union_type(std::vector<Type> members);
};

Type type_from_ref(const TypeRef& ref);
std::string type_to_string(const Type& type);
std::string type_to_bytecode_name(const Type& type);
bool is_numeric(const Type& type);
bool is_assignable(const Type& target, const Type& value);
Type common_numeric_type(const Type& lhs, const Type& rhs);

} // namespace axiom
