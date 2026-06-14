#include "bytecode_ops.hpp"

#include <array>
#include <cctype>
#include <string>

namespace axiom {

namespace {

constexpr std::optional<std::size_t> variadic = std::nullopt;

constexpr auto kOps = std::to_array<BytecodeOpInfo>({
    BytecodeOpInfo{"ADD", 3, "arithmetic"}, {"SUB", 3, "arithmetic"}, {"MUL", 3, "arithmetic"},
    {"DIV", 3, "arithmetic"}, {"MOD", 3, "arithmetic"}, {"NEG", 2, "arithmetic"},
    {"INC", 2, "arithmetic"}, {"DEC", 2, "arithmetic"}, {"ABS", 2, "arithmetic"},
    {"EQ", 3, "comparison"}, {"NEQ", 3, "comparison"}, {"LT", 3, "comparison"},
    {"LTE", 3, "comparison"}, {"GT", 3, "comparison"}, {"GTE", 3, "comparison"},
    {"AND", 3, "logic"}, {"OR", 3, "logic"}, {"NOT", 2, "logic"}, {"XOR", 3, "logic"},
    {"SHL", 3, "logic"}, {"SHR", 3, "logic"},
    {"POW", 3, "math"}, {"SQRT", 2, "math"}, {"EXP", 2, "math"}, {"LOG", 3, "math"},
    {"LOG2", 2, "math"}, {"LOG10", 2, "math"}, {"LN", 2, "math"}, {"SIN", 2, "math"},
    {"COS", 2, "math"}, {"TAN", 2, "math"}, {"CSC", 2, "math"}, {"SEC", 2, "math"},
    {"COT", 2, "math"}, {"ASIN", 2, "math"}, {"ACOS", 2, "math"}, {"ATAN", 2, "math"},
    {"ACSC", 2, "math"}, {"ASEC", 2, "math"}, {"ACOT", 2, "math"}, {"SINH", 2, "math"},
    {"COSH", 2, "math"}, {"TANH", 2, "math"}, {"CSCH", 2, "math"}, {"SECH", 2, "math"},
    {"COTH", 2, "math"}, {"ASINH", 2, "math"}, {"ACOSH", 2, "math"}, {"ATANH", 2, "math"},
    {"ACSCH", 2, "math"}, {"ASECH", 2, "math"}, {"ACOTH", 2, "math"}, {"ATAN2", 3, "math"},
    {"HYPOT", 3, "math"}, {"FLOOR", 2, "math"}, {"CEIL", 2, "math"}, {"ROUND", 2, "math"},
    {"MIN", 3, "math"}, {"MAX", 3, "math"}, {"CLAMP", 3, "math"}, {"SIGN", 2, "math"},
    {"CBRT", 2, "math"}, {"FACTORIAL", 2, "math"}, {"GCD", 3, "math"}, {"LCM", 3, "math"},
    {"REM", 3, "math"}, {"FMOD", 3, "math"}, {"DEG2RAD", 2, "math"}, {"RAD2DEG", 2, "math"},
    {"LERP", 3, "math"}, {"MAP_RANGE", 3, "math"},

    {"TRY", 1, "exception"}, {"CATCH", 0, "exception"}, {"FINALLY", 1, "exception"},
    {"END_TRY", 0, "exception"}, {"THROW", 1, "exception"}, {"ERR_GET", 1, "exception"},
    {"ERR_CLEAR", 0, "exception"}, {"ERROR_NEW", 3, "exception"}, {"ERROR_TYPE", 2, "exception"},
    {"ERROR_MESSAGE", 2, "exception"}, {"ERROR_IS", 3, "exception"},

    {"LITERAL", 2, "literal"}, {"JMP", 1, "control_flow"}, {"HALT", 0, "control_flow"},
    {"JMP_IF", 2, "control_flow"}, {"JMP_IF_ZERO", 2, "control_flow"}, {"JMP_IF_NOT", 2, "control_flow"},
    {"JMP_EQ", 3, "control_flow"}, {"JMP_NEQ", 3, "control_flow"}, {"JMP_LT", 3, "control_flow"},
    {"JMP_LTE", 3, "control_flow"}, {"JMP_GT", 3, "control_flow"}, {"JMP_GTE", 3, "control_flow"},

    {"PRINT", 1, "io"}, {"PRINTLN", 1, "io"}, {"READ_FILE", 2, "io"}, {"WRITE_FILE", 2, "io"},
    {"APPEND_FILE", 2, "io"}, {"FILE_EXISTS", 2, "io"}, {"DELETE_FILE", 1, "io"},
    {"TIME_NOW", 1, "time"}, {"SLEEP", 1, "time"},
    {"OS_PLATFORM", 1, "os"}, {"OS_ARCH", 1, "os"}, {"OS_GETENV", 2, "os"},
    {"OS_CWD", 1, "os"}, {"OS_SYSTEM", 2, "os"}, {"OS_IS_FILE", 2, "os"},
    {"OS_IS_DIR", 2, "os"}, {"OS_MKDIR", 2, "os"}, {"OS_LISTDIR", 2, "os"},
    {"PATH_JOIN", 3, "path"}, {"PATH_BASENAME", 2, "path"}, {"PATH_DIRNAME", 2, "path"},
    {"PATH_EXT", 2, "path"}, {"PATH_ABS", 2, "path"},

    {"PUSH", 1, "stack"}, {"POP", 1, "stack"}, {"CALL", 1, "function"}, {"RET", 0, "function"},
    {"RETVAL", 1, "function"}, {"ARG", 1, "function"}, {"KWARG", 2, "function"},
    {"ARG_ARITY", 1, "function"}, {"KWARG_ARITY", 1, "function"}, {"ARG_GET", 2, "function"},
    {"KWARG_GET", 2, "function"}, {"ARG_GET_DEFAULT", 3, "function"}, {"KWARG_GET_DEFAULT", 3, "function"},
    {"KWARG_HAS", 2, "function"}, {"ARG_REQUIRE", 2, "function"}, {"KWARG_REQUIRE", 2, "function"},
    {"SELF", 1, "function"},

    {"NAMESPACE_NEW", 2, "namespace"}, {"NAMESPACE_ADD", 3, "namespace"}, {"NAMESPACE_GET", 3, "namespace"},
    {"NAMESPACE_HAS", 3, "namespace"}, {"NAMESPACE_DELETE", 2, "namespace"}, {"NAMESPACE_KEYS", 2, "namespace"},
    {"NAMESPACE_BIND_FN", 3, "namespace"}, {"NAMESPACE_CALL", 3, "namespace"},

    {"LIST_NEW", 2, "list"}, {"LIST_PUSH", 2, "list"}, {"LIST_FILL", 3, "list"}, {"LIST_POP", 2, "list"},
    {"LIST_INSERT", 3, "list"}, {"LIST_ERASE", 2, "list"}, {"LIST_SLICE", 3, "list"},
    {"LIST_CLEAR", 1, "list"}, {"LIST_FIND", 3, "list"}, {"LIST_SORT", 1, "list"},
    {"LIST_REVERSE", 1, "list"}, {"LIST_GET", 3, "list"}, {"LIST_SET", 3, "list"},
    {"LIST_LEN", 2, "list"}, {"LIST_MAP", 3, "list"}, {"LIST_FILTER", 3, "list"},
    {"LIST_REDUCE", 4, "list"}, {"LIST_CONCAT", 3, "list"}, {"LIST_CLONE", 2, "list"},
    {"LIST_DESTRUCTURE", variadic, "list"}, {"LIST_VALIDATE", 3, "list"}, {"LIST_ASSERT", 2, "list"},

    {"MAP_NEW", 1, "map"}, {"MAP_SET", 3, "map"}, {"MAP_GET", 3, "map"}, {"MAP_HAS", 3, "map"},
    {"MAP_DELETE", 2, "map"}, {"MAP_KEYS", 2, "map"}, {"MAP_VALUES", 2, "map"}, {"MAP_MERGE", 3, "map"},
    {"MAP_ENTRIES", 2, "map"}, {"MAP_VALIDATE", 4, "map"},

    {"SET_NEW", 1, "set"}, {"SET_ADD", 2, "set"}, {"SET_HAS", 3, "set"}, {"SET_DELETE", 2, "set"},
    {"SET_UNION", 3, "set"}, {"SET_INTERSECT", 3, "set"}, {"SET_DIFFERENCE", 3, "set"},
    {"SET_SYMMETRIC_DIFF", 3, "set"}, {"SET_TO_LIST", 2, "set"},
    {"SET_VALIDATE", 3, "set"}, {"SET_ASSERT", 2, "set"},

    {"STRUCT_DEF_NEW", 1, "struct"}, {"STRUCT_DEF_NAME", 2, "struct"}, {"STRUCT_DEF_FIELD", 3, "struct"},
    {"STRUCT_DEF_FIELD_DEFAULT", 4, "struct"}, {"STRUCT_DEF_FIELD_VISIBILITY", 3, "struct"},
    {"STRUCT_DEF_FIELD_IMMUTABLE", 3, "struct"}, {"STRUCT_DEF_METHOD", 3, "struct"},
    {"STRUCT_DEF_STATIC_METHOD", 3, "struct"},
    {"STRUCT_DEF_VALIDATOR", 2, "struct"}, {"STRUCT_DEF_IMPLEMENT", 2, "struct"},
    {"STRUCT_DEF_EXTEND", 2, "struct"}, {"STRUCT_DEF_SEAL", 1, "struct"}, {"STRUCT_NEW", 2, "struct"},
    {"STRUCT_INIT", variadic, "struct"}, {"STRUCT_GET", 3, "struct"}, {"STRUCT_SET", 3, "struct"},
    {"STRUCT_GET_I", 3, "struct"}, {"STRUCT_SET_I", 3, "struct"}, {"STRUCT_TYPEOF", 2, "struct"},
    {"STRUCT_IS", 3, "struct"}, {"STRUCT_COPY", 2, "struct"}, {"STRUCT_EQ", 3, "struct"},
    {"STRUCT_CALL", 3, "struct"}, {"STRUCT_STATIC_CALL", 3, "struct"},
    {"STRUCT_FIELDS", 2, "struct"}, {"STRUCT_FIELD_INFO", 3, "struct"},
    {"STRUCT_METHODS", 2, "struct"}, {"STRUCT_INTERFACES", 2, "struct"},
    {"STRUCT_IMPLEMENTS", 3, "struct"}, {"STRUCT_COMPOSE", 3, "struct"}, {"STRUCT_DESTRUCTURE", variadic, "struct"},

    {"INTERFACE_NEW", 1, "interface"}, {"INTERFACE_NAME", 2, "interface"}, {"INTERFACE_METHOD", 2, "interface"},
    {"INTERFACE_HAS", 3, "interface"},

    {"VEC_NEW", 2, "vector"}, {"VEC_PUSH", 2, "vector"}, {"VEC_GET", 3, "vector"}, {"VEC_SET", 3, "vector"},
    {"VEC_LEN", 2, "vector"}, {"VEC_ADD", 3, "vector"}, {"VEC_SUB", 3, "vector"}, {"VEC_SCALE", 3, "vector"},
    {"VEC_DOT", 3, "vector"}, {"VEC_CROSS", 3, "vector"}, {"VEC_MAG", 2, "vector"}, {"VEC_NORM", 2, "vector"},
    {"VEC_PROJECT", 3, "vector"}, {"VEC_REFLECT", 3, "vector"}, {"VEC_ANGLE", 3, "vector"},
    {"VEC_DISTANCE", 3, "vector"}, {"VEC_LERP", 3, "vector"},

    {"MAT_NEW", 3, "matrix"}, {"MAT_GET", 3, "matrix"}, {"MAT_SET", 3, "matrix"}, {"MAT_ROWS", 2, "matrix"},
    {"MAT_COLS", 2, "matrix"}, {"MAT_MUL", 3, "matrix"}, {"MAT_ADD", 3, "matrix"}, {"MAT_SUB", 3, "matrix"},
    {"MAT_SCALE", 3, "matrix"}, {"MAT_IDENTITY", 2, "matrix"}, {"MAT_TRACE", 2, "matrix"},
    {"MAT_RREF", 2, "matrix"}, {"MAT_RANK", 2, "matrix"}, {"MAT_EIGEN", 2, "matrix"},
    {"MAT_SOLVE", 3, "matrix"}, {"MAT_TRANSPOSE", 2, "matrix"}, {"MAT_DET", 2, "matrix"}, {"MAT_INV", 2, "matrix"},

    {"STR_CONCAT", 3, "string"}, {"STR_LEN", 2, "string"}, {"STR_SUBSTR", 3, "string"}, {"STR_FIND", 3, "string"},
    {"STR_REPLACE", 3, "string"}, {"STR_SPLIT", 3, "string"}, {"STR_JOIN", 3, "string"},
    {"STR_UPPER", 2, "string"}, {"STR_LOWER", 2, "string"}, {"STR_TRIM", 2, "string"},
    {"STR_EQ", 3, "string"}, {"REG_MATCH", 3, "regex"}, {"REG_FIND", 3, "regex"},
    {"REG_REPLACE", 4, "regex"}, {"REG_GROUPS", 3, "regex"}, {"SQL_LOAD", 2, "sql"},
    {"SQL_QUERY", 3, "sql"}, {"SQL_EXECUTE", 3, "sql"}, {"JSON_STR_LOAD", 2, "json"},
    {"JSON_FILE_LOAD", 2, "json"}, {"JSON_STR_DUMP", 2, "json"}, {"JSON_FILE_DUMP", 2, "json"},
    {"JSON_GET", 3, "json"}, {"JSON_SET", 4, "json"}, {"JSON_STRINGIFY", 2, "json"},
    {"XML_PARSE", 2, "xml"}, {"XML_GET_ELEMENTS", 3, "xml"}, {"XML_TEXT", 3, "xml"},
    {"XML_SET_TEXT", 4, "xml"}, {"XML_APPEND_CHILD", 4, "xml"},
    {"YAML_PARSE", 2, "yaml"}, {"YAML_GET", 3, "yaml"}, {"YAML_SET", 4, "yaml"},
    {"CSV_PARSE", 2, "csv"}, {"CSV_ROWS", 2, "csv"}, {"CSV_CELL", 4, "csv"}, {"CSV_SET_CELL", 5, "csv"},

    {"TYPEOF", 2, "type"}, {"TYPE_IS", 3, "type"}, {"TYPE_ASSERT", 2, "type"}, {"TYPE_HINT", 2, "type"},
    {"TYPE_ALIAS", 2, "type"}, {"CAST_INT", 2, "type"}, {"CAST_FLOAT", 2, "type"},
    {"CAST_BOOL", 2, "type"}, {"CAST_STRING", 2, "type"},
    {"INT_TO_BASE", 3, "type"}, {"INT_PARSE_BASE", 3, "type"},
    {"INT_BIN", 2, "type"}, {"INT_OCT", 2, "type"}, {"INT_HEX", 2, "type"},
    {"INT_POPCOUNT", 2, "type"}, {"INT_BIT_LENGTH", 2, "type"},
    {"TO_LIST", 2, "type"}, {"IS_NULL", 2, "type"},
    {"IS_NAN", 2, "type"}, {"IS_INF", 2, "type"},

    {"LOAD", 2, "memory"}, {"LOAD_RANGE", 3, "memory"}, {"STORE", 2, "memory"}, {"IMM", 1, "memory"},
    {"SWAP", 2, "memory"}, {"CLEAR", 1, "memory"},

    {"RAND_RANDOM", 1, "random"}, {"RAND_INT", 3, "random"}, {"RAND_RANGE", 3, "random"},
});

} // namespace

std::span<const BytecodeOpInfo> bytecode_operations() {
    return kOps;
}

const BytecodeOpInfo* find_bytecode_operation(std::string_view name) {
    for (const BytecodeOpInfo& op : kOps) {
        if (op.name == name) {
            return &op;
        }
    }
    return nullptr;
}

std::string bytecode_callable_name(std::string_view opcode) {
    std::string out;
    bool upper_next = false;
    for (char ch : opcode) {
        if (ch == '_') {
            upper_next = true;
            continue;
        }
        const unsigned char uch = static_cast<unsigned char>(ch);
        if (out.empty()) {
            out += static_cast<char>(std::tolower(uch));
        } else if (upper_next) {
            out += static_cast<char>(std::toupper(uch));
            upper_next = false;
        } else {
            out += static_cast<char>(std::tolower(uch));
        }
    }
    return out;
}

const BytecodeOpInfo* find_bytecode_callable(std::string_view name) {
    for (const BytecodeOpInfo& op : kOps) {
        if (bytecode_callable_name(op.name) == name) {
            return &op;
        }
    }
    return nullptr;
}

} // namespace axiom
