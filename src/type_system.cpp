#include "type_system.hpp"

#include <algorithm>
#include <cctype>

namespace axiom {

namespace {

std::string lower_ascii(std::string value) {
    std::ranges::transform(value, value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

} // namespace

Type Type::unknown() {
    return Type{TypeKind::Unknown, "Unknown"};
}

Type Type::any() {
    return Type{TypeKind::Any, "Any"};
}

Type Type::function() {
    return Type{TypeKind::Function, "Fn"};
}

Type Type::void_type() {
    return Type{TypeKind::Void, "Void"};
}

Type Type::primitive(TypeKind kind) {
    switch (kind) {
        case TypeKind::Integer: return Type{kind, "Integer"};
        case TypeKind::Float: return Type{kind, "Float"};
        case TypeKind::Number: return Type{kind, "Number"};
        case TypeKind::Boolean: return Type{kind, "Boolean"};
        case TypeKind::Character: return Type{kind, "Char"};
        case TypeKind::String: return Type{kind, "String"};
        case TypeKind::Null: return Type{kind, "Null"};
        case TypeKind::XML: return Type{kind, "XML"};
        case TypeKind::JSON: return Type{kind, "JSON"};
        case TypeKind::YAML: return Type{kind, "YAML"};
        case TypeKind::CSV: return Type{kind, "CSV"};
        default: return Type::unknown();
    }
}

Type Type::struct_type(std::string name) {
    return Type{TypeKind::Struct, std::move(name)};
}

Type Type::list(Type element) {
    Type out{TypeKind::List, "List"};
    out.arguments.push_back(std::move(element));
    return out;
}

Type Type::tuple(std::vector<Type> elements) {
    Type out{TypeKind::Tuple, "Tuple"};
    out.arguments = std::move(elements);
    return out;
}

Type Type::map(Type key, Type value) {
    Type out{TypeKind::Map, "Map"};
    out.arguments.push_back(std::move(key));
    out.arguments.push_back(std::move(value));
    return out;
}

Type Type::set(Type element) {
    Type out{TypeKind::Set, "Set"};
    out.arguments.push_back(std::move(element));
    return out;
}

Type Type::vector() {
    return Type{TypeKind::Vector, "Vector"};
}

Type Type::matrix() {
    return Type{TypeKind::Matrix, "Matrix"};
}

Type Type::error() {
    return Type{TypeKind::Error, "Error"};
}

Type Type::union_type(std::vector<Type> members) {
    Type out{TypeKind::Union, "Union"};
    out.arguments = std::move(members);
    return out;
}

Type type_from_ref(const TypeRef& ref) {
    if (!ref.union_members.empty()) {
        std::vector<Type> members;
        members.reserve(ref.union_members.size());
        for (const TypeRef& member_ref : ref.union_members) {
            members.push_back(type_from_ref(member_ref));
        }
        Type type = Type::union_type(std::move(members));
        type.optional = ref.optional;
        return type;
    }

    if (ref.bracketed) {
        std::vector<Type> elements;
        elements.reserve(ref.generic_arguments.size());
        for (const TypeRef& element_ref : ref.generic_arguments) {
            elements.push_back(type_from_ref(element_ref));
        }
        Type type = Type::tuple(std::move(elements));
        type.optional = ref.optional;
        return type;
    }

    const std::string lowered = lower_ascii(ref.name);
    Type type;
    if (lowered == "int" || lowered == "integer") {
        type = Type::primitive(TypeKind::Integer);
    } else if (lowered == "float" || lowered == "double") {
        type = Type::primitive(TypeKind::Float);
    } else if (lowered == "number") {
        type = Type::primitive(TypeKind::Number);
    } else if (lowered == "bool" || lowered == "boolean") {
        type = Type::primitive(TypeKind::Boolean);
    } else if (lowered == "char" || lowered == "character") {
        type = Type::primitive(TypeKind::Character);
    } else if (lowered == "str" || lowered == "string") {
        type = Type::primitive(TypeKind::String);
    } else if (lowered == "null") {
        type = Type::primitive(TypeKind::Null);
    } else if (lowered == "void") {
        type = Type::void_type();
    } else if (lowered == "fn" || lowered == "function" || lowered == "callable") {
        type = Type::function();
    } else if (lowered == "any") {
        type = Type::any();
    } else if (lowered == "list" || lowered == "array") {
        type = Type::list(ref.generic_arguments.empty() ? Type::any() : type_from_ref(ref.generic_arguments.front()));
    } else if (lowered == "map" || lowered == "dict" || lowered == "dictionary") {
        Type key = ref.generic_arguments.empty() ? Type::primitive(TypeKind::String) : type_from_ref(ref.generic_arguments.front());
        Type value = ref.generic_arguments.size() < 2 ? Type::any() : type_from_ref(ref.generic_arguments[1]);
        type = Type::map(key, value);
    } else if (lowered == "set") {
        type = Type::set(ref.generic_arguments.empty() ? Type::any() : type_from_ref(ref.generic_arguments.front()));
    } else if (lowered == "vec" || lowered == "vector") {
        type = Type::vector();
    } else if (lowered == "mat" || lowered == "matrix") {
        type = Type::matrix();
    } else if (lowered == "error" || lowered == "exception") {
        type = Type::error();
    } else if (lowered == "xml" || lowered == "html") {
        type = Type::primitive(TypeKind::XML);
    } else if (lowered == "json") {
        type = Type::primitive(TypeKind::JSON);
    } else if (lowered == "yaml" || lowered == "yml") {
        type = Type::primitive(TypeKind::YAML);
    } else if (lowered == "csv") {
        type = Type::primitive(TypeKind::CSV);
    } else {
        type = Type::struct_type(ref.name);
    }
    type.optional = ref.optional;
    return type;
}

std::string type_to_string(const Type& type) {
    if (type.kind == TypeKind::Union) {
        std::string out;
        for (std::size_t i = 0; i < type.arguments.size(); i++) {
            if (i > 0) {
                out += " | ";
            }
            out += type_to_string(type.arguments[i]);
        }
        return out.empty() ? "Unknown" : out;
    }
    if (type.kind == TypeKind::List && !type.arguments.empty()) {
        return "List<" + type_to_string(type.arguments.front()) + ">";
    }
    if (type.kind == TypeKind::Tuple) {
        std::string out = "[";
        for (std::size_t i = 0; i < type.arguments.size(); i++) {
            if (i > 0) {
                out += ", ";
            }
            out += type_to_string(type.arguments[i]);
        }
        out += "]";
        return out;
    }
    if (type.kind == TypeKind::Map && type.arguments.size() >= 2) {
        return "Map<" + type_to_string(type.arguments[0]) + ", " + type_to_string(type.arguments[1]) + ">";
    }
    if (type.kind == TypeKind::Set && !type.arguments.empty()) {
        return "Set<" + type_to_string(type.arguments.front()) + ">";
    }
    return type.name.empty() ? "Unknown" : type.name;
}

std::string type_to_bytecode_name(const Type& type) {
    switch (type.kind) {
        case TypeKind::Integer: return "Integer";
        case TypeKind::Float: return "Float";
        case TypeKind::Number: return "Any";
        case TypeKind::Boolean: return "Boolean";
        case TypeKind::Character: return "Char";
        case TypeKind::String: return "String";
        case TypeKind::Null: return "Null";
        case TypeKind::List: return "List";
        case TypeKind::Tuple: return "List";
        case TypeKind::Map: return "Map";
        case TypeKind::Set: return "Set";
        case TypeKind::Vector: return "Vector";
        case TypeKind::Matrix: return "Matrix";
        case TypeKind::Error: return "Error";
        case TypeKind::XML: return "String";
        case TypeKind::JSON: return "Any";
        case TypeKind::YAML: return "String";
        case TypeKind::CSV: return "String";
        case TypeKind::Union: return "Any";
        case TypeKind::Function: return "Any";
        case TypeKind::Interface:
            return type.name;
        case TypeKind::Any:
        case TypeKind::Unknown:
            return "Any";
        case TypeKind::Struct:
            return type.name;
        case TypeKind::Void:
            return "Null";
    }
    return "Any";
}

bool is_numeric(const Type& type) {
    return type.kind == TypeKind::Integer ||
           type.kind == TypeKind::Float ||
           type.kind == TypeKind::Number ||
           type.kind == TypeKind::Unknown;
}

bool is_assignable(const Type& target, const Type& value) {
    if (target.kind == TypeKind::Unknown || value.kind == TypeKind::Unknown ||
        target.kind == TypeKind::Any || value.kind == TypeKind::Any || value.kind == TypeKind::Null) {
        return true;
    }
    if (target.kind == TypeKind::Function || value.kind == TypeKind::Function) {
        return target.kind == value.kind;
    }
    if (target.kind == TypeKind::Union) {
        return std::ranges::any_of(target.arguments, [&](const Type& member) {
            return is_assignable(member, value);
        });
    }
    if (value.kind == TypeKind::Union) {
        return std::ranges::all_of(value.arguments, [&](const Type& member) {
            return is_assignable(target, member);
        });
    }
    if (target.optional && value.kind == TypeKind::Null) {
        return true;
    }
    if (target.kind == TypeKind::Float && value.kind == TypeKind::Integer) {
        return true;
    }
    if (target.kind == TypeKind::Number) {
        return is_numeric(value);
    }
    if ((target.kind == TypeKind::XML || target.kind == TypeKind::YAML || target.kind == TypeKind::CSV) &&
        value.kind == TypeKind::String) {
        return true;
    }
    if (target.kind == TypeKind::JSON &&
        (value.kind == TypeKind::Map || value.kind == TypeKind::List ||
         value.kind == TypeKind::Tuple || value.kind == TypeKind::String)) {
        return true;
    }
    if ((target.kind == TypeKind::Float || target.kind == TypeKind::Integer) && value.kind == TypeKind::Number) {
        return true;
    }
    if (target.kind == TypeKind::List && value.kind == TypeKind::Tuple) {
        if (target.arguments.empty()) {
            return true;
        }
        return std::ranges::all_of(value.arguments, [&](const Type& element) {
            return is_assignable(target.arguments.front(), element);
        });
    }
    if (target.kind == TypeKind::Tuple && value.kind == TypeKind::Tuple) {
        if (target.arguments.size() != value.arguments.size()) {
            return false;
        }
        for (std::size_t i = 0; i < target.arguments.size(); i++) {
            if (!is_assignable(target.arguments[i], value.arguments[i])) {
                return false;
            }
        }
        return true;
    }
    if (target.kind != value.kind) {
        return false;
    }
    if (target.kind == TypeKind::List && !target.arguments.empty() && !value.arguments.empty()) {
        return is_assignable(target.arguments.front(), value.arguments.front());
    }
    if (target.kind == TypeKind::Set && !target.arguments.empty() && !value.arguments.empty()) {
        return is_assignable(target.arguments.front(), value.arguments.front());
    }
    if (target.kind == TypeKind::Map && !target.arguments.empty() && !value.arguments.empty()) {
        if (target.arguments.size() < 2 || value.arguments.size() < 2) {
            return true;
        }
        return is_assignable(target.arguments[0], value.arguments[0]) &&
               is_assignable(target.arguments[1], value.arguments[1]);
    }
    if (target.kind == TypeKind::Struct) {
        return target.name == value.name;
    }
    return true;
}

Type common_numeric_type(const Type& lhs, const Type& rhs) {
    if (lhs.kind == TypeKind::Number || rhs.kind == TypeKind::Number) {
        return Type::primitive(TypeKind::Number);
    }
    if (lhs.kind == TypeKind::Float || rhs.kind == TypeKind::Float) {
        return Type::primitive(TypeKind::Float);
    }
    if (lhs.kind == TypeKind::Integer && rhs.kind == TypeKind::Integer) {
        return Type::primitive(TypeKind::Integer);
    }
    return Type::primitive(TypeKind::Float);
}

} // namespace axiom
