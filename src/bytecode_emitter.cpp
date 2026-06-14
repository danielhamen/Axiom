#include "bytecode_emitter.hpp"

#include "bytecode_ops.hpp"

#include <algorithm>
#include <cctype>
#include <functional>
#include <optional>
#include <set>
#include <sstream>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace axiom {

namespace {

struct Binding {
    std::size_t slot = 0;
    Type type = Type::unknown();
    bool immutable = false;
    std::string callable_target;
    bool omit_dir = false;
};

struct FunctionContext {
    IrFunction function;
    std::size_t next_slot = 0;
    std::size_t next_label = 0;
    std::optional<SourceRange> current_source_range;
    std::vector<std::unordered_map<std::string, Binding>> scopes{{}};
    std::unordered_map<std::string, std::size_t> struct_def_slots;
    std::unordered_map<std::string, std::size_t> interface_def_slots;
    std::unordered_map<std::string, std::size_t> namespace_slots;
    struct LoopControl {
        std::string continue_label;
        std::string break_label;
        std::optional<std::size_t> break_flag_slot;
    };
    std::vector<LoopControl> loop_labels;
};

std::string slot(std::size_t index) {
    return "$" + std::to_string(index);
}

std::string integer_immediate(std::int64_t value) {
    return "#" + std::to_string(value);
}

std::string escape_string(const std::string& value) {
    std::string out;
    for (char ch : value) {
        switch (ch) {
            case '\\': out += "\\\\"; break;
            case '"': out += "\\\""; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out += ch; break;
        }
    }
    return out;
}

std::string string_immediate(const std::string& value) {
    return "#~\"" + escape_string(value) + "\"";
}

std::string char_immediate(const std::string& value) {
    std::string out = "#'";
    for (char ch : value) {
        switch (ch) {
            case '\\': out += "\\\\"; break;
            case '\'': out += "\\'"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out += ch; break;
        }
    }
    out += "'";
    return out;
}

IrDocumentation to_ir_documentation(const Documentation& documentation) {
    IrDocumentation out;
    out.summary = documentation.summary;
    out.details = documentation.details;
    for (const DocumentationTag& tag : documentation.tags) {
        out.tags.push_back(IrDocumentationTag{
            tag.name,
            tag.subject,
            tag.type,
            tag.text,
        });
    }
    return out;
}

std::string upper_ascii(std::string value) {
    std::ranges::transform(value, value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::toupper(ch));
    });
    return value;
}

std::string emitted_qualified_name(std::string name) {
    for (char& ch : name) {
        if (ch == '.') {
            ch = '_';
        }
    }
    return name == "main" ? "axiom_user_main" : name;
}

std::string first_path_segment(const std::string& name) {
    const std::size_t dot = name.find('.');
    return dot == std::string::npos ? name : name.substr(0, dot);
}

std::string path_after_first_segment(const std::string& name) {
    const std::size_t dot = name.find('.');
    return dot == std::string::npos ? "" : name.substr(dot + 1);
}

std::string visibility_name(Visibility visibility) {
    switch (visibility) {
        case Visibility::Private: return "private";
        case Visibility::Protected: return "protected";
        case Visibility::Public: return "public";
    }
    return "public";
}

    std::optional<std::string> extension_namespace_for_type(const Type& type) {
        switch (type.kind) {
        case TypeKind::Any: return std::string("Types");
        case TypeKind::Integer: return std::string("Int");
        case TypeKind::Float: return std::string("Float");
        case TypeKind::Boolean: return std::string("Bool");
        case TypeKind::Character: return std::string("Char");
        case TypeKind::String: return std::string("String");
        case TypeKind::List: return std::string("List");
        case TypeKind::Tuple: return std::string("List");
        case TypeKind::Map: return std::string("Map");
        case TypeKind::Set: return std::string("Set");
        case TypeKind::Vector: return std::string("Vector");
        case TypeKind::Matrix: return std::string("Matrix");
        case TypeKind::Error: return std::string("Error");
        case TypeKind::XML: return std::string("XML");
        case TypeKind::JSON: return std::string("JSON");
        case TypeKind::YAML: return std::string("YAML");
        case TypeKind::CSV: return std::string("CSV");
        default: return std::nullopt;
    }
}

bool can_call_without_arguments(const Symbol& symbol) {
    for (const ParameterSymbol& parameter : symbol.parameters) {
        if (parameter.name == "self") {
            continue;
        }
        if (!parameter.has_default) {
            return false;
        }
    }
    return true;
}

std::optional<std::string> io_callable_target(const std::string& name) {
    return (name == "IO.Out.print" ||
            name == "IO.Out.printLn" ||
            name == "IO.Out.println" ||
            name == "IO.In.readFile" ||
            name == "IO.In.fileExists" ||
            name == "IO.In.readJson" ||
            name == "IO.In.parseJson" ||
            name == "IO.Out.writeFile" ||
            name == "IO.Out.appendFile" ||
            name == "IO.Out.deleteFile" ||
            name == "IO.Out.writeJson" ||
            name == "IO.Out.toJson" ||
            name == "IO.timeNow" ||
            name == "IO.sleep" ||
            name == "System.out.print" ||
            name == "System.out.printLn")
               ? std::optional<std::string>(name)
               : std::nullopt;
}

std::string operator_emitted_name(const std::string& name) {
    if (name == "==") return "op_eq";
    if (name == "!=") return "op_neq";
    if (name == "<") return "op_lt";
    if (name == "<=") return "op_lte";
    if (name == ">") return "op_gt";
    if (name == ">=") return "op_gte";
    if (name == "+") return "op_add";
    if (name == "-") return "op_sub";
    if (name == "*") return "op_mul";
    if (name == "/") return "op_div";
    if (name == "%") return "op_mod";
    if (name == "in" || name == ":") return "op_in";
    return name;
}

bool has_decorator(const std::vector<Decorator>& decorators, const std::string& name) {
    for (const Decorator& decorator : decorators) {
        if (decorator.name == name) {
            return true;
        }
    }
    return false;
}

bool is_mutating_extension_method(TypeKind kind, const std::string& method) {
    switch (kind) {
        case TypeKind::List:
        case TypeKind::Tuple:
            return method == "push" || method == "pop" || method == "fill" ||
                   method == "insert" || method == "erase" || method == "clear" ||
                   method == "reverse" || method == "sort" || method == "set";
        case TypeKind::Map:
            return method == "set" || method == "delete";
        case TypeKind::Set:
            return method == "add" || method == "delete";
        case TypeKind::Vector:
            return method == "push" || method == "set";
        case TypeKind::Matrix:
            return method == "set";
        default:
            break;
    }
    return false;
}

struct LoweredExtensionMethod {
    TypeKind kind;
    std::string_view member;
    std::size_t arity;
    std::string_view opcode;
    bool returns_receiver = false;
};

struct LoweredFunction {
    std::string_view name;
    std::size_t arity;
    std::string_view opcode;
    bool returns_value = true;
};

const LoweredFunction* find_lowered_function(const std::string& name, std::size_t arity) {
    static constexpr LoweredFunction functions[] = {
        {"acos", 1, "ACOS"}, {"acosh", 1, "ACOSH"}, {"acot", 1, "ACOT"}, {"acoth", 1, "ACOTH"},
        {"acsc", 1, "ACSC"}, {"acsch", 1, "ACSCH"}, {"asec", 1, "ASEC"}, {"asech", 1, "ASECH"},
        {"asin", 1, "ASIN"}, {"asinh", 1, "ASINH"}, {"atan", 1, "ATAN"}, {"atan2", 2, "ATAN2"},
        {"atanh", 1, "ATANH"}, {"cos", 1, "COS"}, {"cosh", 1, "COSH"}, {"cot", 1, "COT"},
        {"coth", 1, "COTH"}, {"csc", 1, "CSC"}, {"csch", 1, "CSCH"}, {"hypot", 2, "HYPOT"},
        {"sec", 1, "SEC"}, {"sech", 1, "SECH"}, {"sin", 1, "SIN"}, {"sinh", 1, "SINH"},
        {"tan", 1, "TAN"}, {"tanh", 1, "TANH"}, {"ln", 1, "LN"}, {"log", 2, "LOG"},
        {"log2", 1, "LOG2"}, {"log10", 1, "LOG10"}, {"sqrt", 1, "SQRT"}, {"cbrt", 1, "CBRT"},
        {"pow", 2, "POW"}, {"exp", 1, "EXP"}, {"abs", 1, "ABS"}, {"round", 1, "ROUND"},
        {"floor", 1, "FLOOR"}, {"ceil", 1, "CEIL"}, {"sign", 1, "SIGN"}, {"max", 2, "MAX"},
        {"min", 2, "MIN"}, {"lcm", 2, "LCM"}, {"gcd", 2, "GCD"}, {"deg2rad", 1, "DEG2RAD"},
        {"rad2deg", 1, "RAD2DEG"}, {"random", 0, "RAND_RANDOM"}, {"randomInt", 2, "RAND_INT"},
        {"randomRange", 2, "RAND_RANGE"},
        {"bin", 1, "INT_BIN"}, {"oct", 1, "INT_OCT"}, {"hex", 1, "INT_HEX"},
        {"formatInt", 2, "INT_TO_BASE"}, {"parseInt", 2, "INT_PARSE_BASE"},
        {"OS.platform", 0, "OS_PLATFORM"}, {"OS.arch", 0, "OS_ARCH"},
        {"OS.getenv", 1, "OS_GETENV"}, {"OS.cwd", 0, "OS_CWD"},
        {"OS.system", 1, "OS_SYSTEM"}, {"OS.exists", 1, "FILE_EXISTS"},
        {"OS.isFile", 1, "OS_IS_FILE"}, {"OS.isDir", 1, "OS_IS_DIR"},
        {"OS.mkdir", 1, "OS_MKDIR"}, {"OS.listdir", 1, "OS_LISTDIR"},
        {"OS.remove", 1, "DELETE_FILE", false},
        {"Path.join", 2, "PATH_JOIN"}, {"Path.basename", 1, "PATH_BASENAME"},
        {"Path.dirname", 1, "PATH_DIRNAME"}, {"Path.extension", 1, "PATH_EXT"},
        {"Path.absolute", 1, "PATH_ABS"},
        {"Time.now", 0, "TIME_NOW"}, {"Time.sleep", 1, "SLEEP", false},
        {"XML.parse", 1, "XML_PARSE"}, {"YAML.parse", 1, "YAML_PARSE"}, {"CSV.parse", 1, "CSV_PARSE"},
        {"String.toString", 1, ""},
    };

    for (const LoweredFunction& function : functions) {
        if (function.name == name && function.arity == arity) {
            return &function;
        }
    }
    return nullptr;
}

TypeKind lowered_receiver_kind(TypeKind kind) {
    return kind == TypeKind::Tuple ? TypeKind::List : kind;
}

std::optional<TypeKind> lowered_namespace_type_kind(const std::string& name) {
    if (name == "Error") return TypeKind::Error;
    if (name == "Char") return TypeKind::Character;
    if (name == "Bool") return TypeKind::Boolean;
    if (name == "Int") return TypeKind::Integer;
    if (name == "Float") return TypeKind::Float;
    if (name == "String") return TypeKind::String;
    if (name == "List") return TypeKind::List;
    if (name == "Map") return TypeKind::Map;
    if (name == "Set") return TypeKind::Set;
    if (name == "Vector") return TypeKind::Vector;
    if (name == "Matrix") return TypeKind::Matrix;
    if (name == "XML") return TypeKind::XML;
    if (name == "JSON") return TypeKind::JSON;
    if (name == "YAML") return TypeKind::YAML;
    if (name == "CSV") return TypeKind::CSV;
    return std::nullopt;
}

const LoweredExtensionMethod* find_lowered_extension_method(TypeKind kind,
                                                            const std::string& member,
                                                            std::size_t arity) {
    static constexpr LoweredExtensionMethod methods[] = {
        {TypeKind::Error, "type", 0, "ERROR_TYPE"},
        {TypeKind::Error, "message", 0, "ERROR_MESSAGE"},
        {TypeKind::Error, "is", 1, "ERROR_IS"},
        {TypeKind::Character, "toInt", 0, "CAST_INT"},
        {TypeKind::Character, "toString", 0, "CAST_STRING"},
        {TypeKind::Boolean, "not", 0, "NOT"},
        {TypeKind::Boolean, "toInt", 0, "CAST_INT"},
        {TypeKind::Boolean, "toFloat", 0, "CAST_FLOAT"},
        {TypeKind::Boolean, "toString", 0, "CAST_STRING"},
        {TypeKind::Integer, "abs", 0, "ABS"},
        {TypeKind::Integer, "toFloat", 0, "CAST_FLOAT"},
        {TypeKind::Integer, "toBool", 0, "CAST_BOOL"},
        {TypeKind::Integer, "toString", 0, "CAST_STRING"},
        {TypeKind::Integer, "toBase", 1, "INT_TO_BASE"},
        {TypeKind::Integer, "toBinary", 0, "INT_BIN"},
        {TypeKind::Integer, "toOctal", 0, "INT_OCT"},
        {TypeKind::Integer, "toHex", 0, "INT_HEX"},
        {TypeKind::Integer, "bitCount", 0, "INT_POPCOUNT"},
        {TypeKind::Integer, "bitLength", 0, "INT_BIT_LENGTH"},
        {TypeKind::Float, "abs", 0, "ABS"},
        {TypeKind::Float, "round", 0, "ROUND"},
        {TypeKind::Float, "floor", 0, "FLOOR"},
        {TypeKind::Float, "ceil", 0, "CEIL"},
        {TypeKind::Float, "sqrt", 0, "SQRT"},
        {TypeKind::Float, "toInt", 0, "CAST_INT"},
        {TypeKind::Float, "toBool", 0, "CAST_BOOL"},
        {TypeKind::Float, "toString", 0, "CAST_STRING"},
        {TypeKind::Float, "isNaN", 0, "IS_NAN"},
        {TypeKind::Float, "isInf", 0, "IS_INF"},
        {TypeKind::String, "length", 0, "STR_LEN"},
        {TypeKind::String, "toUpperCase", 0, "STR_UPPER"},
        {TypeKind::String, "toLowerCase", 0, "STR_LOWER"},
        {TypeKind::String, "trim", 0, "STR_TRIM"},
        {TypeKind::String, "find", 1, "STR_FIND"},
        {TypeKind::String, "substring", 1, "STR_SUBSTR"},
        {TypeKind::String, "split", 1, "STR_SPLIT"},
        {TypeKind::String, "concat", 1, "STR_CONCAT"},
        {TypeKind::String, "equals", 1, "STR_EQ"},
        {TypeKind::String, "toString", 0, "", true},
        {TypeKind::String, "toInt", 0, "CAST_INT"},
        {TypeKind::String, "toInt", 1, "INT_PARSE_BASE"},
        {TypeKind::List, "length", 0, "LIST_LEN"},
        {TypeKind::List, "clone", 0, "LIST_CLONE"},
        {TypeKind::List, "get", 1, "LIST_GET"},
        {TypeKind::List, "slice", 1, "LIST_SLICE"},
        {TypeKind::List, "concat", 1, "LIST_CONCAT"},
        {TypeKind::List, "find", 1, "LIST_FIND"},
        {TypeKind::List, "toList", 0, "", true},
        {TypeKind::Map, "has", 1, "MAP_HAS"},
        {TypeKind::Map, "get", 1, "MAP_GET"},
        {TypeKind::Map, "keys", 0, "MAP_KEYS"},
        {TypeKind::Map, "values", 0, "MAP_VALUES"},
        {TypeKind::Map, "entries", 0, "MAP_ENTRIES"},
        {TypeKind::Map, "merge", 1, "MAP_MERGE"},
        {TypeKind::Map, "toMap", 0, "", true},
        {TypeKind::Set, "has", 1, "SET_HAS"},
        {TypeKind::Set, "union", 1, "SET_UNION"},
        {TypeKind::Set, "intersect", 1, "SET_INTERSECT"},
        {TypeKind::Set, "difference", 1, "SET_DIFFERENCE"},
        {TypeKind::Set, "symmetricDifference", 1, "SET_SYMMETRIC_DIFF"},
        {TypeKind::Set, "toList", 0, "SET_TO_LIST"},
        {TypeKind::Set, "toSet", 0, "", true},
        {TypeKind::Vector, "length", 0, "VEC_LEN"},
        {TypeKind::Vector, "get", 1, "VEC_GET"},
        {TypeKind::Vector, "add", 1, "VEC_ADD"},
        {TypeKind::Vector, "subtract", 1, "VEC_SUB"},
        {TypeKind::Vector, "scale", 1, "VEC_SCALE"},
        {TypeKind::Vector, "dot", 1, "VEC_DOT"},
        {TypeKind::Vector, "cross", 1, "VEC_CROSS"},
        {TypeKind::Vector, "magnitude", 0, "VEC_MAG"},
        {TypeKind::Vector, "normalize", 0, "VEC_NORM"},
        {TypeKind::Vector, "distance", 1, "VEC_DISTANCE"},
        {TypeKind::Vector, "angle", 1, "VEC_ANGLE"},
        {TypeKind::Vector, "project", 1, "VEC_PROJECT"},
        {TypeKind::Vector, "reflect", 1, "VEC_REFLECT"},
        {TypeKind::Vector, "toVector", 0, "", true},
        {TypeKind::Matrix, "rows", 0, "MAT_ROWS"},
        {TypeKind::Matrix, "cols", 0, "MAT_COLS"},
        {TypeKind::Matrix, "get", 1, "MAT_GET"},
        {TypeKind::Matrix, "add", 1, "MAT_ADD"},
        {TypeKind::Matrix, "subtract", 1, "MAT_SUB"},
        {TypeKind::Matrix, "multiply", 1, "MAT_MUL"},
        {TypeKind::Matrix, "scale", 1, "MAT_SCALE"},
        {TypeKind::Matrix, "transpose", 0, "MAT_TRANSPOSE"},
        {TypeKind::Matrix, "determinant", 0, "MAT_DET"},
        {TypeKind::Matrix, "inverse", 0, "MAT_INV"},
        {TypeKind::Matrix, "rank", 0, "MAT_RANK"},
        {TypeKind::Matrix, "trace", 0, "MAT_TRACE"},
        {TypeKind::Matrix, "rref", 0, "MAT_RREF"},
        {TypeKind::Matrix, "toMatrix", 0, "", true},
        {TypeKind::XML, "getElementsByTagName", 1, "XML_GET_ELEMENTS"},
        {TypeKind::XML, "text", 1, "XML_TEXT"},
        {TypeKind::XML, "setText", 2, "XML_SET_TEXT"},
        {TypeKind::XML, "appendChild", 2, "XML_APPEND_CHILD"},
        {TypeKind::XML, "toString", 0, "", true},
        {TypeKind::JSON, "get", 1, "JSON_GET"},
        {TypeKind::JSON, "set", 2, "JSON_SET"},
        {TypeKind::JSON, "toJson", 0, "JSON_STRINGIFY"},
        {TypeKind::JSON, "toString", 0, "JSON_STRINGIFY"},
        {TypeKind::YAML, "get", 1, "YAML_GET"},
        {TypeKind::YAML, "set", 2, "YAML_SET"},
        {TypeKind::YAML, "toString", 0, "", true},
        {TypeKind::CSV, "rows", 0, "CSV_ROWS"},
        {TypeKind::CSV, "cell", 2, "CSV_CELL"},
        {TypeKind::CSV, "setCell", 3, "CSV_SET_CELL"},
        {TypeKind::CSV, "toString", 0, "", true},
    };

    const TypeKind normalized = lowered_receiver_kind(kind);
    for (const LoweredExtensionMethod& method : methods) {
        if (method.kind == normalized && method.member == member && method.arity == arity) {
            return &method;
        }
    }
    return nullptr;
}

std::optional<LoweredFunction> find_lowered_namespace_function(const std::string& name, std::size_t arity) {
    if (const LoweredFunction* lowered = find_lowered_function(name, arity)) {
        return *lowered;
    }
    const std::size_t dot = name.find('.');
    if (dot == std::string::npos || arity == 0) {
        return std::nullopt;
    }
    std::optional<TypeKind> kind = lowered_namespace_type_kind(name.substr(0, dot));
    if (!kind.has_value()) {
        return std::nullopt;
    }
    const std::string member = name.substr(dot + 1);
    const LoweredExtensionMethod* method = find_lowered_extension_method(*kind, member, arity - 1);
    if (method == nullptr) {
        return std::nullopt;
    }
    return LoweredFunction{std::string_view{}, arity, method->returns_receiver ? std::string_view{} : method->opcode};
}

const RangeExpression* range_iterable(const Expression* expr) {
    if (auto* range = dynamic_cast<const RangeExpression*>(expr)) {
        return range;
    }
    if (auto* list = dynamic_cast<const ListExpression*>(expr);
        list != nullptr && list->elements.size() == 1) {
        return dynamic_cast<const RangeExpression*>(list->elements.front().get());
    }
    return nullptr;
}

const LiteralExpression* string_literal(const Expression* expr) {
    auto* literal = dynamic_cast<const LiteralExpression*>(expr);
    if (literal != nullptr && literal->token.kind == TokenKind::String) {
        return literal;
    }
    return nullptr;
}

Type iterable_element_type(const Type& iterable) {
    if ((iterable.kind == TypeKind::List || iterable.kind == TypeKind::Set) && !iterable.arguments.empty()) {
        return iterable.arguments.front();
    }
    if (iterable.kind == TypeKind::Tuple && !iterable.arguments.empty()) {
        const Type& first = iterable.arguments.front();
        for (std::size_t i = 1; i < iterable.arguments.size(); i++) {
            if (!is_assignable(first, iterable.arguments[i]) || !is_assignable(iterable.arguments[i], first)) {
                return Type::any();
            }
        }
        return first;
    }
    if (iterable.kind == TypeKind::Map && iterable.arguments.size() >= 2) {
        return iterable.arguments[1];
    }
    if (iterable.kind == TypeKind::Vector || iterable.kind == TypeKind::Matrix) {
        return Type::primitive(TypeKind::Float);
    }
    return Type::any();
}

const Symbol* struct_symbol(const SemanticResult& semantics, const std::string& name) {
    const Symbol* symbol = semantics.symbols.resolve_global(name);
    return symbol != nullptr && symbol->kind == SymbolKind::Struct ? symbol : nullptr;
}

const StructFieldSymbol* find_struct_field(const SemanticResult& semantics,
                                           const std::string& type_name,
                                           const std::string& field_name) {
    std::unordered_set<std::string> seen;
    std::string current = type_name;
    while (!current.empty() && seen.insert(current).second) {
        const Symbol* st = struct_symbol(semantics, current);
        if (st == nullptr) {
            return nullptr;
        }
        for (const StructFieldSymbol& field : st->fields) {
            if (field.name == field_name) {
                return &field;
            }
        }
        current = st->parent_struct;
    }
    return nullptr;
}

const Symbol* find_struct_method(const SemanticResult& semantics,
                                 const std::string& type_name,
                                 const std::string& method_name,
                                 bool static_method) {
    std::unordered_set<std::string> seen;
    std::string current = type_name;
    while (!current.empty() && seen.insert(current).second) {
        const std::string qualified = current + "." + method_name;
        const Symbol* method = semantics.symbols.resolve_global(qualified);
        if (method != nullptr && method->kind == SymbolKind::Function && method->static_method == static_method) {
            return method;
        }
        const Symbol* st = struct_symbol(semantics, current);
        if (st == nullptr) {
            return nullptr;
        }
        current = st->parent_struct;
    }
    return nullptr;
}

class BytecodeEmitter {
public:
    BytecodeEmitter(const Program& program, const SemanticResult& semantics)
        : program_(program), semantics_(semantics) {
        result_.module.module_name = semantics.module_name;
        result_.module.imports = semantics.imports;
        result_.module.module_imports = semantics.module_imports;
        result_.module.exports = semantics.exports;
        collect_declarations();
    }

    EmitResult emit() {
        emit_entry_function();
        for (const auto& declaration : program_.declarations) {
            if (auto* fn = dynamic_cast<FunctionDeclaration*>(declaration.get())) {
                emit_function(*fn);
            } else if (auto* st = dynamic_cast<StructDeclaration*>(declaration.get())) {
                for (const auto& method : st->methods) {
                    if (method->function) {
                        const bool is_operator = has_decorator(method->function->decorators, "operator");
                        emit_function(*method->function,
                                      st->name + "_" + operator_emitted_name(method->function->name),
                                      (method->is_static || is_operator) ? "" : st->name);
                    }
                }
            } else if (auto* ns = dynamic_cast<NamespaceDeclaration*>(declaration.get())) {
                emit_namespace_functions(*ns, "");
            }
        }
        for (const auto& [name, fn] : lambdas_) {
            emit_function_expression(*fn, name);
        }
        prune_unreachable_functions();
        result_.bytecode = render_ir_module(result_.module);
        return std::move(result_);
    }

private:
    void diagnostic(const AstNode& node, std::string message) {
        EmitDiagnostic diag;
        diag.message = std::move(message);
        diag.range = node.range;
        result_.diagnostics.push_back(std::move(diag));
    }

    void collect_declarations() {
        for (const auto& declaration : program_.declarations) {
            if (auto* st = dynamic_cast<StructDeclaration*>(declaration.get())) {
                structs_[st->name] = st;
            } else if (auto* iface = dynamic_cast<InterfaceDeclaration*>(declaration.get())) {
                interfaces_[iface->name] = iface;
            } else if (auto* ns = dynamic_cast<NamespaceDeclaration*>(declaration.get())) {
                namespaces_[ns->name] = ns;
            }
            collect_lambdas_in_statement(declaration.get());
        }
    }

    void collect_lambdas_in_statement(const Statement* statement) {
        if (statement == nullptr) {
            return;
        }
        if (auto* var = dynamic_cast<const VariableDeclaration*>(statement)) {
            collect_lambdas_in_expression(var->initializer.get());
        } else if (auto* fn = dynamic_cast<const FunctionDeclaration*>(statement)) {
            collect_lambdas_in_statement(fn->body.get());
        } else if (auto* st = dynamic_cast<const StructDeclaration*>(statement)) {
            for (const auto& field : st->fields) {
                collect_lambdas_in_expression(field->default_value.get());
            }
            for (const auto& method : st->methods) {
                if (method->function) {
                    collect_lambdas_in_statement(method->function->body.get());
                }
            }
        } else if (auto* ns = dynamic_cast<const NamespaceDeclaration*>(statement)) {
            for (const auto& declaration : ns->declarations) {
                collect_lambdas_in_statement(declaration.get());
            }
        } else if (auto* block = dynamic_cast<const BlockStatement*>(statement)) {
            for (const auto& child : block->statements) {
                collect_lambdas_in_statement(child.get());
            }
        } else if (auto* ret = dynamic_cast<const ReturnStatement*>(statement)) {
            collect_lambdas_in_expression(ret->value.get());
        } else if (auto* loop = dynamic_cast<const ForInStatement*>(statement)) {
            collect_lambdas_in_expression(loop->iterable.get());
            collect_lambdas_in_statement(loop->body.get());
            collect_lambdas_in_statement(loop->else_branch.get());
        } else if (auto* branch = dynamic_cast<const IfStatement*>(statement)) {
            collect_lambdas_in_expression(branch->condition.get());
            collect_lambdas_in_statement(branch->then_branch.get());
            collect_lambdas_in_statement(branch->else_branch.get());
        } else if (auto* loop = dynamic_cast<const WhileStatement*>(statement)) {
            collect_lambdas_in_expression(loop->condition.get());
            collect_lambdas_in_statement(loop->body.get());
            collect_lambdas_in_statement(loop->else_branch.get());
        } else if (auto* loop = dynamic_cast<const DoWhileStatement*>(statement)) {
            collect_lambdas_in_statement(loop->body.get());
            collect_lambdas_in_expression(loop->condition.get());
            collect_lambdas_in_statement(loop->else_branch.get());
        } else if (auto* thrown = dynamic_cast<const ThrowStatement*>(statement)) {
            collect_lambdas_in_expression(thrown->value.get());
        } else if (auto* handled = dynamic_cast<const TryStatement*>(statement)) {
            collect_lambdas_in_statement(handled->body.get());
            collect_lambdas_in_statement(handled->catch_body.get());
            collect_lambdas_in_statement(handled->finally_body.get());
        } else if (auto* expr = dynamic_cast<const ExpressionStatement*>(statement)) {
            collect_lambdas_in_expression(expr->expression.get());
        }
    }

    void collect_lambdas_in_expression(const Expression* expression) {
        if (expression == nullptr) {
            return;
        }
        if (auto* unary = dynamic_cast<const UnaryExpression*>(expression)) {
            collect_lambdas_in_expression(unary->operand.get());
        } else if (auto* binary = dynamic_cast<const BinaryExpression*>(expression)) {
            collect_lambdas_in_expression(binary->left.get());
            collect_lambdas_in_expression(binary->right.get());
        } else if (auto* assignment = dynamic_cast<const AssignmentExpression*>(expression)) {
            collect_lambdas_in_expression(assignment->target.get());
            collect_lambdas_in_expression(assignment->value.get());
        } else if (auto* call = dynamic_cast<const CallExpression*>(expression)) {
            collect_lambdas_in_expression(call->callee.get());
            for (const CallArgument& argument : call->arguments) {
                collect_lambdas_in_expression(argument.value.get());
            }
        } else if (auto* fn = dynamic_cast<const FunctionExpression*>(expression)) {
            lambdas_[fn->generated_name] = fn;
            collect_lambdas_in_statement(fn->body.get());
        } else if (auto* member = dynamic_cast<const MemberExpression*>(expression)) {
            collect_lambdas_in_expression(member->object.get());
        } else if (auto* index = dynamic_cast<const IndexExpression*>(expression)) {
            collect_lambdas_in_expression(index->object.get());
            collect_lambdas_in_expression(index->index.get());
        } else if (auto* list = dynamic_cast<const ListExpression*>(expression)) {
            for (const auto& element : list->elements) {
                collect_lambdas_in_expression(element.get());
            }
            collect_lambdas_in_expression(list->generator_iterable.get());
            collect_lambdas_in_expression(list->generator_filter.get());
        } else if (auto* map = dynamic_cast<const MapExpression*>(expression)) {
            for (const MapEntry& entry : map->entries) {
                collect_lambdas_in_expression(entry.key.get());
                collect_lambdas_in_expression(entry.value.get());
            }
            collect_lambdas_in_expression(map->generator_iterable.get());
            collect_lambdas_in_expression(map->generator_filter.get());
        } else if (auto* set = dynamic_cast<const SetExpression*>(expression)) {
            for (const auto& element : set->elements) {
                collect_lambdas_in_expression(element.get());
            }
            collect_lambdas_in_expression(set->generator_iterable.get());
            collect_lambdas_in_expression(set->generator_filter.get());
        } else if (auto* vec = dynamic_cast<const VectorExpression*>(expression)) {
            for (const auto& element : vec->elements) {
                collect_lambdas_in_expression(element.get());
            }
            collect_lambdas_in_expression(vec->generator_iterable.get());
            collect_lambdas_in_expression(vec->generator_filter.get());
        } else if (auto* mat = dynamic_cast<const MatrixExpression*>(expression)) {
            for (const auto& row : mat->rows) {
                collect_lambdas_in_expression(row.get());
            }
            collect_lambdas_in_expression(mat->generator_iterable.get());
            collect_lambdas_in_expression(mat->generator_filter.get());
        } else if (auto* range = dynamic_cast<const RangeExpression*>(expression)) {
            collect_lambdas_in_expression(range->start.get());
            collect_lambdas_in_expression(range->end.get());
            collect_lambdas_in_expression(range->step.get());
        }
    }

    void emit_namespace_functions(const NamespaceDeclaration& ns, const std::string& prefix) {
        const std::string ns_name = prefix.empty() ? ns.name : prefix + "." + ns.name;
        for (const auto& declaration : ns.declarations) {
            if (auto* fn = dynamic_cast<FunctionDeclaration*>(declaration.get())) {
                const std::string source_name = ns_name + "." + fn->name;
                emit_function(*fn, emitted_qualified_name(source_name), "", source_name);
            } else if (auto* nested = dynamic_cast<NamespaceDeclaration*>(declaration.get())) {
                emit_namespace_functions(*nested, ns_name);
            }
        }
    }

    void mark_dynamic_function_reference(const FunctionContext& ctx, const Symbol* symbol) {
        if (symbol == nullptr || symbol->kind != SymbolKind::Function || symbol->emitted_name.empty()) {
            return;
        }
        dynamic_function_references_[ctx.function.name].insert(symbol->emitted_name);
    }

    static bool callable_operand(const std::string& operand) {
        return !operand.empty() && operand.front() != '$' && operand.front() != '#' && operand.find(' ') == std::string::npos;
    }

    static void add_instruction_function_references(const IrInstruction& instruction,
                                                    std::set<std::string>& references) {
        if (instruction.operands.empty()) {
            return;
        }
        if (instruction.opcode == "CALL") {
            if (callable_operand(instruction.operands.front())) {
                references.insert(instruction.operands.front());
            }
            return;
        }
        if ((instruction.opcode == "STRUCT_DEF_METHOD" ||
             instruction.opcode == "STRUCT_DEF_STATIC_METHOD") &&
            instruction.operands.size() >= 3 &&
            callable_operand(instruction.operands[2])) {
            references.insert(instruction.operands[2]);
        }
    }

    void prune_unreachable_functions() {
        std::unordered_map<std::string, const IrFunction*> by_name;
        by_name.reserve(result_.module.functions.size());
        for (const IrFunction& function : result_.module.functions) {
            by_name[function.name] = &function;
        }

        std::set<std::string> reachable;
        std::vector<std::string> worklist;
        auto mark = [&](const std::string& name) {
            if (name.empty() || by_name.find(name) == by_name.end()) {
                return;
            }
            if (reachable.insert(name).second) {
                worklist.push_back(name);
            }
        };

        for (const IrFunction& function : result_.module.functions) {
            if (function.entry) {
                mark(function.name);
            }
        }

        while (!worklist.empty()) {
            const std::string current = worklist.back();
            worklist.pop_back();
            const IrFunction* function = by_name[current];
            std::set<std::string> references;
            for (const IrInstruction& instruction : function->instructions) {
                add_instruction_function_references(instruction, references);
            }
            if (auto it = dynamic_function_references_.find(current); it != dynamic_function_references_.end()) {
                references.insert(it->second.begin(), it->second.end());
            }
            for (const std::string& reference : references) {
                mark(reference);
            }
        }

        std::vector<IrFunction> pruned;
        pruned.reserve(reachable.size());
        for (IrFunction& function : result_.module.functions) {
            if (reachable.contains(function.name)) {
                std::vector<IrInstruction> instructions;
                instructions.reserve(function.instructions.size());
                for (IrInstruction& instruction : function.instructions) {
                    if (instruction.opcode == "NAMESPACE_BIND_FN" &&
                        instruction.operands.size() >= 3 &&
                        callable_operand(instruction.operands[2]) &&
                        !reachable.contains(instruction.operands[2])) {
                        continue;
                    }
                    instructions.push_back(std::move(instruction));
                }
                function.instructions = std::move(instructions);
                pruned.push_back(std::move(function));
            }
        }
        result_.module.functions = std::move(pruned);
    }

    void add_import_for_opcode(const std::string& opcode) {
        if (const BytecodeOpInfo* op = find_bytecode_operation(opcode)) {
            result_.module.imports.insert(std::string(op->category));
        }
    }

    void emit_op(FunctionContext& ctx, std::string opcode, std::vector<std::string> operands = {}) {
        add_import_for_opcode(opcode);
        IrInstruction ins;
        ins.opcode = std::move(opcode);
        ins.operands = std::move(operands);
        if (ctx.current_source_range.has_value()) {
            ins.source_range = *ctx.current_source_range;
            ins.has_source_range = true;
        }
        ctx.function.instructions.push_back(std::move(ins));
    }

    void emit_label(FunctionContext& ctx, const std::string& label) {
        IrInstruction ins;
        ins.label = label;
        if (ctx.current_source_range.has_value()) {
            ins.source_range = *ctx.current_source_range;
            ins.has_source_range = true;
        }
        ctx.function.instructions.push_back(std::move(ins));
    }

    class SourceRangeScope {
    public:
        SourceRangeScope(FunctionContext& ctx, const AstNode& node)
            : ctx_(ctx), previous_(ctx.current_source_range) {
            ctx_.current_source_range = node.range;
        }

        ~SourceRangeScope() {
            ctx_.current_source_range = previous_;
        }

    private:
        FunctionContext& ctx_;
        std::optional<SourceRange> previous_;
    };

    std::string make_label(FunctionContext& ctx, std::string prefix) {
        return "L_" + std::move(prefix) + "_" + std::to_string(ctx.next_label++);
    }

    std::size_t allocate_slot(FunctionContext& ctx) {
        return ctx.next_slot++;
    }

    std::size_t temp_slot(FunctionContext& ctx) {
        return allocate_slot(ctx);
    }

    void push_scope(FunctionContext& ctx) {
        ctx.scopes.emplace_back();
    }

    void pop_scope(FunctionContext& ctx) {
        if (ctx.scopes.size() > 1) {
            ctx.scopes.pop_back();
        }
    }

    bool declare(FunctionContext& ctx, const std::string& name, Binding binding) {
        return ctx.scopes.back().emplace(name, std::move(binding)).second;
    }

    Binding* resolve(FunctionContext& ctx, const std::string& name) {
        for (auto it = ctx.scopes.rbegin(); it != ctx.scopes.rend(); ++it) {
            auto binding = it->find(name);
            if (binding != it->end()) {
                return &binding->second;
            }
        }
        return nullptr;
    }

    const Binding* resolve(const FunctionContext& ctx, const std::string& name) const {
        for (auto it = ctx.scopes.rbegin(); it != ctx.scopes.rend(); ++it) {
            auto binding = it->find(name);
            if (binding != it->end()) {
                return &binding->second;
            }
        }
        return nullptr;
    }

    Type resolve_type_ref(const TypeRef& ref) const {
        if (!ref.union_members.empty()) {
            std::vector<Type> members;
            members.reserve(ref.union_members.size());
            for (const TypeRef& member : ref.union_members) {
                members.push_back(resolve_type_ref(member));
            }
            Type out = Type::union_type(std::move(members));
            out.optional = ref.optional;
            return out;
        }

        if (auto alias = semantics_.type_aliases.find(ref.name); alias != semantics_.type_aliases.end()) {
            Type out = alias->second;
            out.optional = out.optional || ref.optional;
            return out;
        }
        Type resolved = type_from_ref(ref);
        if (resolved.kind == TypeKind::Tuple) {
            resolved.arguments.clear();
            for (const TypeRef& element : ref.generic_arguments) {
                resolved.arguments.push_back(resolve_type_ref(element));
            }
        } else if (resolved.kind == TypeKind::List && !ref.generic_arguments.empty()) {
            resolved.arguments.clear();
            resolved.arguments.push_back(resolve_type_ref(ref.generic_arguments.front()));
        } else if (resolved.kind == TypeKind::Map) {
            resolved.arguments.clear();
            if (ref.generic_arguments.empty()) {
                resolved.arguments.push_back(Type::primitive(TypeKind::String));
                resolved.arguments.push_back(Type::any());
            } else {
                resolved.arguments.push_back(resolve_type_ref(ref.generic_arguments.front()));
                resolved.arguments.push_back(ref.generic_arguments.size() < 2
                                                 ? Type::any()
                                                 : resolve_type_ref(ref.generic_arguments[1]));
            }
        } else if (resolved.kind == TypeKind::Set && !ref.generic_arguments.empty()) {
            resolved.arguments.clear();
            resolved.arguments.push_back(resolve_type_ref(ref.generic_arguments.front()));
        }
        if (resolved.kind == TypeKind::Struct) {
            const Symbol* symbol = semantics_.symbols.resolve_global(ref.name);
            if (symbol != nullptr && symbol->kind == SymbolKind::Interface) {
                resolved.kind = TypeKind::Interface;
                resolved.name = ref.name;
            }
        }
        return resolved;
    }

    Type expression_type(FunctionContext& ctx, const Expression* expr) {
        if (auto* ident = dynamic_cast<const IdentifierExpression*>(expr)) {
            if (Binding* binding = resolve(ctx, ident->name)) {
                return binding->type;
            }
            if (const Symbol* symbol = semantics_.symbols.resolve_global(ident->name);
                symbol != nullptr && symbol->kind == SymbolKind::Function) {
                return Type::function();
            }
        }
        if (auto* literal = dynamic_cast<const LiteralExpression*>(expr)) {
            switch (literal->token.kind) {
                case TokenKind::Integer: return Type::primitive(TypeKind::Integer);
                case TokenKind::Float: return Type::primitive(TypeKind::Float);
                case TokenKind::Char: return Type::primitive(TypeKind::Character);
                case TokenKind::String: return Type::primitive(TypeKind::String);
                case TokenKind::KeywordTrue:
                case TokenKind::KeywordFalse:
                    return Type::primitive(TypeKind::Boolean);
                case TokenKind::KeywordNull:
                    return Type::primitive(TypeKind::Null);
                default:
                    break;
            }
        }
        if (dynamic_cast<const FunctionExpression*>(expr)) {
            return Type::function();
        }
        if (auto* member = dynamic_cast<const MemberExpression*>(expr)) {
            const std::string name = dotted_name(member);
            if (const Symbol* symbol = semantics_.symbols.resolve_global(name);
                symbol != nullptr && symbol->kind == SymbolKind::Function) {
                return Type::function();
            }
            if (io_callable_target(name).has_value()) {
                return Type::function();
            }
            Type object = expression_type(ctx, member->object.get());
            if (std::optional<std::string> extension_ns = extension_namespace_for_type(object)) {
                if (const Symbol* property = semantics_.symbols.resolve_global(*extension_ns + "." + member->member);
                    property != nullptr &&
                    property->kind == SymbolKind::Function &&
                    property->property_method) {
                    return property->type;
                }
            }
            if (object.kind == TypeKind::Struct) {
                if (const StructFieldSymbol* field = find_struct_field(semantics_, object.name, member->member)) {
                    return field->type;
                }
                if (const Symbol* property = find_struct_method(semantics_, object.name, member->member, false);
                    property != nullptr &&
                    property->kind == SymbolKind::Function &&
                    property->property_method &&
                    !property->static_method) {
                    return property->type;
                }
            }
        }
        if (auto* call = dynamic_cast<const CallExpression*>(expr)) {
            return call_expression_type(ctx, *call);
        }
        if (auto* conditional = dynamic_cast<const ConditionalExpression*>(expr)) {
            Type then_type = expression_type(ctx, conditional->then_branch.get());
            Type else_type = expression_type(ctx, conditional->else_branch.get());
            if (is_assignable(then_type, else_type)) {
                return then_type;
            }
            if (is_assignable(else_type, then_type)) {
                return else_type;
            }
            return Type::union_type({then_type, else_type});
        }
        if (dynamic_cast<const TypeCheckExpression*>(expr)) {
            return Type::primitive(TypeKind::Boolean);
        }
        if (auto* cast = dynamic_cast<const CastExpression*>(expr)) {
            return resolve_type_ref(cast->target_type);
        }
        if (auto* spread = dynamic_cast<const SpreadExpression*>(expr)) {
            return spread->value ? expression_type(ctx, spread->value.get()) : Type::any();
        }
        if (dynamic_cast<const MapExpression*>(expr)) return Type::map();
        if (dynamic_cast<const SetExpression*>(expr)) return Type::set();
        if (dynamic_cast<const VectorExpression*>(expr)) return Type::vector();
        if (dynamic_cast<const MatrixExpression*>(expr)) return Type::matrix();
        if (auto* doc = dynamic_cast<const DocumentExpression*>(expr)) {
            if (doc->format == "XML") return Type::primitive(TypeKind::XML);
            if (doc->format == "JSON") return Type::primitive(TypeKind::JSON);
            if (doc->format == "YAML") return Type::primitive(TypeKind::YAML);
            if (doc->format == "CSV") return Type::primitive(TypeKind::CSV);
            if (doc->format == "String") return Type::primitive(TypeKind::String);
        }
        if (auto* list = dynamic_cast<const ListExpression*>(expr)) {
            if (list->elements.size() == 1 && dynamic_cast<const RangeExpression*>(list->elements.front().get()) != nullptr) {
                return Type::list(Type::primitive(TypeKind::Integer));
            }
            if (list->generator_iterable && !list->elements.empty()) {
                return Type::list(expression_type(ctx, list->elements.front().get()));
            }
            if (list->elements.empty()) {
                return Type::list();
            }
            std::vector<Type> elements;
            elements.reserve(list->elements.size());
            for (const auto& element : list->elements) {
                elements.push_back(expression_type(ctx, element.get()));
            }
            return Type::tuple(std::move(elements));
        }
        return Type::any();
    }

    Type call_expression_type(FunctionContext& ctx, const CallExpression& call) {
        const std::string callee = callable_target_name(ctx, call.callee.get());
        if (lambdas_.contains(callee)) {
            return Type::any();
        }
        if (auto* member = dynamic_cast<const MemberExpression*>(call.callee.get())) {
            const std::string owner = dotted_name(member->object.get());
            const Symbol* owner_symbol = semantics_.symbols.resolve_global(owner);
            if (owner_symbol != nullptr && owner_symbol->kind == SymbolKind::Struct) {
                if (const Symbol* method = resolve_call_symbol(callee, call)) {
                    return method->type;
                }
            }

            Type object_type = expression_type(ctx, member->object.get());
            if (object_type.kind == TypeKind::Struct) {
                if (const Symbol* method = find_struct_method(semantics_, object_type.name, member->member, false)) {
                    return method->type;
                }
            }
            if (std::optional<std::string> extension_ns = extension_namespace_for_type(object_type)) {
                if (const Symbol* method = resolve_call_symbol(*extension_ns + "." + member->member, call, true)) {
                    return method->type;
                }
            }
        }

        if (const Symbol* symbol = resolve_call_symbol(callee, call)) {
            if (symbol->kind == SymbolKind::Struct) {
                return Type::struct_type(symbol->name);
            }
            if (symbol->kind == SymbolKind::Function) {
                return symbol->type;
            }
        }

        const std::string member = path_after_first_segment(callee);
        if (!member.empty() && semantics_.source_modules.contains(first_path_segment(callee))) {
            if (const Symbol* imported = resolve_call_symbol(member, call);
                imported != nullptr && imported->kind == SymbolKind::Function) {
                return imported->type;
            }
        }

        if (const BytecodeOpInfo* op_info = find_bytecode_callable(callee)) {
            return op_info->arity.has_value() && *op_info->arity == call.arguments.size()
                       ? Type::void_type()
                       : Type::any();
        }
        return Type::any();
    }

    bool is_string_expression(FunctionContext& ctx, const Expression* expr) {
        return expression_type(ctx, expr).kind == TypeKind::String;
    }

    void emit_type_hint(FunctionContext& ctx, std::size_t target_slot, const Type& type) {
        if (type.kind == TypeKind::Unknown || type.kind == TypeKind::Any ||
            type.kind == TypeKind::Void || type.kind == TypeKind::Union) {
            return;
        }
        emit_op(ctx, "TYPE_HINT", {slot(target_slot), string_immediate(type_to_bytecode_name(type))});
    }

    void emit_entry_function() {
        FunctionContext ctx;
        ctx.function.name = "main";
        ctx.function.entry = true;
        emit_type_aliases(ctx);

        const std::vector<const Symbol*> deferred_functions = entry_defer_functions();
        const Symbol* entry_function = explicit_entry_function();
        if (!deferred_functions.empty()) {
            const std::string defer_label = make_label(ctx, "defer_exit");
            emit_op(ctx, "TRY", {defer_label});
            emit_top_level_runtime(ctx);
            if (entry_function != nullptr) {
                emit_op(ctx, "CALL", {entry_function->emitted_name});
            }
            emit_op(ctx, "END_TRY");
            emit_deferred_calls(ctx, deferred_functions);
            emit_op(ctx, "HALT");
            emit_label(ctx, defer_label);
            emit_op(ctx, "CATCH");
            std::size_t error_slot = temp_slot(ctx);
            emit_op(ctx, "ERR_GET", {slot(error_slot)});
            emit_deferred_calls(ctx, deferred_functions);
            emit_op(ctx, "THROW", {slot(error_slot)});
            result_.module.functions.push_back(std::move(ctx.function));
            return;
        }

        emit_top_level_runtime(ctx);
        if (entry_function != nullptr) {
            emit_op(ctx, "CALL", {entry_function->emitted_name});
        }
        emit_op(ctx, "HALT");
        result_.module.functions.push_back(std::move(ctx.function));
    }

    void emit_top_level_runtime(FunctionContext& ctx) {
        for (const auto& declaration : program_.declarations) {
            if (dynamic_cast<FunctionDeclaration*>(declaration.get()) ||
                dynamic_cast<StructDeclaration*>(declaration.get()) ||
                dynamic_cast<InterfaceDeclaration*>(declaration.get()) ||
                dynamic_cast<NamespaceDeclaration*>(declaration.get()) ||
                dynamic_cast<TypeAliasDeclaration*>(declaration.get()) ||
                dynamic_cast<ExportDeclaration*>(declaration.get()) ||
                dynamic_cast<UseDeclaration*>(declaration.get()) ||
                dynamic_cast<ModuleDeclaration*>(declaration.get())) {
                continue;
            }
            emit_statement(ctx, *declaration);
        }
    }

    const Symbol* explicit_entry_function() const {
        for (const auto& declaration : program_.declarations) {
            auto* fn = dynamic_cast<FunctionDeclaration*>(declaration.get());
            if (fn == nullptr || !has_decorator(fn->decorators, "entry")) {
                continue;
            }
            const Symbol* symbol = semantics_.symbols.resolve_global(fn->name);
            if (symbol != nullptr && symbol->kind == SymbolKind::Function && symbol->entry) {
                return symbol;
            }
        }
        return nullptr;
    }

    std::vector<const Symbol*> entry_defer_functions() const {
        std::vector<const Symbol*> deferred;
        for (auto it = program_.declarations.rbegin(); it != program_.declarations.rend(); ++it) {
            auto* fn = dynamic_cast<const FunctionDeclaration*>(it->get());
            if (fn == nullptr || !has_decorator(fn->decorators, "defer")) {
                continue;
            }
            if (const Symbol* symbol = semantics_.symbols.resolve_global(fn->name);
                symbol != nullptr && symbol->kind == SymbolKind::Function && symbol->deferred) {
                deferred.push_back(symbol);
            }
        }
        return deferred;
    }

    void emit_deferred_calls(FunctionContext& ctx, const std::vector<const Symbol*>& deferred_functions) {
        for (const Symbol* symbol : deferred_functions) {
            if (symbol == nullptr) {
                continue;
            }
            emit_op(ctx, "CALL", {symbol->emitted_name});
        }
    }

    void emit_type_aliases(FunctionContext& ctx) {
        for (const auto& declaration : program_.declarations) {
            auto* alias = dynamic_cast<TypeAliasDeclaration*>(declaration.get());
            if (alias == nullptr) {
                continue;
            }
            Type target = resolve_type_ref(alias->target);
            emit_op(ctx, "TYPE_ALIAS", {
                alias->name,
                string_immediate(type_to_bytecode_name(target)),
            });
        }
    }

    void emit_function(const FunctionDeclaration& fn,
                       const std::string& forced_name = "",
                       const std::string& self_type = "",
                       const std::string& source_name_override = "") {
        FunctionContext ctx;
        const std::string source_name = source_name_override.empty() ? fn.name : source_name_override;
        const Symbol* fn_symbol = forced_name.empty() ? next_emitted_function_symbol(source_name)
                                                      : semantics_.symbols.resolve_global(source_name);
        ctx.function.name = !forced_name.empty() ? forced_name :
                            (fn_symbol == nullptr ? mangle_function_name(source_name) : fn_symbol->emitted_name);
        ctx.function.entry = false;
        ctx.function.documentation = to_ir_documentation(fn.documentation);

        std::size_t arg_index = 0;
        std::optional<std::size_t> self_slot;
        if (!self_type.empty()) {
            self_slot = allocate_slot(ctx);
            declare(ctx, "self", Binding{*self_slot, Type::struct_type(self_type), true});
            emit_op(ctx, "SELF", {slot(*self_slot)});
            emit_type_hint(ctx, *self_slot, Type::struct_type(self_type));
            emit_op(ctx, "IMM", {slot(*self_slot)});
            arg_index = 1;
        }

        for (std::size_t i = 0; i < fn.parameters.size(); i++) {
            const Parameter& parameter = fn.parameters[i];
            Type type = parameter.type ? resolve_type_ref(*parameter.type) : Type::any();
            std::size_t param_slot = allocate_slot(ctx);
            declare(ctx, parameter.name, Binding{param_slot, type, true});
            if (parameter.keyword_only) {
                if (parameter.default_value) {
                    emit_op(ctx, "KWARG_GET_DEFAULT", {
                        slot(param_slot),
                        string_immediate(parameter.name),
                        emit_expression(ctx, *parameter.default_value),
                    });
                } else {
                    emit_op(ctx, "KWARG_REQUIRE", {
                        string_immediate(parameter.name),
                        string_immediate(type_to_bytecode_name(type)),
                    });
                    emit_op(ctx, "KWARG_GET", {slot(param_slot), string_immediate(parameter.name)});
                }
            } else {
                if (parameter.default_value) {
                    emit_op(ctx, "ARG_GET_DEFAULT", {
                        slot(param_slot),
                        integer_immediate(static_cast<std::int64_t>(arg_index)),
                        emit_expression(ctx, *parameter.default_value),
                    });
                } else {
                    emit_op(ctx, "ARG_REQUIRE", {
                        integer_immediate(static_cast<std::int64_t>(arg_index)),
                        string_immediate(type_to_bytecode_name(type)),
                    });
                    emit_op(ctx, "ARG_GET", {slot(param_slot), integer_immediate(static_cast<std::int64_t>(arg_index))});
                }
                arg_index++;
            }
            emit_type_hint(ctx, param_slot, type);
            emit_op(ctx, "IMM", {slot(param_slot)});
        }

        if (fn.lowered_body) {
            std::optional<LoweredFunction> lowered = find_lowered_namespace_function(source_name, fn.parameters.size());
            if (!lowered.has_value()) {
                diagnostic(fn, "No bytecode lowering is registered for @lower function `" + source_name + "`");
                emit_op(ctx, "RET");
            } else {
                std::vector<std::string> operands;
                std::optional<std::size_t> out;
                if (lowered->opcode.empty()) {
                    Binding* binding = fn.parameters.empty() ? nullptr : resolve(ctx, fn.parameters.front().name);
                    emit_op(ctx, "RET", {binding == nullptr ? "#null" : slot(binding->slot)});
                    result_.module.functions.push_back(std::move(ctx.function));
                    return;
                }
                if (lowered->returns_value) {
                    out = temp_slot(ctx);
                    operands.push_back(slot(*out));
                }
                for (const Parameter& parameter : fn.parameters) {
                    Binding* binding = resolve(ctx, parameter.name);
                    operands.push_back(binding == nullptr ? "#null" : slot(binding->slot));
                }
                emit_op(ctx, std::string(lowered->opcode), operands);
                if (out.has_value()) {
                    emit_op(ctx, "RET", {slot(*out)});
                } else {
                    emit_op(ctx, "RET");
                }
            }
            result_.module.functions.push_back(std::move(ctx.function));
            return;
        } else if (fn.body) {
            for (const auto& statement : fn.body->statements) {
                emit_statement(ctx, *statement);
            }
        }
        if (self_slot.has_value() && has_decorator(fn.decorators, "constructor")) {
            emit_op(ctx, "RET", {slot(*self_slot)});
        }
        emit_op(ctx, "RET");
        result_.module.functions.push_back(std::move(ctx.function));
    }

    void emit_function_expression(const FunctionExpression& fn, const std::string& name) {
        FunctionContext ctx;
        ctx.function.name = name;
        ctx.function.entry = false;
        std::size_t arg_index = 0;
        for (std::size_t i = 0; i < fn.parameters.size(); i++) {
            const Parameter& parameter = fn.parameters[i];
            Type type = parameter.type ? resolve_type_ref(*parameter.type) : Type::any();
            std::size_t param_slot = allocate_slot(ctx);
            declare(ctx, parameter.name, Binding{param_slot, type, true});
            emit_op(ctx, "ARG_GET", {slot(param_slot), integer_immediate(static_cast<std::int64_t>(arg_index++))});
            emit_type_hint(ctx, param_slot, type);
            emit_op(ctx, "IMM", {slot(param_slot)});
        }
        if (fn.body) {
            for (const auto& statement : fn.body->statements) {
                emit_statement(ctx, *statement);
            }
        }
        emit_op(ctx, "RET");
        result_.module.functions.push_back(std::move(ctx.function));
    }

    const Symbol* next_emitted_function_symbol(const std::string& name) {
        auto overload_it = semantics_.function_overloads.find(name);
        if (overload_it == semantics_.function_overloads.end() || overload_it->second.empty()) {
            return semantics_.symbols.resolve_global(name);
        }
        std::size_t& index = emitted_function_counts_[name];
        if (index >= overload_it->second.size()) {
            return &overload_it->second.back();
        }
        return &overload_it->second[index++];
    }

    void emit_statement(FunctionContext& ctx, const Statement& statement) {
        SourceRangeScope source_scope(ctx, statement);
        if (auto* var = dynamic_cast<const VariableDeclaration*>(&statement)) {
            emit_variable(ctx, *var);
        } else if (auto* destructuring = dynamic_cast<const DestructuringDeclaration*>(&statement)) {
            emit_destructuring(ctx, *destructuring);
        } else if (auto* block = dynamic_cast<const BlockStatement*>(&statement)) {
            emit_block(ctx, *block);
        } else if (auto* ret = dynamic_cast<const ReturnStatement*>(&statement)) {
            if (ret->value) {
                emit_op(ctx, "RET", {emit_expression(ctx, *ret->value)});
            } else {
                emit_op(ctx, "RET");
            }
        } else if (auto* for_in = dynamic_cast<const ForInStatement*>(&statement)) {
            emit_for_in(ctx, *for_in);
        } else if (auto* if_stmt = dynamic_cast<const IfStatement*>(&statement)) {
            emit_if(ctx, *if_stmt);
        } else if (auto* while_stmt = dynamic_cast<const WhileStatement*>(&statement)) {
            emit_while(ctx, *while_stmt);
        } else if (auto* do_while = dynamic_cast<const DoWhileStatement*>(&statement)) {
            emit_do_while(ctx, *do_while);
        } else if (dynamic_cast<const BreakStatement*>(&statement)) {
            if (!ctx.loop_labels.empty()) {
                if (ctx.loop_labels.back().break_flag_slot.has_value()) {
                    emit_op(ctx, "STORE", {slot(*ctx.loop_labels.back().break_flag_slot), "#1"});
                }
                emit_op(ctx, "JMP", {ctx.loop_labels.back().break_label});
            }
        } else if (dynamic_cast<const ContinueStatement*>(&statement)) {
            if (!ctx.loop_labels.empty()) {
                emit_op(ctx, "JMP", {ctx.loop_labels.back().continue_label});
            }
        } else if (auto* throw_stmt = dynamic_cast<const ThrowStatement*>(&statement)) {
            emit_op(ctx, "THROW", {throw_stmt->value ? emit_expression(ctx, *throw_stmt->value) : "#null"});
        } else if (auto* try_stmt = dynamic_cast<const TryStatement*>(&statement)) {
            emit_try(ctx, *try_stmt);
        } else if (auto* label = dynamic_cast<const LabelStatement*>(&statement)) {
            emit_label(ctx, label->name);
        } else if (auto* go = dynamic_cast<const GotoStatement*>(&statement)) {
            emit_op(ctx, "JMP", {go->label});
        } else if (auto* ns = dynamic_cast<const NamespaceDeclaration*>(&statement)) {
            ensure_namespace(ctx, ns->name);
        } else if (auto* expr = dynamic_cast<const ExpressionStatement*>(&statement)) {
            if (expr->expression) {
                emit_expression(ctx, *expr->expression);
            }
        }
    }

    void emit_block(FunctionContext& ctx, const BlockStatement& block) {
        push_scope(ctx);
        for (const auto& statement : block.statements) {
            emit_statement(ctx, *statement);
        }
        pop_scope(ctx);
    }

    void emit_variable(FunctionContext& ctx, const VariableDeclaration& var) {
        Type declared = var.type ? resolve_type_ref(*var.type) :
                        (var.initializer ? expression_type(ctx, var.initializer.get()) : Type::any());
        std::size_t var_slot = allocate_slot(ctx);
        const std::string callable_target = var.initializer ? resolve_function_reference(ctx, *var.initializer) : "";
        declare(ctx, var.name, Binding{var_slot, declared, var.immutable, callable_target, has_decorator(var.decorators, "omitDir")});
        std::string value = callable_target.empty()
                                ? (var.initializer ? emit_expression(ctx, *var.initializer) : "#null")
                                : "#null";
        Type initializer_type = var.initializer ? expression_type(ctx, var.initializer.get()) : Type::unknown();
        if (initializer_type.kind == TypeKind::Struct) {
            const std::size_t copied = temp_slot(ctx);
            emit_op(ctx, "STRUCT_COPY", {slot(copied), value});
            value = slot(copied);
        }
        emit_op(ctx, "STORE", {slot(var_slot), value});
        if (!(declared.kind == TypeKind::Struct &&
              initializer_type.kind == TypeKind::Struct &&
              initializer_type.name != declared.name)) {
            emit_type_hint(ctx, var_slot, declared);
        }
        if (var.immutable) {
            emit_op(ctx, "IMM", {slot(var_slot)});
        }
    }

    std::string emit_defaulted_value(FunctionContext& ctx,
                                     const std::string& value,
                                     const Expression* default_value) {
        if (default_value == nullptr) {
            return value;
        }
        const std::size_t out = temp_slot(ctx);
        const std::size_t is_null = temp_slot(ctx);
        const std::string done = make_label(ctx, "destructure_default_done");
        emit_op(ctx, "STORE", {slot(out), value});
        emit_op(ctx, "IS_NULL", {slot(is_null), value});
        emit_op(ctx, "JMP_IF_NOT", {done, slot(is_null)});
        emit_op(ctx, "STORE", {slot(out), emit_expression(ctx, *default_value)});
        emit_label(ctx, done);
        return slot(out);
    }

    Type pattern_entry_type(FunctionContext& ctx,
                            const Type& source_type,
                            const BindingPatternEntry& entry,
                            std::size_t index) {
        Type inferred = Type::any();
        if (entry.rest) {
            if (source_type.kind == TypeKind::Map) {
                inferred = source_type;
            } else if ((source_type.kind == TypeKind::List || source_type.kind == TypeKind::Set) &&
                       !source_type.arguments.empty()) {
                inferred = Type::list(source_type.arguments.front());
            } else {
                inferred = Type::list(Type::any());
            }
        } else if (source_type.kind == TypeKind::Tuple) {
            inferred = index < source_type.arguments.size() ? source_type.arguments[index] : Type::any();
        } else if ((source_type.kind == TypeKind::List || source_type.kind == TypeKind::Set) &&
                   !source_type.arguments.empty()) {
            inferred = source_type.arguments.front();
        } else if (source_type.kind == TypeKind::Map && source_type.arguments.size() >= 2) {
            inferred = source_type.arguments[1];
        } else if (source_type.kind == TypeKind::Struct && !entry.key.empty()) {
            if (const StructFieldSymbol* field = find_struct_field(semantics_, source_type.name, entry.key)) {
                inferred = field->type;
            }
        }
        if (entry.default_value) {
            Type default_type = expression_type(ctx, entry.default_value.get());
            if (inferred.kind == TypeKind::Null || inferred.kind == TypeKind::Unknown || inferred.kind == TypeKind::Any) {
                inferred = default_type;
            } else if (!is_assignable(inferred, default_type) && !is_assignable(default_type, inferred)) {
                inferred = Type::union_type({inferred, default_type});
            }
        }
        return inferred;
    }

    void emit_pattern_binding(FunctionContext& ctx,
                              const BindingPattern& pattern,
                              const std::string& value,
                              const Type& value_type,
                              bool immutable) {
        if (pattern.kind == BindingPatternKind::Identifier) {
            const std::size_t var_slot = allocate_slot(ctx);
            declare(ctx, pattern.name, Binding{var_slot, value_type, immutable});
            emit_op(ctx, "STORE", {slot(var_slot), value});
            emit_type_hint(ctx, var_slot, value_type);
            if (immutable) {
                emit_op(ctx, "IMM", {slot(var_slot)});
            }
            return;
        }

        for (std::size_t i = 0; i < pattern.entries.size(); i++) {
            const BindingPatternEntry& entry = pattern.entries[i];
            std::string extracted;
            if (pattern.kind == BindingPatternKind::List) {
                const std::size_t out = temp_slot(ctx);
                if (entry.rest) {
                    emit_op(ctx, "LIST_SLICE", {slot(out), value, integer_immediate(static_cast<std::int64_t>(i))});
                } else {
                    emit_op(ctx, "LIST_GET", {slot(out), value, integer_immediate(static_cast<std::int64_t>(i))});
                }
                extracted = slot(out);
            } else {
                if (entry.rest) {
                    extracted = value;
                } else {
                    const std::size_t out = temp_slot(ctx);
                    if (value_type.kind == TypeKind::Struct) {
                        emit_op(ctx, "STRUCT_GET", {slot(out), value, string_immediate(entry.key)});
                    } else {
                        emit_op(ctx, "MAP_GET", {slot(out), value, string_immediate(entry.key)});
                    }
                    extracted = slot(out);
                }
            }
            extracted = emit_defaulted_value(ctx, extracted, entry.default_value.get());
            if (entry.pattern) {
                emit_pattern_binding(ctx,
                                     *entry.pattern,
                                     extracted,
                                     pattern_entry_type(ctx, value_type, entry, i),
                                     immutable);
            }
        }
    }

    void emit_destructuring(FunctionContext& ctx, const DestructuringDeclaration& decl) {
        const std::string value = decl.initializer ? emit_expression(ctx, *decl.initializer) : "#null";
        const Type value_type = decl.initializer ? expression_type(ctx, decl.initializer.get()) : Type::any();
        emit_pattern_binding(ctx, decl.pattern, value, value_type, decl.immutable);
    }

    void emit_if(FunctionContext& ctx, const IfStatement& stmt) {
        const std::string else_label = make_label(ctx, "else");
        const std::string end_label = make_label(ctx, "endif");
        std::string condition = stmt.condition ? emit_expression(ctx, *stmt.condition) : "#false";
        emit_op(ctx, "JMP_IF_NOT", {else_label, condition});
        if (stmt.then_branch) {
            emit_block(ctx, *stmt.then_branch);
        }
        emit_op(ctx, "JMP", {end_label});
        emit_label(ctx, else_label);
        if (stmt.else_branch) {
            emit_block(ctx, *stmt.else_branch);
        }
        emit_label(ctx, end_label);
    }

    void emit_while(FunctionContext& ctx, const WhileStatement& stmt) {
        const std::string loop_label = make_label(ctx, "while");
        const std::string end_label = make_label(ctx, "endwhile");
        const std::string else_done_label = make_label(ctx, "endwhile_else");
        std::optional<std::size_t> break_flag;
        if (stmt.else_branch) {
            break_flag = temp_slot(ctx);
            emit_op(ctx, "STORE", {slot(*break_flag), "#0"});
        }
        emit_label(ctx, loop_label);
        std::string condition = stmt.condition ? emit_expression(ctx, *stmt.condition) : "#false";
        emit_op(ctx, "JMP_IF_NOT", {end_label, condition});
        ctx.loop_labels.push_back({loop_label, end_label, break_flag});
        if (stmt.body) {
            emit_block(ctx, *stmt.body);
        }
        ctx.loop_labels.pop_back();
        emit_op(ctx, "JMP", {loop_label});
        emit_label(ctx, end_label);
        if (stmt.else_branch && break_flag.has_value()) {
            std::size_t cond = temp_slot(ctx);
            emit_op(ctx, "EQ", {slot(cond), slot(*break_flag), "#0"});
            emit_op(ctx, "JMP_IF_NOT", {else_done_label, slot(cond)});
            emit_block(ctx, *stmt.else_branch);
            emit_label(ctx, else_done_label);
        }
    }

    void emit_do_while(FunctionContext& ctx, const DoWhileStatement& stmt) {
        const std::string loop_label = make_label(ctx, "do_while");
        const std::string continue_label = make_label(ctx, "continue_do_while");
        const std::string end_label = make_label(ctx, "end_do_while");
        const std::string else_done_label = make_label(ctx, "end_do_while_else");
        std::optional<std::size_t> break_flag;
        if (stmt.else_branch) {
            break_flag = temp_slot(ctx);
            emit_op(ctx, "STORE", {slot(*break_flag), "#0"});
        }
        emit_label(ctx, loop_label);
        ctx.loop_labels.push_back({continue_label, end_label, break_flag});
        if (stmt.body) {
            emit_block(ctx, *stmt.body);
        }
        ctx.loop_labels.pop_back();
        emit_label(ctx, continue_label);
        std::string condition = stmt.condition ? emit_expression(ctx, *stmt.condition) : "#false";
        emit_op(ctx, "JMP_IF_NOT", {end_label, condition});
        emit_op(ctx, "JMP", {loop_label});
        emit_label(ctx, end_label);
        if (stmt.else_branch && break_flag.has_value()) {
            std::size_t cond = temp_slot(ctx);
            emit_op(ctx, "EQ", {slot(cond), slot(*break_flag), "#0"});
            emit_op(ctx, "JMP_IF_NOT", {else_done_label, slot(cond)});
            emit_block(ctx, *stmt.else_branch);
            emit_label(ctx, else_done_label);
        }
    }

    void emit_try(FunctionContext& ctx, const TryStatement& stmt) {
        const std::string catch_label = make_label(ctx, "catch");
        const std::string finally_label = make_label(ctx, "finally");
        const std::string end_label = make_label(ctx, "endtry");
        emit_op(ctx, "TRY", {stmt.catch_body ? catch_label : finally_label});
        if (stmt.body) {
            emit_block(ctx, *stmt.body);
        }
        emit_op(ctx, "END_TRY");
        if (stmt.finally_body) {
            emit_block(ctx, *stmt.finally_body);
        }
        emit_op(ctx, "JMP", {end_label});
        if (stmt.catch_body) {
            emit_label(ctx, catch_label);
            emit_op(ctx, "CATCH");
            push_scope(ctx);
            if (!stmt.catch_binding.empty()) {
                std::size_t error_slot = allocate_slot(ctx);
                declare(ctx, stmt.catch_binding, Binding{error_slot, Type::error(), false});
                emit_op(ctx, "ERR_GET", {slot(error_slot)});
            }
            for (const auto& statement : stmt.catch_body->statements) {
                emit_statement(ctx, *statement);
            }
            pop_scope(ctx);
            emit_op(ctx, "ERR_CLEAR");
        }
        if (!stmt.catch_body && stmt.finally_body) {
            emit_label(ctx, finally_label);
            emit_block(ctx, *stmt.finally_body);
            emit_op(ctx, "THROW", {"#null"});
        } else if (stmt.finally_body) {
            emit_block(ctx, *stmt.finally_body);
        }
        emit_label(ctx, end_label);
    }

    void emit_for_in(FunctionContext& ctx, const ForInStatement& stmt) {
        push_scope(ctx);
        std::size_t binding_slot = allocate_slot(ctx);
        declare(ctx, stmt.binding, Binding{binding_slot, Type::any(), false});

        std::string iterable;
        if (const RangeExpression* range = range_iterable(stmt.iterable.get())) {
            iterable = emit_range_list(ctx, *range);
        } else {
            iterable = stmt.iterable ? emit_expression(ctx, *stmt.iterable) : "#null";
        }
        std::size_t index_slot = temp_slot(ctx);
        std::size_t len_slot = temp_slot(ctx);
        std::optional<std::size_t> break_flag;
        if (stmt.else_branch) {
            break_flag = temp_slot(ctx);
            emit_op(ctx, "STORE", {slot(*break_flag), "#0"});
        }
        emit_op(ctx, "STORE", {slot(index_slot), "#0"});
        emit_op(ctx, "LIST_LEN", {slot(len_slot), iterable});
        const std::string loop_label = make_label(ctx, "for_list");
        const std::string continue_label = make_label(ctx, "continue_for_list");
        const std::string end_label = make_label(ctx, "end_for_list");
        emit_label(ctx, loop_label);
        emit_op(ctx, "JMP_GTE", {end_label, slot(index_slot), slot(len_slot)});
        emit_op(ctx, "LIST_GET", {slot(binding_slot), iterable, slot(index_slot)});
        ctx.loop_labels.push_back({continue_label, end_label, break_flag});
        if (stmt.body) {
            emit_block(ctx, *stmt.body);
        }
        ctx.loop_labels.pop_back();
        emit_label(ctx, continue_label);
        emit_op(ctx, "INC", {slot(index_slot), slot(index_slot)});
        emit_op(ctx, "JMP", {loop_label});
        emit_label(ctx, end_label);
        if (stmt.else_branch && break_flag.has_value()) {
            const std::string else_done_label = make_label(ctx, "end_for_else");
            std::size_t cond = temp_slot(ctx);
            emit_op(ctx, "EQ", {slot(cond), slot(*break_flag), "#0"});
            emit_op(ctx, "JMP_IF_NOT", {else_done_label, slot(cond)});
            emit_block(ctx, *stmt.else_branch);
            emit_label(ctx, else_done_label);
        }
        pop_scope(ctx);
    }

    std::string emit_expression(FunctionContext& ctx, const Expression& expr) {
        SourceRangeScope source_scope(ctx, expr);
        if (auto* ident = dynamic_cast<const IdentifierExpression*>(&expr)) {
            if (Binding* binding = resolve(ctx, ident->name)) {
                if (!binding->callable_target.empty()) {
                    diagnostic(*ident, "Function reference `" + ident->name + "` cannot be used as a runtime value here");
                    return "#null";
                }
                return slot(binding->slot);
            }
            if (const Symbol* symbol = semantics_.symbols.resolve_global(ident->name);
                symbol != nullptr && symbol->kind == SymbolKind::Namespace) {
                return slot(ensure_namespace(ctx, ident->name));
            }
            diagnostic(*ident, "Unknown identifier during emission: " + ident->name);
            return "#null";
        }
        if (auto* lit = dynamic_cast<const LiteralExpression*>(&expr)) {
            return emit_literal(*lit);
        }
        if (auto* doc = dynamic_cast<const DocumentExpression*>(&expr)) {
            return emit_document(ctx, *doc);
        }
        if (auto* unary = dynamic_cast<const UnaryExpression*>(&expr)) {
            return emit_unary(ctx, *unary);
        }
        if (auto* binary = dynamic_cast<const BinaryExpression*>(&expr)) {
            return emit_binary(ctx, *binary);
        }
        if (auto* assignment = dynamic_cast<const AssignmentExpression*>(&expr)) {
            return emit_assignment(ctx, *assignment);
        }
        if (auto* conditional = dynamic_cast<const ConditionalExpression*>(&expr)) {
            return emit_conditional(ctx, *conditional);
        }
        if (auto* type_check = dynamic_cast<const TypeCheckExpression*>(&expr)) {
            return emit_type_check(ctx, *type_check);
        }
        if (auto* cast = dynamic_cast<const CastExpression*>(&expr)) {
            return emit_cast(ctx, *cast);
        }
        if (auto* spread = dynamic_cast<const SpreadExpression*>(&expr)) {
            return spread->value ? emit_expression(ctx, *spread->value) : "#null";
        }
        if (auto* call = dynamic_cast<const CallExpression*>(&expr)) {
            return emit_call(ctx, *call);
        }
        if (auto* fn = dynamic_cast<const FunctionExpression*>(&expr)) {
            diagnostic(*fn, "Inline functions cannot be materialized as runtime values here");
            return "#null";
        }
        if (auto* member = dynamic_cast<const MemberExpression*>(&expr)) {
            return emit_member(ctx, *member);
        }
        if (auto* index = dynamic_cast<const IndexExpression*>(&expr)) {
            return emit_index(ctx, *index);
        }
        if (auto* list = dynamic_cast<const ListExpression*>(&expr)) {
            return emit_list(ctx, *list);
        }
        if (auto* map = dynamic_cast<const MapExpression*>(&expr)) {
            return emit_map(ctx, *map);
        }
        if (auto* set = dynamic_cast<const SetExpression*>(&expr)) {
            return emit_set(ctx, *set);
        }
        if (auto* vec = dynamic_cast<const VectorExpression*>(&expr)) {
            return emit_vector(ctx, *vec);
        }
        if (auto* mat = dynamic_cast<const MatrixExpression*>(&expr)) {
            return emit_matrix(ctx, *mat);
        }
        if (auto* range = dynamic_cast<const RangeExpression*>(&expr)) {
            return emit_range_list(ctx, *range);
        }
        return "#null";
    }

    std::string emit_literal(const LiteralExpression& literal) const {
        switch (literal.token.kind) {
            case TokenKind::Integer:
            case TokenKind::Float:
                return "#" + literal.token.lexeme;
            case TokenKind::String:
                return string_immediate(literal.token.lexeme);
            case TokenKind::Char:
                return char_immediate(literal.token.lexeme);
            case TokenKind::KeywordTrue:
                return "#true";
            case TokenKind::KeywordFalse:
                return "#false";
            case TokenKind::KeywordNull:
                return "#null";
            default:
                return "#null";
        }
    }

    std::string emit_template_string(FunctionContext& ctx, const std::vector<DocumentTemplateSegment>& segments) {
        std::string current;
        bool initialized = false;

        auto append_part = [&](const std::string& part) {
            if (!initialized) {
                current = part;
                initialized = true;
                return;
            }
            const std::size_t out = temp_slot(ctx);
            emit_op(ctx, "STR_CONCAT", {slot(out), current, part});
            current = slot(out);
        };

        for (const DocumentTemplateSegment& segment : segments) {
            if (segment.expression) {
                const std::string value = emit_expression(ctx, *segment.expression);
                const std::size_t text_slot = temp_slot(ctx);
                emit_op(ctx, "CAST_STRING", {slot(text_slot), value});
                append_part(slot(text_slot));
            } else if (!segment.text.empty()) {
                append_part(string_immediate(segment.text));
            }
        }

        return initialized ? current : string_immediate("");
    }

    std::string emit_document(FunctionContext& ctx, const DocumentExpression& doc) {
        if (doc.format == "String") {
            return emit_template_string(ctx, doc.segments);
        }

        if (doc.value) {
            if (doc.format == "JSON") {
                return emit_expression(ctx, *doc.value);
            }
            const std::string source = emit_expression(ctx, *doc.value);
            const std::size_t out = temp_slot(ctx);
            const std::string opcode = doc.format + "_PARSE";
            emit_op(ctx, opcode, {slot(out), source});
            return slot(out);
        }

        const std::string source = emit_template_string(ctx, doc.segments);
        const std::size_t out = temp_slot(ctx);
        if (doc.format == "JSON") {
            emit_op(ctx, "JSON_STR_LOAD", {slot(out), source});
        } else {
            emit_op(ctx, doc.format + "_PARSE", {slot(out), source});
        }
        return slot(out);
    }

    std::string emit_conditional(FunctionContext& ctx, const ConditionalExpression& conditional) {
        const std::size_t out = temp_slot(ctx);
        const std::string else_label = make_label(ctx, "conditional_else");
        const std::string end_label = make_label(ctx, "conditional_end");
        const std::string condition = conditional.condition ? emit_expression(ctx, *conditional.condition) : "#false";
        emit_op(ctx, "JMP_IF_NOT", {else_label, condition});
        emit_op(ctx, "STORE", {slot(out), conditional.then_branch ? emit_expression(ctx, *conditional.then_branch) : "#null"});
        emit_op(ctx, "JMP", {end_label});
        emit_label(ctx, else_label);
        emit_op(ctx, "STORE", {slot(out), conditional.else_branch ? emit_expression(ctx, *conditional.else_branch) : "#null"});
        emit_label(ctx, end_label);
        return slot(out);
    }

    std::string emit_type_check(FunctionContext& ctx, const TypeCheckExpression& type_check) {
        const std::size_t out = temp_slot(ctx);
        const Type target = resolve_type_ref(type_check.target_type);
        emit_op(ctx, "TYPE_IS", {
            slot(out),
            type_check.value ? emit_expression(ctx, *type_check.value) : "#null",
            string_immediate(type_to_bytecode_name(target)),
        });
        return slot(out);
    }

    std::string emit_cast(FunctionContext& ctx, const CastExpression& cast) {
        const Type target = resolve_type_ref(cast.target_type);
        const std::string value = cast.value ? emit_expression(ctx, *cast.value) : "#null";
        std::string opcode;
        switch (target.kind) {
            case TypeKind::Integer:
                opcode = "CAST_INT";
                break;
            case TypeKind::Float:
            case TypeKind::Number:
                opcode = "CAST_FLOAT";
                break;
            case TypeKind::Boolean:
                opcode = "CAST_BOOL";
                break;
            case TypeKind::String:
                opcode = "CAST_STRING";
                break;
            default:
                break;
        }
        const std::size_t out = temp_slot(ctx);
        if (!opcode.empty()) {
            emit_op(ctx, opcode, {slot(out), value});
        } else {
            emit_op(ctx, "STORE", {slot(out), value});
            emit_type_hint(ctx, out, target);
        }
        return slot(out);
    }

    std::string emit_unary(FunctionContext& ctx, const UnaryExpression& unary) {
        std::string value = unary.operand ? emit_expression(ctx, *unary.operand) : "#null";
        if (unary.op.kind == TokenKind::Plus) {
            return value;
        }
        std::size_t out = temp_slot(ctx);
        const std::string opcode =
            (unary.op.kind == TokenKind::Bang || unary.op.kind == TokenKind::KeywordNot ||
             unary.op.kind == TokenKind::Tilde)
                ? "NOT"
                : "NEG";
        emit_op(ctx, opcode, {slot(out), value});
        return slot(out);
    }

    std::string emit_binary(FunctionContext& ctx, const BinaryExpression& binary) {
        Type lhs_type = expression_type(ctx, binary.left.get());
        Type rhs_type = expression_type(ctx, binary.right.get());
        if (std::optional<std::string> custom = emit_custom_binary_operator(ctx, binary, lhs_type, rhs_type)) {
            return *custom;
        }
        if (binary.op.kind == TokenKind::Probabilistic) {
            return emit_probabilistic_operator(ctx, binary);
        }
        if (binary.op.kind == TokenKind::NullCoalesce) {
            return emit_null_coalesce(ctx, binary);
        }
        if (binary.op.kind == TokenKind::PipeForward) {
            return emit_pipeline(ctx, binary);
        }
        std::string lhs = binary.left ? emit_expression(ctx, *binary.left) : "#null";
        std::string rhs = binary.right ? emit_expression(ctx, *binary.right) : "#null";
        if (binary.op.kind == TokenKind::KeywordIn || binary.op.kind == TokenKind::Colon) {
            return emit_membership_operator(ctx, binary, lhs, rhs, rhs_type);
        }
        std::string opcode;
        switch (binary.op.kind) {
            case TokenKind::Plus:
                opcode = (is_string_expression(ctx, binary.left.get()) ||
                          is_string_expression(ctx, binary.right.get())) ? "STR_CONCAT" : "ADD";
                break;
            case TokenKind::Minus: opcode = "SUB"; break;
            case TokenKind::Star: opcode = "MUL"; break;
            case TokenKind::Slash:
                opcode = (lhs_type.kind == TypeKind::String || rhs_type.kind == TypeKind::String) ? "PATH_JOIN" : "DIV";
                break;
            case TokenKind::Percent: opcode = "MOD"; break;
            case TokenKind::EqualEqual: opcode = "EQ"; break;
            case TokenKind::BangEqual: opcode = "NEQ"; break;
            case TokenKind::LeftAngle: opcode = "LT"; break;
            case TokenKind::LessEqual: opcode = "LTE"; break;
            case TokenKind::RightAngle: opcode = "GT"; break;
            case TokenKind::GreaterEqual: opcode = "GTE"; break;
            case TokenKind::Amp: opcode = "AND"; break;
            case TokenKind::Pipe: opcode = "OR"; break;
            case TokenKind::Caret: opcode = "XOR"; break;
            case TokenKind::ShiftLeft: opcode = "SHL"; break;
            case TokenKind::ShiftRight: opcode = "SHR"; break;
            case TokenKind::AndAnd:
            case TokenKind::KeywordAnd:
                opcode = "AND";
                break;
            case TokenKind::OrOr:
            case TokenKind::KeywordOr:
                opcode = "OR";
                break;
            default: opcode = "ADD"; break;
        }
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, opcode, {slot(out), lhs, rhs});
        return slot(out);
    }

    std::string emit_probabilistic_operator(FunctionContext& ctx, const BinaryExpression& binary) {
        const std::string probability = binary.left ? emit_expression(ctx, *binary.left) : "#0";
        const std::size_t sample = temp_slot(ctx);
        const std::size_t should_run = temp_slot(ctx);
        const std::string done_label = make_label(ctx, "prob_done");
        emit_op(ctx, "RAND_RANDOM", {slot(sample)});
        emit_op(ctx, "LT", {slot(should_run), slot(sample), probability});
        emit_op(ctx, "JMP_IF_NOT", {done_label, slot(should_run)});
        if (binary.right) {
            emit_expression(ctx, *binary.right);
        }
        emit_label(ctx, done_label);
        return slot(should_run);
    }

    std::string emit_null_coalesce(FunctionContext& ctx, const BinaryExpression& binary) {
        const std::size_t out = temp_slot(ctx);
        const std::size_t is_null = temp_slot(ctx);
        const std::string done = make_label(ctx, "coalesce_done");
        const std::string lhs = binary.left ? emit_expression(ctx, *binary.left) : "#null";
        emit_op(ctx, "STORE", {slot(out), lhs});
        emit_op(ctx, "IS_NULL", {slot(is_null), lhs});
        emit_op(ctx, "JMP_IF_NOT", {done, slot(is_null)});
        emit_op(ctx, "STORE", {slot(out), binary.right ? emit_expression(ctx, *binary.right) : "#null"});
        emit_label(ctx, done);
        return slot(out);
    }

    std::string emit_pipeline(FunctionContext& ctx, const BinaryExpression& binary) {
        const std::string piped = binary.left ? emit_expression(ctx, *binary.left) : "#null";
        const CallExpression* call = dynamic_cast<const CallExpression*>(binary.right.get());
        const Expression* callee_expr = call != nullptr ? call->callee.get() : binary.right.get();
        const std::string callee = callable_target_name(ctx, callee_expr);
        CallExpression dummy_call;
        const Symbol* symbol = resolve_call_symbol(callee, call != nullptr ? *call : dummy_call);
        if (symbol == nullptr || symbol->kind != SymbolKind::Function) {
            diagnostic(binary, "Pipeline target is not a known function: " + callee);
            return "#null";
        }
        emit_op(ctx, "ARG", {piped});
        if (call != nullptr) {
            for (const CallArgument& argument : call->arguments) {
                emit_op(ctx, argument.name.empty() ? "ARG" : "KWARG",
                        argument.name.empty()
                            ? std::vector<std::string>{emit_call_argument_value(ctx, argument)}
                            : std::vector<std::string>{string_immediate(argument.name), emit_call_argument_value(ctx, argument)});
            }
        }
        emit_op(ctx, "CALL", {symbol->emitted_name});
        const std::size_t out = temp_slot(ctx);
        emit_op(ctx, "POP", {slot(out)});
        return slot(out);
    }

    std::optional<std::string> emit_custom_binary_operator(FunctionContext& ctx,
                                                           const BinaryExpression& binary,
                                                           const Type& lhs_type,
                                                           const Type& rhs_type) {
        const std::string op_name = binary.op.kind == TokenKind::Colon ? "in" : binary.op.lexeme;
        const Type* owner_type = lhs_type.kind == TypeKind::Struct ? &lhs_type : nullptr;
        if ((binary.op.kind == TokenKind::KeywordIn || binary.op.kind == TokenKind::Colon) &&
            rhs_type.kind == TypeKind::Struct) {
            owner_type = &rhs_type;
        }
        if (owner_type == nullptr) {
            return std::nullopt;
        }
        const Symbol* method = find_struct_method(semantics_, owner_type->name, op_name, false);
        if (method == nullptr && binary.op.kind == TokenKind::Colon) {
            method = find_struct_method(semantics_, owner_type->name, ":", false);
        }
        if (method == nullptr || !method->operator_method) {
            return std::nullopt;
        }
        const std::string lhs = binary.left ? emit_expression(ctx, *binary.left) : "#null";
        const std::string rhs = binary.right ? emit_expression(ctx, *binary.right) : "#null";
        emit_op(ctx, "ARG", {lhs});
        emit_op(ctx, "ARG", {rhs});
        emit_op(ctx, "CALL", {method->emitted_name});
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, "POP", {slot(out)});
        return slot(out);
    }

    std::string emit_membership_operator(FunctionContext& ctx,
                                         const BinaryExpression& binary,
                                         const std::string& needle,
                                         const std::string& haystack,
                                         const Type& haystack_type) {
        std::size_t out = temp_slot(ctx);
        switch (haystack_type.kind) {
            case TypeKind::String:
                emit_op(ctx, "STR_FIND", {slot(out), haystack, needle});
                break;
            case TypeKind::List:
            case TypeKind::Tuple:
                emit_op(ctx, "LIST_FIND", {slot(out), haystack, needle});
                break;
            case TypeKind::Map:
                emit_op(ctx, "MAP_HAS", {slot(out), haystack, needle});
                return slot(out);
            case TypeKind::Set:
                emit_op(ctx, "SET_HAS", {slot(out), haystack, needle});
                return slot(out);
            default:
                diagnostic(binary, "Operator `" + binary.op.lexeme + "` requires a String, List, Map, Set, or custom @operator receiver");
                return "#false";
        }
        std::size_t found = temp_slot(ctx);
        emit_op(ctx, "GTE", {slot(found), slot(out), "#0"});
        return slot(found);
    }

    std::string emit_store_assignment_target(FunctionContext& ctx,
                                             const Expression& target_expr,
                                             const std::string& value,
                                             const AssignmentExpression* assignment = nullptr) {
        if (auto* target = dynamic_cast<const IdentifierExpression*>(&target_expr)) {
            Binding* binding = resolve(ctx, target->name);
            if (binding == nullptr) {
                diagnostic(*target, "Unknown assignment target: " + target->name);
                return value;
            }
            std::string stored = value;
            if (assignment != nullptr && assignment->op.kind != TokenKind::Equal) {
                stored = emit_compound_assignment_value(ctx, assignment->op.kind, slot(binding->slot), value);
            }
            emit_op(ctx, "STORE", {slot(binding->slot), stored});
            return slot(binding->slot);
        }
        if (auto* member = dynamic_cast<const MemberExpression*>(&target_expr)) {
            std::string object = member->object ? emit_expression(ctx, *member->object) : "#null";
            std::string stored = value;
            if (assignment != nullptr && assignment->op.kind != TokenKind::Equal) {
                std::size_t current = temp_slot(ctx);
                emit_op(ctx, "STRUCT_GET", {slot(current), object, string_immediate(member->member)});
                stored = emit_compound_assignment_value(ctx, assignment->op.kind, slot(current), value);
            }
            emit_op(ctx, "STRUCT_SET", {object, string_immediate(member->member), stored});
            return object;
        }
        if (auto* index = dynamic_cast<const IndexExpression*>(&target_expr)) {
            std::string object = index->object ? emit_expression(ctx, *index->object) : "#null";
            std::string key = index->index ? emit_expression(ctx, *index->index) : "#0";
            Type object_type = expression_type(ctx, index->object.get());
            std::string stored = value;
            if (assignment != nullptr && assignment->op.kind != TokenKind::Equal) {
                std::size_t current = temp_slot(ctx);
                const std::string get_op = object_type.kind == TypeKind::Map ? "MAP_GET" :
                                           (object_type.kind == TypeKind::Vector ? "VEC_GET" : "LIST_GET");
                emit_op(ctx, get_op, {slot(current), object, key});
                stored = emit_compound_assignment_value(ctx, assignment->op.kind, slot(current), value);
            }
            const std::string set_op = object_type.kind == TypeKind::Map ? "MAP_SET" :
                                       (object_type.kind == TypeKind::Vector ? "VEC_SET" : "LIST_SET");
            emit_op(ctx, set_op, {object, key, stored});
            return object;
        }
        diagnostic(target_expr, "Unsupported assignment target");
        return value;
    }

    std::string emit_destructuring_assignment(FunctionContext& ctx, const AssignmentExpression& assignment) {
        const std::string value = assignment.value ? emit_expression(ctx, *assignment.value) : "#null";
        if (auto* list = dynamic_cast<const ListExpression*>(assignment.target.get())) {
            for (std::size_t i = 0; i < list->elements.size(); i++) {
                const auto& target = list->elements[i];
                if (!target) {
                    continue;
                }
                const std::size_t out = temp_slot(ctx);
                if (auto* spread = dynamic_cast<const SpreadExpression*>(target.get())) {
                    emit_op(ctx, "LIST_SLICE", {slot(out), value, integer_immediate(static_cast<std::int64_t>(i))});
                    if (spread->value) {
                        emit_store_assignment_target(ctx, *spread->value, slot(out));
                    }
                } else {
                    emit_op(ctx, "LIST_GET", {slot(out), value, integer_immediate(static_cast<std::int64_t>(i))});
                    emit_store_assignment_target(ctx, *target, slot(out));
                }
            }
            return value;
        }
        diagnostic(assignment, "Unsupported destructuring assignment target");
        return value;
    }

    std::string emit_assignment(FunctionContext& ctx, const AssignmentExpression& assignment) {
        if (dynamic_cast<ListExpression*>(assignment.target.get()) != nullptr) {
            return emit_destructuring_assignment(ctx, assignment);
        }
        std::string value = assignment.value ? emit_expression(ctx, *assignment.value) : "#null";
        if (dynamic_cast<IdentifierExpression*>(assignment.target.get()) != nullptr ||
            dynamic_cast<MemberExpression*>(assignment.target.get()) != nullptr ||
            dynamic_cast<IndexExpression*>(assignment.target.get()) != nullptr) {
            return emit_store_assignment_target(ctx, *assignment.target, value, &assignment);
        }
        diagnostic(assignment, "Unsupported assignment target");
        return value;
    }

    std::string emit_compound_assignment_value(FunctionContext& ctx,
                                               TokenKind op,
                                               const std::string& lhs,
                                               const std::string& rhs) {
        std::size_t out = temp_slot(ctx);
        std::string opcode = "ADD";
        if (op == TokenKind::MinusEqual) opcode = "SUB";
        else if (op == TokenKind::StarEqual) opcode = "MUL";
        else if (op == TokenKind::SlashEqual) opcode = "DIV";
        else if (op == TokenKind::PercentEqual) opcode = "MOD";
        else if (op == TokenKind::AmpEqual) opcode = "AND";
        else if (op == TokenKind::PipeEqual) opcode = "OR";
        else if (op == TokenKind::CaretEqual) opcode = "XOR";
        else if (op == TokenKind::ShiftLeftEqual) opcode = "SHL";
        else if (op == TokenKind::ShiftRightEqual) opcode = "SHR";
        emit_op(ctx, opcode, {slot(out), lhs, rhs});
        return slot(out);
    }

    std::string emit_member(FunctionContext& ctx, const MemberExpression& member) {
        const std::string name = dotted_name(&member);
        if (const Symbol* symbol = semantics_.symbols.resolve_global(name);
            symbol != nullptr && symbol->kind == SymbolKind::Variable) {
            const std::string root = first_path_segment(name);
            const std::string path = path_after_first_segment(name);
            std::size_t out = temp_slot(ctx);
            emit_op(ctx, "NAMESPACE_GET", {
                slot(out),
                slot(ensure_namespace(ctx, root)),
                string_immediate(path),
            });
            return slot(out);
        }
        std::string object = member.object ? emit_expression(ctx, *member.object) : "#null";
        Type object_type = expression_type(ctx, member.object.get());
        if (std::optional<std::string> extension_ns = extension_namespace_for_type(object_type)) {
            const Symbol* property = semantics_.symbols.resolve_global(*extension_ns + "." + member.member);
            if (property != nullptr &&
                property->kind == SymbolKind::Function &&
                property->property_method) {
                if (property->lowered) {
                    const LoweredExtensionMethod* lowered =
                        find_lowered_extension_method(object_type.kind, member.member, 0);
                    if (lowered != nullptr) {
                        if (lowered->returns_receiver) {
                            return object;
                        }
                        std::size_t out = temp_slot(ctx);
                        emit_op(ctx, std::string(lowered->opcode), {slot(out), object});
                        return slot(out);
                    }
                }
                emit_op(ctx, "ARG", {object});
                emit_op(ctx, "CALL", {property->emitted_name});
                std::size_t out = temp_slot(ctx);
                emit_op(ctx, "POP", {slot(out)});
                return slot(out);
            }
        }
        if (object_type.kind == TypeKind::Struct) {
            const Symbol* method = find_struct_method(semantics_, object_type.name, member.member, false);
            if (method != nullptr && method->kind == SymbolKind::Function &&
                method->property_method && !method->static_method) {
                mark_dynamic_function_reference(ctx, method);
                std::size_t out = temp_slot(ctx);
                emit_op(ctx, "STRUCT_CALL", {slot(out), object, string_immediate(member.member)});
                return slot(out);
            }
        }
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, "STRUCT_GET", {slot(out), object, string_immediate(member.member)});
        return slot(out);
    }

    std::string emit_index(FunctionContext& ctx, const IndexExpression& index) {
        std::string object = index.object ? emit_expression(ctx, *index.object) : "#null";
        std::string key = index.index ? emit_expression(ctx, *index.index) : "#0";
        Type object_type = expression_type(ctx, index.object.get());
        std::size_t out = temp_slot(ctx);
        const std::string opcode = object_type.kind == TypeKind::Map ? "MAP_GET" :
                                   (object_type.kind == TypeKind::Vector ? "VEC_GET" : "LIST_GET");
        emit_op(ctx, opcode, {slot(out), object, key});
        return slot(out);
    }

    std::string emit_lowered_function_call(FunctionContext& ctx,
                                           const CallExpression& call,
                                           const LoweredFunction& lowered,
                                           const std::string& label) {
        if (!expect_argument_count(call, label, lowered.arity)) {
            return std::string("#null");
        }
        if (lowered.opcode.empty()) {
            return call.arguments.empty() ? std::string("#null") : emit_call_argument_value(ctx, call.arguments.front());
        }
        std::vector<std::string> operands;
        std::optional<std::size_t> out;
        if (lowered.returns_value) {
            out = temp_slot(ctx);
            operands.push_back(slot(*out));
        }
        for (const CallArgument& argument : call.arguments) {
            operands.push_back(emit_call_argument_value(ctx, argument));
        }
        emit_op(ctx, std::string(lowered.opcode), operands);
        return out.has_value() ? slot(*out) : std::string("#null");
    }

    std::string emit_call(FunctionContext& ctx, const CallExpression& call) {
        const std::string callee = callable_target_name(ctx, call.callee.get());
        if (callee == "typeof") {
            return emit_typeof_call(ctx, call);
        }
        if (callee == "System.out.print" || callee == "System.out.printLn") {
            std::string arg = call.arguments.empty() ? "#null" : emit_call_argument_value(ctx, call.arguments.front());
            emit_op(ctx, callee.ends_with("printLn") ? "PRINTLN" : "PRINT", {arg});
            return "#null";
        }
        if (std::optional<std::string> io = emit_io_call(ctx, call, callee)) {
            return *io;
        }
        if (callee == "bytecode" || callee == "bytecodeVoid") {
            return emit_bytecode_intrinsic(ctx, call, callee == "bytecodeVoid");
        }
        if (callee == "dir") {
            return emit_dir_call(ctx, call);
        }
        if (lambdas_.contains(callee)) {
            emit_pending_call_arguments(ctx, call);
            emit_op(ctx, "CALL", {callee});
            std::size_t out = temp_slot(ctx);
            emit_op(ctx, "POP", {slot(out)});
            return slot(out);
        }
        if (std::optional<std::string> static_call = emit_struct_static_call(ctx, call, callee)) {
            return *static_call;
        }
        if (std::optional<std::string> namespace_call = emit_namespace_call(ctx, call, callee)) {
            return *namespace_call;
        }
        if (auto* member = dynamic_cast<MemberExpression*>(call.callee.get())) {
            if (std::optional<std::string> collection_call = emit_collection_callback_method_call(ctx, call, *member)) {
                return *collection_call;
            }
        }
        if (auto* member = dynamic_cast<MemberExpression*>(call.callee.get())) {
            if (std::optional<std::string> extension_call = emit_extension_method_call(ctx, call, *member)) {
                return *extension_call;
            }
        }
        if (auto* member = dynamic_cast<MemberExpression*>(call.callee.get())) {
            const std::string owner = dotted_name(member->object.get());
            if (semantics_.source_modules.contains(first_path_segment(owner))) {
                const std::string local_name = member->member;
                if (const Symbol* imported = resolve_call_symbol(local_name, call);
                    imported != nullptr && imported->kind == SymbolKind::Function) {
                    emit_pending_call_arguments(ctx, call);
                    emit_op(ctx, "CALL", {imported->emitted_name});
                    std::size_t out = temp_slot(ctx);
                    emit_op(ctx, "POP", {slot(out)});
                    return slot(out);
                }
            }
        }
        if (auto* member = dynamic_cast<MemberExpression*>(call.callee.get())) {
            if (semantics_.symbols.resolve_global(callee) == nullptr) {
                Type object_type = expression_type(ctx, member->object.get());
                if (object_type.kind == TypeKind::Struct) {
                    mark_dynamic_function_reference(
                        ctx,
                        find_struct_method(semantics_, object_type.name, member->member, false));
                }
                std::string object = member->object ? emit_expression(ctx, *member->object) : "#null";
                emit_pending_call_arguments(ctx, call);
                std::size_t out = temp_slot(ctx);
                emit_op(ctx, "STRUCT_CALL", {slot(out), object, string_immediate(member->member)});
                return slot(out);
            }
        }
        if (const Symbol* symbol = resolve_call_symbol(callee, call)) {
            if (symbol->kind == SymbolKind::Struct) {
                return emit_struct_constructor(ctx, *symbol, call);
            }
            if (symbol->kind == SymbolKind::Function) {
                if (symbol->lowered) {
                    std::optional<LoweredFunction> lowered = find_lowered_namespace_function(symbol->name, call.arguments.size());
                    if (lowered.has_value()) {
                        return emit_lowered_function_call(ctx, call, *lowered, symbol->name);
                    }
                }
                emit_pending_call_arguments(ctx, call);
                emit_op(ctx, "CALL", {symbol->emitted_name});
                std::size_t out = temp_slot(ctx);
                emit_op(ctx, "POP", {slot(out)});
                return slot(out);
            }
        }
        const std::string member = path_after_first_segment(callee);
        if (!member.empty() && semantics_.source_modules.contains(first_path_segment(callee))) {
            if (const Symbol* imported = resolve_call_symbol(member, call);
                imported != nullptr && imported->kind == SymbolKind::Function) {
                emit_pending_call_arguments(ctx, call);
                emit_op(ctx, "CALL", {imported->emitted_name});
                std::size_t out = temp_slot(ctx);
                emit_op(ctx, "POP", {slot(out)});
                return slot(out);
            }
        }
        if (const BytecodeOpInfo* op_info = find_bytecode_callable(callee)) {
            return emit_bytecode_operation_call(ctx, call, *op_info);
        }
        diagnostic(call, "Unknown callable during emission: " + callee);
        return "#null";
    }

    std::optional<std::string> emit_extension_method_call(FunctionContext& ctx,
                                                          const CallExpression& call,
                                                          const MemberExpression& member) {
        Type object_type = expression_type(ctx, member.object.get());
        if (is_mutating_extension_method(object_type.kind, member.member)) {
            return emit_mutating_data_method_call(ctx, call, member, object_type);
        }
        std::optional<std::string> extension_ns = extension_namespace_for_type(object_type);
        if (!extension_ns.has_value()) {
            return std::nullopt;
        }
        const std::string method_name = *extension_ns + "." + member.member;
        const Symbol* symbol = resolve_call_symbol(method_name, call, true);
        if (symbol == nullptr || symbol->kind != SymbolKind::Function) {
            return std::nullopt;
        }
        if (symbol->lowered) {
            const LoweredExtensionMethod* lowered =
                find_lowered_extension_method(object_type.kind, member.member, call.arguments.size());
            if (lowered != nullptr) {
                if (!expect_argument_count(call, method_name, lowered->arity)) {
                    return std::string("#null");
                }
                const std::string receiver = member.object ? emit_expression(ctx, *member.object) : "#null";
                if (lowered->returns_receiver) {
                    return receiver;
                }
                std::vector<std::string> operands;
                const std::size_t out = temp_slot(ctx);
                operands.push_back(slot(out));
                operands.push_back(receiver);
                for (const CallArgument& argument : call.arguments) {
                    operands.push_back(emit_call_argument_value(ctx, argument));
                }
                emit_op(ctx, std::string(lowered->opcode), operands);
                return slot(out);
            }
        }
        emit_op(ctx, "ARG", {member.object ? emit_expression(ctx, *member.object) : "#null"});
        emit_pending_call_arguments(ctx, call);
        emit_op(ctx, "CALL", {symbol->emitted_name});
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, "POP", {slot(out)});
        return slot(out);
    }

    std::optional<std::string> emit_mutating_data_method_call(FunctionContext& ctx,
                                                              const CallExpression& call,
                                                              const MemberExpression& member,
                                                              const Type& object_type) {
        auto* receiver = dynamic_cast<const IdentifierExpression*>(member.object.get());
        if (receiver == nullptr) {
            diagnostic(call, "Mutating method `" + member.member + "` must be called on a mutable local binding");
            return std::string("#null");
        }
        Binding* binding = resolve(ctx, receiver->name);
        if (binding == nullptr) {
            diagnostic(call, "Unknown receiver for mutating method `" + member.member + "`: " + receiver->name);
            return std::string("#null");
        }
        if (binding->immutable) {
            diagnostic(call, "Cannot call mutating method `" + member.member +
                             "` on immutable binding `" + receiver->name + "`");
            return slot(binding->slot);
        }

        const std::string target = slot(binding->slot);
        auto arg = [&](std::size_t index) -> std::string {
            return emit_call_argument_value(ctx, call.arguments[index]);
        };

        switch (object_type.kind) {
            case TypeKind::List:
            case TypeKind::Tuple:
                if (member.member == "push" && expect_argument_count(call, "List.push", 1)) {
                    emit_op(ctx, "LIST_PUSH", {target, arg(0)});
                    return target;
                }
                if (member.member == "pop" && expect_argument_count(call, "List.pop", 0)) {
                    std::size_t out = temp_slot(ctx);
                    emit_op(ctx, "LIST_POP", {slot(out), target});
                    return slot(out);
                }
                if (member.member == "fill" && expect_argument_count(call, "List.fill", 2)) {
                    emit_op(ctx, "LIST_FILL", {target, arg(0), arg(1)});
                    return target;
                }
                if (member.member == "insert" && expect_argument_count(call, "List.insert", 2)) {
                    emit_op(ctx, "LIST_INSERT", {target, arg(0), arg(1)});
                    return target;
                }
                if (member.member == "erase" && expect_argument_count(call, "List.erase", 1)) {
                    emit_op(ctx, "LIST_ERASE", {target, arg(0)});
                    return target;
                }
                if (member.member == "clear" && expect_argument_count(call, "List.clear", 0)) {
                    emit_op(ctx, "LIST_CLEAR", {target});
                    return target;
                }
                if (member.member == "reverse" && expect_argument_count(call, "List.reverse", 0)) {
                    emit_op(ctx, "LIST_REVERSE", {target});
                    return target;
                }
                if (member.member == "sort" && expect_argument_count(call, "List.sort", 0)) {
                    emit_op(ctx, "LIST_SORT", {target});
                    return target;
                }
                if (member.member == "set" && expect_argument_count(call, "List.set", 2)) {
                    emit_op(ctx, "LIST_SET", {target, arg(0), arg(1)});
                    return target;
                }
                return std::string("#null");
            case TypeKind::Map:
                if (member.member == "set" && expect_argument_count(call, "Map.set", 2)) {
                    emit_op(ctx, "MAP_SET", {target, arg(0), arg(1)});
                    return target;
                }
                if (member.member == "delete" && expect_argument_count(call, "Map.delete", 1)) {
                    emit_op(ctx, "MAP_DELETE", {target, arg(0)});
                    return target;
                }
                return std::string("#null");
            case TypeKind::Set:
                if (member.member == "add" && expect_argument_count(call, "Set.add", 1)) {
                    emit_op(ctx, "SET_ADD", {target, arg(0)});
                    return target;
                }
                if (member.member == "delete" && expect_argument_count(call, "Set.delete", 1)) {
                    emit_op(ctx, "SET_DELETE", {target, arg(0)});
                    return target;
                }
                return std::string("#null");
            case TypeKind::Vector:
                if (member.member == "push" && expect_argument_count(call, "Vector.push", 1)) {
                    emit_op(ctx, "VEC_PUSH", {target, arg(0)});
                    return target;
                }
                if (member.member == "set" && expect_argument_count(call, "Vector.set", 2)) {
                    emit_op(ctx, "VEC_SET", {target, arg(0), arg(1)});
                    return target;
                }
                return std::string("#null");
            case TypeKind::Matrix:
                if (member.member == "set" && expect_argument_count(call, "Matrix.set", 2)) {
                    emit_op(ctx, "MAT_SET", {target, arg(0), arg(1)});
                    return target;
                }
                return std::string("#null");
            default:
                return std::nullopt;
        }
    }

    std::string emit_call_argument_value(FunctionContext& ctx, const CallArgument& argument) {
        return argument.value ? emit_expression(ctx, *argument.value) : "#null";
    }

    void emit_pending_call_arguments(FunctionContext& ctx, const CallExpression& call) {
        for (const CallArgument& arg : call.arguments) {
            if (arg.name.empty()) {
                emit_op(ctx, "ARG", {emit_call_argument_value(ctx, arg)});
            } else {
                emit_op(ctx, "KWARG", {string_immediate(arg.name), emit_call_argument_value(ctx, arg)});
            }
        }
    }

    const Symbol* resolve_call_symbol(const std::string& callee,
                                      const CallExpression& call,
                                      bool skip_implicit_receiver = false) const {
        auto overload_it = semantics_.function_overloads.find(callee);
        if (overload_it == semantics_.function_overloads.end()) {
            return semantics_.symbols.resolve_global(callee);
        }
        const Symbol* best = nullptr;
        int best_score = 1000000;
        for (const Symbol& overload : overload_it->second) {
            if (auto score = call_match_score(overload, call, skip_implicit_receiver);
                score.has_value() && *score < best_score) {
                best = &overload;
                best_score = *score;
            }
        }
        if (best != nullptr) {
            return best;
        }
        return overload_it->second.empty() ? nullptr : &overload_it->second.front();
    }

    std::optional<int> call_match_score(const Symbol& symbol,
                                        const CallExpression& call,
                                        bool skip_implicit_receiver = false) const {
        std::size_t positional_count = 0;
        std::vector<std::string> keywords;
        for (const CallArgument& arg : call.arguments) {
            if (arg.name.empty()) {
                positional_count++;
            } else {
                keywords.push_back(arg.name);
            }
        }
        std::size_t positional_seen = 0;
        int score = 0;
        bool skipped_receiver = false;
        for (const ParameterSymbol& parameter : symbol.parameters) {
            if (skip_implicit_receiver && !skipped_receiver && parameter.name == "self") {
                skipped_receiver = true;
                continue;
            }
            bool keyword_supplied = std::find(keywords.begin(), keywords.end(), parameter.name) != keywords.end();
            if (parameter.keyword_only) {
                if (!keyword_supplied && !parameter.has_default) {
                    return std::nullopt;
                }
                if (!keyword_supplied && parameter.has_default) {
                    score += 10;
                } else if (keyword_supplied && parameter.has_default) {
                    score += 1;
                }
                continue;
            }
            if (positional_seen < positional_count) {
                positional_seen++;
                if (parameter.has_default) {
                    score += 1;
                }
            } else if (!keyword_supplied && !parameter.has_default) {
                return std::nullopt;
            } else if (!keyword_supplied && parameter.has_default) {
                score += 10;
            } else if (keyword_supplied && parameter.has_default) {
                score += 1;
            }
        }
        if (positional_seen < positional_count) {
            return std::nullopt;
        }
        for (const std::string& keyword : keywords) {
            bool found = false;
            skipped_receiver = false;
            for (const ParameterSymbol& parameter : symbol.parameters) {
                if (skip_implicit_receiver && !skipped_receiver && parameter.name == "self") {
                    skipped_receiver = true;
                    continue;
                }
                if (parameter.name == keyword) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                return std::nullopt;
            }
        }
        return score;
    }

    std::string resolve_function_reference(FunctionContext& ctx, const Expression& expr) const {
        if (auto* fn = dynamic_cast<const FunctionExpression*>(&expr)) {
            return fn->generated_name;
        }
        if (auto* ident = dynamic_cast<const IdentifierExpression*>(&expr)) {
            if (const Binding* binding = resolve(ctx, ident->name); binding != nullptr && !binding->callable_target.empty()) {
                return binding->callable_target;
            }
            if (const Symbol* symbol = semantics_.symbols.resolve_global(ident->name);
                symbol != nullptr && symbol->kind == SymbolKind::Function) {
                return ident->name;
            }
        }
        if (auto* member = dynamic_cast<const MemberExpression*>(&expr)) {
            const std::string name = dotted_name(member);
            if (const Symbol* symbol = semantics_.symbols.resolve_global(name);
                symbol != nullptr && symbol->kind == SymbolKind::Function) {
                return name;
            }
            if (std::optional<std::string> io = io_callable_target(name)) {
                return *io;
            }
        }
        return "";
    }

    std::string callable_target_name(FunctionContext& ctx, const Expression* expr) const {
        if (expr != nullptr) {
            if (auto target = resolve_function_reference(ctx, *expr); !target.empty()) {
                return target;
            }
        }
        return dotted_name(expr);
    }

    std::vector<std::string> dir_entries_for_scope(FunctionContext& ctx) const {
        std::set<std::string> entries;
        for (const auto& [name, overloads] : semantics_.function_overloads) {
            if (name.find('.') == std::string::npos) {
                if (!overloads.empty() && std::all_of(overloads.begin(), overloads.end(), [](const Symbol& symbol) {
                        return symbol.omit_dir;
                    })) {
                    continue;
                }
                entries.insert(name);
            }
        }
        for (const auto& scope : ctx.scopes) {
            for (const auto& [name, binding] : scope) {
                if (!binding.callable_target.empty() && !binding.omit_dir) {
                    entries.insert(name);
                }
            }
        }
        return {entries.begin(), entries.end()};
    }

    std::vector<std::string> dir_entries_for_type(const Type& type) const {
        std::set<std::string> entries;
        if (std::optional<std::string> extension_ns = extension_namespace_for_type(type)) {
            const std::string prefix = *extension_ns + ".";
            for (const auto& [name, overloads] : semantics_.function_overloads) {
                if (name.rfind(prefix, 0) == 0) {
                    if (!overloads.empty() && std::all_of(overloads.begin(), overloads.end(), [](const Symbol& symbol) {
                            return symbol.omit_dir;
                        })) {
                        continue;
                    }
                    entries.insert(name.substr(prefix.size()));
                }
            }
        }
        if (type.kind == TypeKind::Struct) {
            if (const Symbol* st = semantics_.symbols.resolve_global(type.name); st != nullptr) {
                for (const StructFieldSymbol& field : st->fields) {
                    if (field.omit_dir) {
                        continue;
                    }
                    entries.insert(field.name);
                }
            }
            const std::string prefix = type.name + ".";
            for (const auto& [name, overloads] : semantics_.function_overloads) {
                if (name.rfind(prefix, 0) == 0) {
                    if (!overloads.empty() && std::all_of(overloads.begin(), overloads.end(), [](const Symbol& symbol) {
                            return symbol.omit_dir;
                        })) {
                        continue;
                    }
                    entries.insert(name.substr(prefix.size()));
                }
            }
        }
        return {entries.begin(), entries.end()};
    }

    std::string emit_string_list(FunctionContext& ctx, const std::vector<std::string>& entries) {
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, "LIST_NEW", {slot(out), "#0"});
        for (const std::string& entry : entries) {
            emit_op(ctx, "LIST_PUSH", {slot(out), string_immediate(entry)});
        }
        return slot(out);
    }

    std::string emit_dir_call(FunctionContext& ctx, const CallExpression& call) {
        if (call.arguments.empty()) {
            return emit_string_list(ctx, dir_entries_for_scope(ctx));
        }
        if (call.arguments.size() > 1) {
            diagnostic(call, "dir expects 0 or 1 argument(s)");
            return "#null";
        }
        return emit_string_list(ctx, dir_entries_for_type(expression_type(ctx, call.arguments.front().value.get())));
    }

    std::size_t callback_parameter_count(FunctionContext& ctx, const Expression& callback) const {
        if (auto* fn = dynamic_cast<const FunctionExpression*>(&callback)) {
            return fn->parameters.size();
        }
        const std::string target = resolve_function_reference(ctx, callback);
        if (auto it = lambdas_.find(target); it != lambdas_.end()) {
            return it->second->parameters.size();
        }
        auto overload_it = semantics_.function_overloads.find(target);
        if (overload_it != semantics_.function_overloads.end() && !overload_it->second.empty()) {
            return overload_it->second.front().parameters.size();
        }
        if (const Symbol* symbol = semantics_.symbols.resolve_global(target);
            symbol != nullptr && symbol->kind == SymbolKind::Function) {
            return symbol->parameters.size();
        }
        return 0;
    }

    std::string callback_target(FunctionContext& ctx, const Expression& callback, const CallExpression& call) {
        const std::string target = resolve_function_reference(ctx, callback);
        if (target.empty()) {
            diagnostic(call, "Collection callback must be a named or inline function");
        }
        return target;
    }

    std::optional<std::string> emit_collection_callback_method_call(FunctionContext& ctx,
                                                                    const CallExpression& call,
                                                                    const MemberExpression& member) {
        const Type object_type = expression_type(ctx, member.object.get());
        if (object_type.kind == TypeKind::List || object_type.kind == TypeKind::Tuple) {
            if (member.member == "filter") {
                if (call.arguments.empty() || call.arguments.front().value == nullptr) {
                    return std::string("#null");
                }
                return emit_list_filter(ctx, *member.object, call);
            }
            if (member.member == "map") {
                if (call.arguments.empty() || call.arguments.front().value == nullptr) {
                    return std::string("#null");
                }
                return emit_list_map(ctx, *member.object, call);
            }
            if (member.member == "reduce") {
                if (call.arguments.empty() || call.arguments.front().value == nullptr) {
                    return std::string("#null");
                }
                return emit_list_reduce(ctx, *member.object, call);
            }
        }
        if (object_type.kind == TypeKind::Vector) {
            if (member.member == "filter") {
                if (call.arguments.empty() || call.arguments.front().value == nullptr) {
                    return std::string("#null");
                }
                return emit_vector_filter(ctx, *member.object, call);
            }
            if (member.member == "map") {
                if (call.arguments.empty() || call.arguments.front().value == nullptr) {
                    return std::string("#null");
                }
                return emit_vector_map(ctx, *member.object, call);
            }
            if (member.member == "reduce") {
                if (call.arguments.empty() || call.arguments.front().value == nullptr) {
                    return std::string("#null");
                }
                return emit_vector_reduce(ctx, *member.object, call);
            }
        }
        return std::nullopt;
    }

    std::string emit_list_filter(FunctionContext& ctx, const Expression& source, const CallExpression& call) {
        const std::string target_name = callback_target(ctx, *call.arguments.front().value, call);
        const std::size_t callback_arity = callback_parameter_count(ctx, *call.arguments.front().value);
        const std::string input = emit_expression(ctx, source);
        std::size_t out = temp_slot(ctx);
        std::size_t idx = temp_slot(ctx);
        std::size_t len = temp_slot(ctx);
        std::size_t item = temp_slot(ctx);
        std::size_t pred = temp_slot(ctx);
        emit_op(ctx, "LIST_NEW", {slot(out), "#0"});
        emit_op(ctx, "STORE", {slot(idx), "#0"});
        emit_op(ctx, "LIST_LEN", {slot(len), input});
        const std::string loop = make_label(ctx, "list_filter");
        const std::string skip = make_label(ctx, "list_filter_skip");
        const std::string end = make_label(ctx, "list_filter_end");
        emit_label(ctx, loop);
        emit_op(ctx, "JMP_GTE", {end, slot(idx), slot(len)});
        emit_op(ctx, "LIST_GET", {slot(item), input, slot(idx)});
        emit_op(ctx, "ARG", {slot(item)});
        if (callback_arity >= 2) {
            emit_op(ctx, "ARG", {slot(idx)});
        }
        emit_op(ctx, "CALL", {target_name});
        emit_op(ctx, "POP", {slot(pred)});
        emit_op(ctx, "JMP_IF_NOT", {skip, slot(pred)});
        emit_op(ctx, "LIST_PUSH", {slot(out), slot(item)});
        emit_label(ctx, skip);
        emit_op(ctx, "INC", {slot(idx), slot(idx)});
        emit_op(ctx, "JMP", {loop});
        emit_label(ctx, end);
        return slot(out);
    }

    std::string emit_list_map(FunctionContext& ctx, const Expression& source, const CallExpression& call) {
        const std::string target_name = callback_target(ctx, *call.arguments.front().value, call);
        const std::size_t callback_arity = callback_parameter_count(ctx, *call.arguments.front().value);
        const std::string input = emit_expression(ctx, source);
        std::size_t out = temp_slot(ctx);
        std::size_t idx = temp_slot(ctx);
        std::size_t len = temp_slot(ctx);
        std::size_t item = temp_slot(ctx);
        std::size_t mapped = temp_slot(ctx);
        emit_op(ctx, "LIST_NEW", {slot(out), "#0"});
        emit_op(ctx, "STORE", {slot(idx), "#0"});
        emit_op(ctx, "LIST_LEN", {slot(len), input});
        const std::string loop = make_label(ctx, "list_map");
        const std::string end = make_label(ctx, "list_map_end");
        emit_label(ctx, loop);
        emit_op(ctx, "JMP_GTE", {end, slot(idx), slot(len)});
        emit_op(ctx, "LIST_GET", {slot(item), input, slot(idx)});
        emit_op(ctx, "ARG", {slot(item)});
        if (callback_arity >= 2) {
            emit_op(ctx, "ARG", {slot(idx)});
        }
        emit_op(ctx, "CALL", {target_name});
        emit_op(ctx, "POP", {slot(mapped)});
        emit_op(ctx, "LIST_PUSH", {slot(out), slot(mapped)});
        emit_op(ctx, "INC", {slot(idx), slot(idx)});
        emit_op(ctx, "JMP", {loop});
        emit_label(ctx, end);
        return slot(out);
    }

    std::string emit_list_reduce(FunctionContext& ctx, const Expression& source, const CallExpression& call) {
        const std::string target_name = callback_target(ctx, *call.arguments.front().value, call);
        const std::size_t callback_arity = callback_parameter_count(ctx, *call.arguments.front().value);
        const std::string input = emit_expression(ctx, source);
        std::size_t idx = temp_slot(ctx);
        std::size_t len = temp_slot(ctx);
        std::size_t item = temp_slot(ctx);
        std::size_t acc = temp_slot(ctx);
        emit_op(ctx, "LIST_LEN", {slot(len), input});
        if (call.arguments.size() >= 2 && call.arguments[1].value) {
            emit_op(ctx, "STORE", {slot(acc), emit_call_argument_value(ctx, call.arguments[1])});
            emit_op(ctx, "STORE", {slot(idx), "#0"});
        } else {
            emit_op(ctx, "STORE", {slot(idx), "#0"});
            emit_op(ctx, "LIST_GET", {slot(acc), input, slot(idx)});
            emit_op(ctx, "INC", {slot(idx), slot(idx)});
        }
        const std::string loop = make_label(ctx, "list_reduce");
        const std::string end = make_label(ctx, "list_reduce_end");
        emit_label(ctx, loop);
        emit_op(ctx, "JMP_GTE", {end, slot(idx), slot(len)});
        emit_op(ctx, "LIST_GET", {slot(item), input, slot(idx)});
        emit_op(ctx, "ARG", {slot(acc)});
        emit_op(ctx, "ARG", {slot(item)});
        if (callback_arity >= 3) {
            emit_op(ctx, "ARG", {slot(idx)});
        }
        emit_op(ctx, "CALL", {target_name});
        emit_op(ctx, "POP", {slot(acc)});
        emit_op(ctx, "INC", {slot(idx), slot(idx)});
        emit_op(ctx, "JMP", {loop});
        emit_label(ctx, end);
        return slot(acc);
    }

    std::string emit_vector_filter(FunctionContext& ctx, const Expression& source, const CallExpression& call) {
        const std::string target_name = callback_target(ctx, *call.arguments.front().value, call);
        const std::size_t callback_arity = callback_parameter_count(ctx, *call.arguments.front().value);
        const std::string input = emit_expression(ctx, source);
        std::size_t out = temp_slot(ctx);
        std::size_t idx = temp_slot(ctx);
        std::size_t len = temp_slot(ctx);
        std::size_t item = temp_slot(ctx);
        std::size_t pred = temp_slot(ctx);
        emit_op(ctx, "VEC_NEW", {slot(out), "#0"});
        emit_op(ctx, "STORE", {slot(idx), "#0"});
        emit_op(ctx, "VEC_LEN", {slot(len), input});
        const std::string loop = make_label(ctx, "vector_filter");
        const std::string skip = make_label(ctx, "vector_filter_skip");
        const std::string end = make_label(ctx, "vector_filter_end");
        emit_label(ctx, loop);
        emit_op(ctx, "JMP_GTE", {end, slot(idx), slot(len)});
        emit_op(ctx, "VEC_GET", {slot(item), input, slot(idx)});
        emit_op(ctx, "ARG", {slot(item)});
        if (callback_arity >= 2) {
            emit_op(ctx, "ARG", {slot(idx)});
        }
        emit_op(ctx, "CALL", {target_name});
        emit_op(ctx, "POP", {slot(pred)});
        emit_op(ctx, "JMP_IF_NOT", {skip, slot(pred)});
        emit_op(ctx, "VEC_PUSH", {slot(out), slot(item)});
        emit_label(ctx, skip);
        emit_op(ctx, "INC", {slot(idx), slot(idx)});
        emit_op(ctx, "JMP", {loop});
        emit_label(ctx, end);
        return slot(out);
    }

    std::string emit_vector_map(FunctionContext& ctx, const Expression& source, const CallExpression& call) {
        const std::string target_name = callback_target(ctx, *call.arguments.front().value, call);
        const std::size_t callback_arity = callback_parameter_count(ctx, *call.arguments.front().value);
        const std::string input = emit_expression(ctx, source);
        std::size_t out = temp_slot(ctx);
        std::size_t idx = temp_slot(ctx);
        std::size_t len = temp_slot(ctx);
        std::size_t item = temp_slot(ctx);
        std::size_t mapped = temp_slot(ctx);
        emit_op(ctx, "VEC_NEW", {slot(out), "#0"});
        emit_op(ctx, "STORE", {slot(idx), "#0"});
        emit_op(ctx, "VEC_LEN", {slot(len), input});
        const std::string loop = make_label(ctx, "vector_map");
        const std::string end = make_label(ctx, "vector_map_end");
        emit_label(ctx, loop);
        emit_op(ctx, "JMP_GTE", {end, slot(idx), slot(len)});
        emit_op(ctx, "VEC_GET", {slot(item), input, slot(idx)});
        emit_op(ctx, "ARG", {slot(item)});
        if (callback_arity >= 2) {
            emit_op(ctx, "ARG", {slot(idx)});
        }
        emit_op(ctx, "CALL", {target_name});
        emit_op(ctx, "POP", {slot(mapped)});
        emit_op(ctx, "VEC_PUSH", {slot(out), slot(mapped)});
        emit_op(ctx, "INC", {slot(idx), slot(idx)});
        emit_op(ctx, "JMP", {loop});
        emit_label(ctx, end);
        return slot(out);
    }

    std::string emit_vector_reduce(FunctionContext& ctx, const Expression& source, const CallExpression& call) {
        const std::string target_name = callback_target(ctx, *call.arguments.front().value, call);
        const std::size_t callback_arity = callback_parameter_count(ctx, *call.arguments.front().value);
        const std::string input = emit_expression(ctx, source);
        std::size_t idx = temp_slot(ctx);
        std::size_t len = temp_slot(ctx);
        std::size_t item = temp_slot(ctx);
        std::size_t acc = temp_slot(ctx);
        emit_op(ctx, "VEC_LEN", {slot(len), input});
        if (call.arguments.size() >= 2 && call.arguments[1].value) {
            emit_op(ctx, "STORE", {slot(acc), emit_call_argument_value(ctx, call.arguments[1])});
            emit_op(ctx, "STORE", {slot(idx), "#0"});
        } else {
            emit_op(ctx, "STORE", {slot(idx), "#0"});
            emit_op(ctx, "VEC_GET", {slot(acc), input, slot(idx)});
            emit_op(ctx, "INC", {slot(idx), slot(idx)});
        }
        const std::string loop = make_label(ctx, "vector_reduce");
        const std::string end = make_label(ctx, "vector_reduce_end");
        emit_label(ctx, loop);
        emit_op(ctx, "JMP_GTE", {end, slot(idx), slot(len)});
        emit_op(ctx, "VEC_GET", {slot(item), input, slot(idx)});
        emit_op(ctx, "ARG", {slot(acc)});
        emit_op(ctx, "ARG", {slot(item)});
        if (callback_arity >= 3) {
            emit_op(ctx, "ARG", {slot(idx)});
        }
        emit_op(ctx, "CALL", {target_name});
        emit_op(ctx, "POP", {slot(acc)});
        emit_op(ctx, "INC", {slot(idx), slot(idx)});
        emit_op(ctx, "JMP", {loop});
        emit_label(ctx, end);
        return slot(acc);
    }

    std::optional<std::string> emit_struct_static_call(FunctionContext& ctx,
                                                       const CallExpression& call,
                                                       const std::string& callee) {
        auto* member = dynamic_cast<MemberExpression*>(call.callee.get());
        if (member == nullptr) {
            return std::nullopt;
        }
        const std::string owner = dotted_name(member->object.get());
        const Symbol* owner_symbol = semantics_.symbols.resolve_global(owner);
        const Symbol* method_symbol = find_struct_method(semantics_, owner, member->member, true);
        if (owner_symbol == nullptr || owner_symbol->kind != SymbolKind::Struct ||
            method_symbol == nullptr || method_symbol->kind != SymbolKind::Function ||
            !method_symbol->static_method) {
            return std::nullopt;
        }
        const std::size_t def_slot = ensure_struct_def(ctx, owner_symbol->name);
        mark_dynamic_function_reference(ctx, method_symbol);
        emit_pending_call_arguments(ctx, call);
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, "STRUCT_STATIC_CALL", {
            slot(out),
            slot(def_slot),
            string_immediate(member->member),
        });
        return slot(out);
    }

    std::string static_typeof_expression(FunctionContext& ctx, const Expression* expr) {
        if (expr == nullptr) {
            return "";
        }
        if (dynamic_cast<const FunctionExpression*>(expr) != nullptr) {
            return "Fn";
        }
        if (auto* ident = dynamic_cast<const IdentifierExpression*>(expr)) {
            if (const Binding* binding = resolve(ctx, ident->name)) {
                if (!binding->callable_target.empty()) {
                    return "Fn";
                }
                return "";
            }
            if (semantics_.source_modules.contains(ident->name)) {
                return "Module";
            }
            if (const Symbol* symbol = semantics_.symbols.resolve_global(ident->name)) {
                switch (symbol->kind) {
                    case SymbolKind::Function: return "Fn";
                    case SymbolKind::Namespace: return "Module";
                    case SymbolKind::Struct:
                    case SymbolKind::Interface:
                    case SymbolKind::TypeAlias:
                        return "Type";
                    case SymbolKind::Variable:
                        return symbol->callable_target.empty() ? "" : "Fn";
                }
            }
        }
        if (auto* member = dynamic_cast<const MemberExpression*>(expr)) {
            const std::string name = dotted_name(member);
            if (io_callable_target(name).has_value()) {
                return "Fn";
            }
            if (const Symbol* symbol = semantics_.symbols.resolve_global(name)) {
                switch (symbol->kind) {
                    case SymbolKind::Function: return "Fn";
                    case SymbolKind::Namespace: return "Module";
                    case SymbolKind::Struct:
                    case SymbolKind::Interface:
                    case SymbolKind::TypeAlias:
                        return "Type";
                    case SymbolKind::Variable:
                        return symbol->callable_target.empty() ? "" : "Fn";
                }
            }
            const std::string root = first_path_segment(name);
            if (semantics_.source_modules.contains(root)) {
                const std::string member_name = path_after_first_segment(name);
                if (const Symbol* imported = semantics_.symbols.resolve_global(member_name);
                    imported != nullptr && imported->kind == SymbolKind::Function) {
                    return "Fn";
                }
            }
        }
        return "";
    }

    std::string emit_typeof_call(FunctionContext& ctx, const CallExpression& call) {
        if (!expect_argument_count(call, "typeof", 1)) {
            return string_immediate("Unknown");
        }
        const Expression* value = call.arguments.front().value.get();
        if (const std::string known = static_typeof_expression(ctx, value); !known.empty()) {
            return string_immediate(known);
        }
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, "TYPEOF", {slot(out), value != nullptr ? emit_expression(ctx, *value) : "#null"});
        return slot(out);
    }

    std::optional<std::string> emit_namespace_call(FunctionContext& ctx,
                                                   const CallExpression& call,
                                                   const std::string& callee) {
        const std::string root = first_path_segment(callee);
        if (root == callee) {
            return std::nullopt;
        }
        const Symbol* root_symbol = semantics_.symbols.resolve_global(root);
        const Symbol* fn_symbol = semantics_.symbols.resolve_global(callee);
        if (root_symbol == nullptr || root_symbol->kind != SymbolKind::Namespace ||
            fn_symbol == nullptr || fn_symbol->kind != SymbolKind::Function) {
            return std::nullopt;
        }
        if (fn_symbol->lowered) {
            std::optional<LoweredFunction> lowered = find_lowered_namespace_function(fn_symbol->name, call.arguments.size());
            if (lowered.has_value()) {
                return emit_lowered_function_call(ctx, call, *lowered, fn_symbol->name);
            }
        }
        mark_dynamic_function_reference(ctx, fn_symbol);
        const std::size_t ns_slot = ensure_namespace(ctx, root);
        emit_pending_call_arguments(ctx, call);
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, "NAMESPACE_CALL", {
            slot(out),
            slot(ns_slot),
            string_immediate(path_after_first_segment(callee)),
        });
        return slot(out);
    }

    std::optional<std::string> emit_io_call(FunctionContext& ctx,
                                            const CallExpression& call,
                                            const std::string& callee) {
        if (callee == "IO.Out.print" || callee == "IO.Out.printLn" || callee == "IO.Out.println") {
            if (!expect_argument_count(call, callee, 1)) {
                return std::string("#null");
            }
            emit_op(ctx, callee == "IO.Out.print" ? "PRINT" : "PRINTLN",
                    {emit_call_argument_value(ctx, call.arguments.front())});
            return std::string("#null");
        }
        if (callee == "IO.In.readFile") {
            if (!expect_argument_count(call, callee, 1)) {
                return std::string("#null");
            }
            std::size_t out = temp_slot(ctx);
            emit_op(ctx, "READ_FILE", {slot(out), emit_call_argument_value(ctx, call.arguments.front())});
            return slot(out);
        }
        if (callee == "IO.In.fileExists") {
            if (!expect_argument_count(call, callee, 1)) {
                return std::string("#false");
            }
            std::size_t out = temp_slot(ctx);
            emit_op(ctx, "FILE_EXISTS", {slot(out), emit_call_argument_value(ctx, call.arguments.front())});
            return slot(out);
        }
        if (callee == "IO.Out.writeFile" || callee == "IO.Out.appendFile" || callee == "IO.Out.writeJson") {
            if (!expect_argument_count(call, callee, 2)) {
                return std::string("#null");
            }
            const std::string opcode = callee == "IO.Out.writeFile" ? "WRITE_FILE" :
                                       (callee == "IO.Out.appendFile" ? "APPEND_FILE" : "JSON_FILE_DUMP");
            emit_op(ctx, opcode, {
                emit_call_argument_value(ctx, call.arguments[0]),
                emit_call_argument_value(ctx, call.arguments[1]),
            });
            return std::string("#null");
        }
        if (callee == "IO.Out.deleteFile") {
            if (!expect_argument_count(call, callee, 1)) {
                return std::string("#null");
            }
            emit_op(ctx, "DELETE_FILE", {emit_call_argument_value(ctx, call.arguments.front())});
            return std::string("#null");
        }
        if (callee == "IO.In.readJson" || callee == "IO.In.parseJson") {
            if (!expect_argument_count(call, callee, 1)) {
                return std::string("#null");
            }
            std::size_t out = temp_slot(ctx);
            emit_op(ctx, callee == "IO.In.readJson" ? "JSON_FILE_LOAD" : "JSON_STR_LOAD",
                    {slot(out), emit_call_argument_value(ctx, call.arguments.front())});
            return slot(out);
        }
        if (callee == "IO.Out.toJson") {
            if (!expect_argument_count(call, callee, 1)) {
                return std::string("#null");
            }
            std::size_t out = temp_slot(ctx);
            emit_op(ctx, "JSON_STR_DUMP", {slot(out), emit_call_argument_value(ctx, call.arguments.front())});
            return slot(out);
        }
        if (callee == "IO.timeNow") {
            if (!expect_argument_count(call, callee, 0)) {
                return std::string("#null");
            }
            std::size_t out = temp_slot(ctx);
            emit_op(ctx, "TIME_NOW", {slot(out)});
            return slot(out);
        }
        if (callee == "IO.sleep") {
            if (!expect_argument_count(call, callee, 1)) {
                return std::string("#null");
            }
            emit_op(ctx, "SLEEP", {emit_call_argument_value(ctx, call.arguments.front())});
            return std::string("#null");
        }
        return std::nullopt;
    }

    bool expect_argument_count(const CallExpression& call, const std::string& callee, std::size_t expected) {
        if (call.arguments.size() == expected) {
            return true;
        }
        diagnostic(call, callee + " expects " + std::to_string(expected) + " argument(s), got " +
                         std::to_string(call.arguments.size()));
        return false;
    }

    std::string emit_bytecode_operation_call(FunctionContext& ctx, const CallExpression& call, const BytecodeOpInfo& op_info) {
        std::vector<std::string> args;
        for (const auto& arg : call.arguments) {
            args.push_back(emit_call_argument_value(ctx, arg));
        }
        std::string opcode(op_info.name);
        if (op_info.arity.has_value() && *op_info.arity == args.size()) {
            emit_op(ctx, opcode, std::move(args));
            return "#null";
        }
        std::size_t out = temp_slot(ctx);
        std::vector<std::string> operands{slot(out)};
        operands.insert(operands.end(), args.begin(), args.end());
        if (op_info.arity.has_value() && *op_info.arity != operands.size()) {
            diagnostic(call, "Bytecode function " + bytecode_callable_name(op_info.name) +
                             " maps to " + opcode + " and expects " + std::to_string(*op_info.arity) +
                             " operand(s), got " + std::to_string(operands.size()));
        }
        emit_op(ctx, opcode, std::move(operands));
        return slot(out);
    }

    std::string emit_bytecode_intrinsic(FunctionContext& ctx, const CallExpression& call, bool force_void) {
        if (call.arguments.empty()) {
            diagnostic(call, "bytecode intrinsic requires an opcode string");
            return "#null";
        }
        const LiteralExpression* op_literal = string_literal(call.arguments.front().value.get());
        if (op_literal == nullptr) {
            diagnostic(call, "bytecode intrinsic first argument must be a string opcode");
            return "#null";
        }
        const std::string opcode = upper_ascii(op_literal->token.lexeme);
        if (opcode == "NOP") {
            if (call.arguments.size() > 1) {
                diagnostic(call, "Pseudo opcode NOP does not accept operands");
            }
            return "#null";
        }
        const BytecodeOpInfo* op_info = find_bytecode_operation(opcode);
        if (op_info == nullptr) {
            diagnostic(call, "Unknown bytecode opcode: " + opcode);
            return "#null";
        }

        std::vector<std::string> args;
        for (std::size_t i = 1; i < call.arguments.size(); i++) {
            args.push_back(emit_call_argument_value(ctx, call.arguments[i]));
        }

        if (force_void) {
            if (op_info->arity.has_value() && *op_info->arity != args.size()) {
                diagnostic(call, "Opcode " + opcode + " expects " + std::to_string(*op_info->arity) +
                                 " operand(s) for bytecodeVoid");
            }
            emit_op(ctx, opcode, std::move(args));
            return "#null";
        }

        if (op_info->arity.has_value() && *op_info->arity == args.size()) {
            emit_op(ctx, opcode, std::move(args));
            return "#null";
        }

        std::size_t out = temp_slot(ctx);
        std::vector<std::string> operands{slot(out)};
        operands.insert(operands.end(), args.begin(), args.end());
        if (op_info->arity.has_value() && *op_info->arity != operands.size()) {
            diagnostic(call, "Opcode " + opcode + " expects " + std::to_string(*op_info->arity) +
                             " operand(s), got " + std::to_string(operands.size()));
        }
        emit_op(ctx, opcode, std::move(operands));
        return slot(out);
    }

    std::string emit_struct_constructor(FunctionContext& ctx, const Symbol& symbol, const CallExpression& call) {
        std::size_t def_slot = ensure_struct_def(ctx, symbol.name);
        std::size_t out = temp_slot(ctx);
        if (symbol.constructor_method) {
            emit_op(ctx, "STRUCT_NEW", {slot(out), slot(def_slot)});
            emit_pending_call_arguments(ctx, call);
            std::size_t ctor_result = temp_slot(ctx);
            std::size_t ctor_is_null = temp_slot(ctx);
            const std::string use_ctor_result = make_label(ctx, "ctor_result");
            const std::string ctor_done = make_label(ctx, "ctor_done");
            emit_op(ctx, "STRUCT_CALL", {
                slot(ctor_result),
                slot(out),
                string_immediate("init"),
            });
            emit_op(ctx, "EQ", {slot(ctor_is_null), slot(ctor_result), "#null"});
            emit_op(ctx, "JMP_IF_NOT", {use_ctor_result, slot(ctor_is_null)});
            emit_op(ctx, "JMP", {ctor_done});
            emit_label(ctx, use_ctor_result);
            emit_op(ctx, "STORE", {slot(out), slot(ctor_result)});
            emit_label(ctx, ctor_done);
            return slot(out);
        }
        bool has_keyword_arguments = false;
        for (const auto& arg : call.arguments) {
            if (!arg.name.empty()) {
                has_keyword_arguments = true;
                break;
            }
        }
        if (has_keyword_arguments) {
            std::vector<std::optional<std::string>> field_values(symbol.fields.size());
            std::size_t positional_index = 0;
            for (const auto& arg : call.arguments) {
                if (arg.name.empty()) {
                    if (positional_index < field_values.size()) {
                        field_values[positional_index] = emit_call_argument_value(ctx, arg);
                    }
                    positional_index++;
                } else {
                    for (std::size_t i = 0; i < symbol.fields.size(); i++) {
                        if (symbol.fields[i].name == arg.name) {
                            field_values[i] = emit_call_argument_value(ctx, arg);
                            break;
                        }
                    }
                }
            }
            std::size_t last_initialized = 0;
            bool has_initialized_field = false;
            auto ast_it = structs_.find(symbol.name);
            for (std::size_t i = 0; i < symbol.fields.size(); i++) {
                if (field_values[i].has_value()) {
                    last_initialized = i;
                    has_initialized_field = true;
                    continue;
                }
                if (ast_it != structs_.end() && i < ast_it->second->fields.size() &&
                    ast_it->second->fields[i]->default_value) {
                    field_values[i] = emit_expression(ctx, *ast_it->second->fields[i]->default_value);
                    last_initialized = i;
                    has_initialized_field = true;
                }
            }
            std::vector<std::string> operands{slot(out), slot(def_slot)};
            if (has_initialized_field) {
                for (std::size_t i = 0; i <= last_initialized; i++) {
                    operands.push_back(field_values[i].value_or("#null"));
                }
                emit_op(ctx, "STRUCT_INIT", std::move(operands));
            } else {
                emit_op(ctx, "STRUCT_NEW", std::move(operands));
            }
            return slot(out);
        }
        std::vector<std::string> operands{slot(out), slot(def_slot)};
        for (const auto& arg : call.arguments) {
            operands.push_back(emit_call_argument_value(ctx, arg));
        }
        emit_op(ctx, call.arguments.empty() ? "STRUCT_NEW" : "STRUCT_INIT", std::move(operands));
        return slot(out);
    }

    std::size_t ensure_namespace(FunctionContext& ctx, const std::string& root_name) {
        if (auto it = ctx.namespace_slots.find(root_name); it != ctx.namespace_slots.end()) {
            return it->second;
        }
        auto ns_it = namespaces_.find(root_name);
        if (ns_it == namespaces_.end()) {
            std::size_t placeholder = temp_slot(ctx);
            ctx.namespace_slots[root_name] = placeholder;
            emit_op(ctx, "NAMESPACE_NEW", {slot(placeholder), string_immediate(root_name)});
            return placeholder;
        }

        std::size_t ns_slot = temp_slot(ctx);
        ctx.namespace_slots[root_name] = ns_slot;
        emit_op(ctx, "NAMESPACE_NEW", {slot(ns_slot), string_immediate(root_name)});
        bind_namespace_members(ctx, *ns_it->second, root_name, "");
        return ns_slot;
    }

    void bind_namespace_members(FunctionContext& ctx,
                                const NamespaceDeclaration& ns,
                                const std::string& root_name,
                                const std::string& path_prefix) {
        std::size_t ns_slot = ensure_namespace(ctx, root_name);
        for (const auto& declaration : ns.declarations) {
            if (auto* fn = dynamic_cast<FunctionDeclaration*>(declaration.get())) {
                const std::string path = path_prefix.empty() ? fn->name : path_prefix + "." + fn->name;
                const std::string qualified = root_name + "." + path;
                const Symbol* symbol = semantics_.symbols.resolve_global(qualified);
                emit_op(ctx, "NAMESPACE_BIND_FN", {
                    slot(ns_slot),
                    string_immediate(path),
                    symbol == nullptr ? emitted_qualified_name(qualified) : symbol->emitted_name,
                });
            } else if (auto* var = dynamic_cast<VariableDeclaration*>(declaration.get())) {
                const std::string path = path_prefix.empty() ? var->name : path_prefix + "." + var->name;
                std::string value = var->initializer ? emit_expression(ctx, *var->initializer) : "#null";
                emit_op(ctx, "NAMESPACE_ADD", {slot(ns_slot), string_immediate(path), value});
            } else if (auto* nested = dynamic_cast<NamespaceDeclaration*>(declaration.get())) {
                const std::string nested_prefix = path_prefix.empty() ? nested->name : path_prefix + "." + nested->name;
                bind_namespace_members(ctx, *nested, root_name, nested_prefix);
            }
        }
    }

    std::size_t ensure_struct_def(FunctionContext& ctx, const std::string& name) {
        if (auto it = ctx.struct_def_slots.find(name); it != ctx.struct_def_slots.end()) {
            return it->second;
        }
        std::size_t def_slot = temp_slot(ctx);
        ctx.struct_def_slots[name] = def_slot;
        emit_op(ctx, "STRUCT_DEF_NEW", {slot(def_slot)});
        emit_op(ctx, "STRUCT_DEF_NAME", {slot(def_slot), string_immediate(name)});
        auto ast_it = structs_.find(name);
        if (ast_it != structs_.end()) {
            if (ast_it->second->parent.has_value()) {
                std::size_t parent = ensure_struct_def(ctx, ast_it->second->parent->name);
                emit_op(ctx, "STRUCT_DEF_EXTEND", {slot(def_slot), slot(parent)});
            }
            for (const auto& field : ast_it->second->fields) {
                const Type type = field->type ? resolve_type_ref(*field->type) : Type::any();
                if (field->default_value) {
                    emit_op(ctx, "STRUCT_DEF_FIELD_DEFAULT", {
                        slot(def_slot),
                        string_immediate(field->name),
                        string_immediate(type_to_bytecode_name(type)),
                        emit_expression(ctx, *field->default_value),
                    });
                } else {
                    emit_op(ctx, "STRUCT_DEF_FIELD", {
                        slot(def_slot),
                        string_immediate(field->name),
                        string_immediate(type_to_bytecode_name(type)),
                    });
                }
                if (field->immutable) {
                    emit_op(ctx, "STRUCT_DEF_FIELD_IMMUTABLE", {
                        slot(def_slot),
                        string_immediate(field->name),
                        "#true",
                    });
                }
                if (field->visibility != Visibility::Public) {
                    emit_op(ctx, "STRUCT_DEF_FIELD_VISIBILITY", {
                        slot(def_slot),
                        string_immediate(field->name),
                        string_immediate(visibility_name(field->visibility)),
                    });
                }
            }
            for (const auto& method : ast_it->second->methods) {
                if (method->function) {
                    emit_op(ctx, method->is_static ? "STRUCT_DEF_STATIC_METHOD" : "STRUCT_DEF_METHOD", {
                        slot(def_slot),
                        string_immediate(method->function->name),
                        method->function->name.empty() ? "" : name + "_" + operator_emitted_name(method->function->name),
                    });
                }
            }
            for (const TypeRef& interface : ast_it->second->interfaces) {
                std::size_t iface = ensure_interface_def(ctx, interface.name);
                emit_op(ctx, "STRUCT_DEF_IMPLEMENT", {slot(def_slot), slot(iface)});
            }
        }
        emit_op(ctx, "STRUCT_DEF_SEAL", {slot(def_slot)});
        return def_slot;
    }

    std::size_t ensure_interface_def(FunctionContext& ctx, const std::string& name) {
        if (auto it = ctx.interface_def_slots.find(name); it != ctx.interface_def_slots.end()) {
            return it->second;
        }
        std::size_t def_slot = temp_slot(ctx);
        ctx.interface_def_slots[name] = def_slot;
        emit_op(ctx, "INTERFACE_NEW", {slot(def_slot)});
        emit_op(ctx, "INTERFACE_NAME", {slot(def_slot), string_immediate(name)});
        auto ast_it = interfaces_.find(name);
        if (ast_it != interfaces_.end()) {
            for (const auto& method : ast_it->second->methods) {
                emit_op(ctx, "INTERFACE_METHOD", {slot(def_slot), string_immediate(method->name)});
            }
        }
        return def_slot;
    }

    std::string emit_list(FunctionContext& ctx, const ListExpression& list) {
        if (list.generator_iterable) {
            return emit_list_comprehension(ctx, list);
        }
        if (list.elements.size() == 1) {
            if (auto* range = dynamic_cast<RangeExpression*>(list.elements.front().get())) {
                return emit_range_list(ctx, *range);
            }
        }
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, "LIST_NEW", {slot(out), "#0"});
        for (const auto& item : list.elements) {
            if (auto* spread = dynamic_cast<const SpreadExpression*>(item.get())) {
                const std::size_t merged = temp_slot(ctx);
                emit_op(ctx, "LIST_CONCAT", {
                    slot(merged),
                    slot(out),
                    spread->value ? emit_expression(ctx, *spread->value) : "#null",
                });
                emit_op(ctx, "STORE", {slot(out), slot(merged)});
                continue;
            }
            emit_op(ctx, "LIST_PUSH", {slot(out), emit_expression(ctx, *item)});
        }
        return slot(out);
    }

    std::string emit_map(FunctionContext& ctx, const MapExpression& map) {
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, "MAP_NEW", {slot(out)});
        if (map.generator_iterable) {
            emit_generator_loop(ctx, map.generator_binding, *map.generator_iterable, map.generator_filter.get(), [&]() {
                if (map.entries.empty()) {
                    return;
                }
                const MapEntry& entry = map.entries.front();
                emit_op(ctx, "MAP_SET", {
                    slot(out),
                    entry.key ? emit_expression(ctx, *entry.key) : string_immediate(""),
                    entry.value ? emit_expression(ctx, *entry.value) : "#null",
                });
            });
            return slot(out);
        }
        for (const MapEntry& entry : map.entries) {
            if (auto* spread = dynamic_cast<const SpreadExpression*>(entry.key.get());
                spread != nullptr && entry.value == nullptr) {
                const std::size_t merged = temp_slot(ctx);
                emit_op(ctx, "MAP_MERGE", {
                    slot(merged),
                    slot(out),
                    spread->value ? emit_expression(ctx, *spread->value) : "#null",
                });
                emit_op(ctx, "STORE", {slot(out), slot(merged)});
                continue;
            }
            emit_op(ctx, "MAP_SET", {
                slot(out),
                entry.key ? emit_expression(ctx, *entry.key) : string_immediate(""),
                entry.value ? emit_expression(ctx, *entry.value) : "#null",
            });
        }
        return slot(out);
    }

    std::string emit_set(FunctionContext& ctx, const SetExpression& set) {
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, "SET_NEW", {slot(out)});
        if (set.generator_iterable) {
            emit_generator_loop(ctx, set.generator_binding, *set.generator_iterable, set.generator_filter.get(), [&]() {
                if (!set.elements.empty()) {
                    emit_op(ctx, "SET_ADD", {slot(out), emit_expression(ctx, *set.elements.front())});
                }
            });
            return slot(out);
        }
        for (const auto& item : set.elements) {
            emit_op(ctx, "SET_ADD", {slot(out), emit_expression(ctx, *item)});
        }
        return slot(out);
    }

    std::string emit_vector(FunctionContext& ctx, const VectorExpression& vec) {
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, "VEC_NEW", {slot(out), "#0"});
        if (vec.generator_iterable) {
            emit_generator_loop(ctx, vec.generator_binding, *vec.generator_iterable, vec.generator_filter.get(), [&]() {
                if (!vec.elements.empty()) {
                    emit_op(ctx, "VEC_PUSH", {slot(out), emit_expression(ctx, *vec.elements.front())});
                }
            });
            return slot(out);
        }
        for (const auto& item : vec.elements) {
            emit_op(ctx, "VEC_PUSH", {slot(out), emit_expression(ctx, *item)});
        }
        return slot(out);
    }

    std::string emit_matrix(FunctionContext& ctx, const MatrixExpression& mat) {
        if (mat.generator_iterable) {
            std::size_t rows_list = temp_slot(ctx);
            emit_op(ctx, "LIST_NEW", {slot(rows_list), "#0"});
            emit_generator_loop(ctx, mat.generator_binding, *mat.generator_iterable, mat.generator_filter.get(), [&]() {
                if (!mat.rows.empty()) {
                    emit_op(ctx, "LIST_PUSH", {slot(rows_list), emit_expression(ctx, *mat.rows.front())});
                }
            });
            return emit_matrix_from_rows_list(ctx, slot(rows_list));
        }
        std::size_t row_count = mat.rows.size();
        std::size_t col_count = 0;
        if (!mat.rows.empty()) {
            if (auto* first_row = dynamic_cast<ListExpression*>(mat.rows.front().get())) {
                col_count = first_row->elements.size();
            }
        }
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, "MAT_NEW", {slot(out), "#" + std::to_string(row_count), "#" + std::to_string(col_count)});
        for (std::size_t row = 0; row < mat.rows.size(); row++) {
            auto* row_list = dynamic_cast<ListExpression*>(mat.rows[row].get());
            if (row_list == nullptr) {
                continue;
            }
            for (std::size_t col = 0; col < row_list->elements.size(); col++) {
                const std::size_t index = row * col_count + col;
                emit_op(ctx, "MAT_SET", {
                    slot(out),
                    "#" + std::to_string(index),
                    emit_expression(ctx, *row_list->elements[col]),
                });
            }
        }
        return slot(out);
    }

    std::string emit_list_comprehension(FunctionContext& ctx, const ListExpression& list) {
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, "LIST_NEW", {slot(out), "#0"});
        emit_generator_loop(ctx, list.generator_binding, *list.generator_iterable, list.generator_filter.get(), [&]() {
            if (!list.elements.empty()) {
                emit_op(ctx, "LIST_PUSH", {slot(out), emit_expression(ctx, *list.elements.front())});
            }
        });
        return slot(out);
    }

    void emit_generator_loop(FunctionContext& ctx,
                             const std::string& binding_name,
                             const Expression& iterable_expr,
                             const Expression* filter,
                             const std::function<void()>& body) {
        std::string iterable = emit_expression(ctx, iterable_expr);
        Type binding_type = iterable_element_type(expression_type(ctx, &iterable_expr));
        std::size_t index_slot = temp_slot(ctx);
        std::size_t len_slot = temp_slot(ctx);
        std::size_t binding_slot = allocate_slot(ctx);
        emit_op(ctx, "STORE", {slot(index_slot), "#0"});
        emit_op(ctx, "LIST_LEN", {slot(len_slot), iterable});

        push_scope(ctx);
        declare(ctx, binding_name, Binding{binding_slot, binding_type, false});

        const std::string loop_label = make_label(ctx, "gen");
        const std::string continue_label = make_label(ctx, "continue_gen");
        const std::string end_label = make_label(ctx, "end_gen");
        emit_label(ctx, loop_label);
        emit_op(ctx, "JMP_GTE", {end_label, slot(index_slot), slot(len_slot)});
        emit_op(ctx, "LIST_GET", {slot(binding_slot), iterable, slot(index_slot)});
        if (filter != nullptr) {
            std::string condition = emit_expression(ctx, *filter);
            emit_op(ctx, "JMP_IF_NOT", {continue_label, condition});
        }
        body();
        emit_label(ctx, continue_label);
        emit_op(ctx, "INC", {slot(index_slot), slot(index_slot)});
        emit_op(ctx, "JMP", {loop_label});
        emit_label(ctx, end_label);

        pop_scope(ctx);
    }

    std::string emit_matrix_from_rows_list(FunctionContext& ctx, const std::string& rows_list) {
        std::size_t row_count = temp_slot(ctx);
        std::size_t col_count = temp_slot(ctx);
        std::size_t first_row = temp_slot(ctx);
        std::size_t out = temp_slot(ctx);
        emit_op(ctx, "LIST_LEN", {slot(row_count), rows_list});
        emit_op(ctx, "LIST_GET", {slot(first_row), rows_list, "#0"});
        emit_op(ctx, "LIST_LEN", {slot(col_count), slot(first_row)});
        emit_op(ctx, "MAT_NEW", {slot(out), slot(row_count), slot(col_count)});

        std::size_t row_slot = temp_slot(ctx);
        std::size_t col_slot = temp_slot(ctx);
        std::size_t current_row = temp_slot(ctx);
        std::size_t flat_slot = temp_slot(ctx);
        emit_op(ctx, "STORE", {slot(row_slot), "#0"});

        const std::string row_loop = make_label(ctx, "matrix_rows");
        const std::string col_loop = make_label(ctx, "matrix_cols");
        const std::string next_row = make_label(ctx, "matrix_next_row");
        const std::string end_label = make_label(ctx, "matrix_end");
        emit_label(ctx, row_loop);
        emit_op(ctx, "JMP_GTE", {end_label, slot(row_slot), slot(row_count)});
        emit_op(ctx, "LIST_GET", {slot(current_row), rows_list, slot(row_slot)});
        emit_op(ctx, "STORE", {slot(col_slot), "#0"});
        emit_label(ctx, col_loop);
        emit_op(ctx, "JMP_GTE", {next_row, slot(col_slot), slot(col_count)});
        emit_op(ctx, "MUL", {slot(flat_slot), slot(row_slot), slot(col_count)});
        emit_op(ctx, "ADD", {slot(flat_slot), slot(flat_slot), slot(col_slot)});
        std::size_t value = temp_slot(ctx);
        emit_op(ctx, "LIST_GET", {slot(value), slot(current_row), slot(col_slot)});
        emit_op(ctx, "MAT_SET", {slot(out), slot(flat_slot), slot(value)});
        emit_op(ctx, "INC", {slot(col_slot), slot(col_slot)});
        emit_op(ctx, "JMP", {col_loop});
        emit_label(ctx, next_row);
        emit_op(ctx, "INC", {slot(row_slot), slot(row_slot)});
        emit_op(ctx, "JMP", {row_loop});
        emit_label(ctx, end_label);
        return slot(out);
    }

    std::string emit_range_list(FunctionContext& ctx, const RangeExpression& range) {
        std::size_t list_slot = temp_slot(ctx);
        std::size_t index_slot = temp_slot(ctx);
        std::size_t step_slot = temp_slot(ctx);
        std::string start = range.start ? emit_expression(ctx, *range.start) : "#0";
        std::string end = range.end ? emit_expression(ctx, *range.end) : "#0";
        std::string step = range.step ? emit_expression(ctx, *range.step) : "#1";
        emit_op(ctx, "LIST_NEW", {slot(list_slot), "#0"});
        emit_op(ctx, "STORE", {slot(index_slot), start});
        emit_op(ctx, "STORE", {slot(step_slot), step});
        const std::string positive_label = make_label(ctx, "range_positive");
        const std::string negative_label = make_label(ctx, "range_negative");
        const std::string end_label = make_label(ctx, "end_range_list");
        emit_op(ctx, "JMP_EQ", {end_label, slot(step_slot), "#0"});
        emit_op(ctx, "JMP_GT", {positive_label, slot(step_slot), "#0"});

        emit_label(ctx, negative_label);
        emit_op(ctx, range.inclusive ? "JMP_LT" : "JMP_LTE", {end_label, slot(index_slot), end});
        emit_op(ctx, "LIST_PUSH", {slot(list_slot), slot(index_slot)});
        emit_op(ctx, "ADD", {slot(index_slot), slot(index_slot), slot(step_slot)});
        emit_op(ctx, "JMP", {negative_label});

        emit_label(ctx, positive_label);
        emit_op(ctx, range.inclusive ? "JMP_GT" : "JMP_GTE", {end_label, slot(index_slot), end});
        emit_op(ctx, "LIST_PUSH", {slot(list_slot), slot(index_slot)});
        emit_op(ctx, "ADD", {slot(index_slot), slot(index_slot), slot(step_slot)});
        emit_op(ctx, "JMP", {positive_label});

        emit_label(ctx, end_label);
        return slot(list_slot);
    }

    std::string dotted_name(const Expression* expr) const {
        if (auto* ident = dynamic_cast<const IdentifierExpression*>(expr)) {
            return ident->name;
        }
        if (auto* member = dynamic_cast<const MemberExpression*>(expr)) {
            std::string left = dotted_name(member->object.get());
            return left.empty() ? member->member : left + "." + member->member;
        }
        return "";
    }

    const Program& program_;
    const SemanticResult& semantics_;
    EmitResult result_;
    std::unordered_map<std::string, const StructDeclaration*> structs_;
    std::unordered_map<std::string, const InterfaceDeclaration*> interfaces_;
    std::unordered_map<std::string, const NamespaceDeclaration*> namespaces_;
    std::unordered_map<std::string, const FunctionExpression*> lambdas_;
    std::unordered_map<std::string, std::size_t> emitted_function_counts_;
    std::unordered_map<std::string, std::set<std::string>> dynamic_function_references_;
};

} // namespace

EmitResult emit_bytecode(const Program& program, const SemanticResult& semantics) {
    return BytecodeEmitter(program, semantics).emit();
}

} // namespace axiom
