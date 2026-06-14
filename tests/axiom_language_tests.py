#!/usr/bin/env python3
import argparse
import subprocess
import sys
import tempfile
import textwrap
from dataclasses import dataclass, field
from pathlib import Path


@dataclass
class Case:
    name: str
    source: str
    args: list[str] = field(default_factory=list)
    exit_code: int = 0
    contains: list[str] = field(default_factory=list)
    not_contains: list[str] = field(default_factory=list)
    extra_files: dict[str, str] = field(default_factory=dict)


def write_case_file(root: Path, name: str, source: str) -> Path:
    path = root / f"{name}.ax"
    path.write_text(textwrap.dedent(source).strip() + "\n", encoding="utf-8")
    return path


def run_case(axiom: Path, project_root: Path, case: Case) -> tuple[bool, str]:
    with tempfile.TemporaryDirectory(prefix=f"axiom-test-{case.name}-") as temp:
        root = Path(temp)
        for relative, content in case.extra_files.items():
            file_path = root / relative
            file_path.parent.mkdir(parents=True, exist_ok=True)
            file_path.write_text(textwrap.dedent(content).strip() + "\n", encoding="utf-8")
        source_path = write_case_file(root, case.name, case.source)
        command = [str(axiom), *case.args, "-I", str(project_root / "stdlib"), str(source_path)]
        completed = subprocess.run(
            command,
            cwd=axiom.parent,
            text=True,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            check=False,
        )
        combined = completed.stdout + completed.stderr
        errors: list[str] = []
        if completed.returncode != case.exit_code:
            errors.append(f"expected exit {case.exit_code}, got {completed.returncode}")
        for expected in case.contains:
            if expected not in combined:
                errors.append(f"missing expected text: {expected!r}")
        for forbidden in case.not_contains:
            if forbidden in combined:
                errors.append(f"unexpected text present: {forbidden!r}")
        if errors:
            detail = "\n".join(errors)
            return False, f"{case.name} failed:\n{detail}\n--- stdout ---\n{completed.stdout}\n--- stderr ---\n{completed.stderr}"
        return True, case.name


CASES = [
    Case(
        name="runtime_smoke",
        source="""
            use <IO>

            let text = " axiom "
            IO.Out.print(text.trim().toUpperCase().concat(" OK"))
            IO.Out.printLn("")
        """,
        contains=["AXIOM OK"],
        not_contains=["runtime error", "semantic error", "parse error"],
    ),
    Case(
        name="swift_style_string_interpolation_runtime",
        source="""
            use <IO>

            let x: String = "Hey"
            let n: Int = 3
            printLn("THIS WILL BE THE FINAL TEST \\(x):\\n\\n")
            printLn("value \\(n + 4)")
            printLn("call \\(x.toUpperCase())")
            printLn("nested \\((n + 1) * 2)")
            printLn("literal \\\\(x)")
        """,
        contains=[
            "THIS WILL BE THE FINAL TEST Hey:",
            "value 7",
            "call HEY",
            "nested 8",
            "literal \\(x)",
        ],
        not_contains=["runtime error", "semantic error", "parse error", "emit error"],
    ),
    Case(
        name="swift_style_string_interpolation_bytecode",
        args=["--bytecode"],
        source="""
            use <IO>

            let x: Int = 5
            printLn("x=\\(x)")
        """,
        contains=[
            "CAST_STRING",
            "STR_CONCAT",
        ],
        not_contains=["runtime error", "semantic error", "parse error", "emit error"],
    ),
    Case(
        name="bitwise_and_base_conversion_runtime",
        source="""
            use <IO>

            printLn(5 & 3)
            printLn(5 | 2)
            printLn(5 ^ 1)
            printLn(~5)
            printLn(3 << 4)
            printLn(32 >> 2)
            printLn(1 | 2 & 4)
            printLn(bin(10))
            printLn(oct(10))
            printLn(hex(255))
            printLn(hex(-42))
            printLn(formatInt(35, 36))
            printLn(parseInt("ff", 16))
            printLn(parseInt("-0b1010", 2))
            printLn((255).toBase(16))
            printLn((255).toHex())
            printLn((15).bitCount())
            printLn((16).bitLength())
            printLn("1010".toInt(2))
            printLn("42".toInt())
            let bits = 3
            bits <<= 2
            bits |= 2
            bits ^= 6
            bits >>= 1
            bits &= 3
            printLn(bits)
        """,
        contains=[
            "1\n",
            "7\n",
            "4\n",
            "-6\n",
            "48\n",
            "8\n",
            "0b1010",
            "0o12",
            "0xff",
            "-0x2a",
            "z\n",
            "255\n",
            "-10\n",
            "ff\n",
            "5\n",
            "10\n",
            "42\n",
            "0\n",
        ],
        not_contains=["runtime error", "semantic error", "parse error", "emit error", "verify warning"],
    ),
    Case(
        name="bitwise_and_base_conversion_bytecode",
        args=["--bytecode"],
        source="""
            let a = 5 & 3
            let b = 5 | 2
            let c = 5 ^ 1
            let d = ~5
            let e = 3 << 4
            let f = 32 >> 2
            let binary = bin(10)
            let parsed = parseInt("ff", 16)
            let count = (15).bitCount()
        """,
        contains=[
            "AND",
            "OR",
            "XOR",
            "NOT",
            "SHL",
            "SHR",
            "INT_BIN",
            "INT_PARSE_BASE",
            "INT_POPCOUNT",
        ],
        not_contains=["runtime error", "semantic error", "parse error", "emit error"],
    ),
    Case(
        name="bitwise_type_diagnostic",
        args=["--check"],
        source="""
            let bad = "text" & 3
        """,
        exit_code=1,
        contains=["semantic error: Bitwise operator `&` requires Int operands, received String and Integer"],
        not_contains=["parse error", "emit error"],
    ),
    Case(
        name="docstring_metadata",
        args=["--bytecode"],
        source="""
            /**
             * Returns the sum of two numbers.
             *
             * @returns Number sum
             * @arg x Number any number
             * @arg y Number any second number
             * @throws NoError never throws
             * @since 1.0
             */
            fn sum(x: Number, y: Number) -> Number {
                ret x + y
            }

            let total = sum(1, 2)
        """,
        contains=[
            '.meta function sum doc ~"Returns the sum of two numbers."',
            '.meta function sum returns Number ~"sum"',
            '.meta function sum arg x Number ~"any number"',
            '.meta function sum arg y Number ~"any second number"',
            '.meta function sum throws NoError ~"never throws"',
            '.meta function sum tag since ~"1.0"',
        ],
        not_contains=["semantic error", "parse error", "emit error"],
    ),
    Case(
        name="lowered_stdlib_extension_methods",
        args=["--bytecode"],
        source="""
            use <Char>
            use <String>
            use <List>
            use <Math>
            use <Random>

            let ch: Char = 'A'
            let code = ch.toInt()
            let text = " axiom "
            let trimmed = text.trim()
            let textLength = trimmed.length
            let items = [1, 2, 3]
            let count = items.length
            let first = items.get(0)
            let wave = sin(1)
            let roll = randomInt(1, 6)
        """,
        contains=[
            "CAST_INT",
            "STR_TRIM",
            "STR_LEN",
            "LIST_LEN",
            "LIST_GET",
            "SIN",
            "RAND_INT",
        ],
        not_contains=[
            "CALL Char_toInt",
            "CALL String_trim",
            "CALL String_length",
            "CALL List_length",
            "CALL List_get",
            "CALL sin",
            "CALL randomInt",
            "semantic error",
            "parse error",
            "emit error",
        ],
    ),
    Case(
        name="operator_decorator_and_membership_alias_runtime",
        source="""
            use <IO>

            struct MyCustomType {
                @operator
                fn ==(lhs: MyCustomType, rhs: MyCustomType): Bool {
                    ret true
                }
            }

            let left = MyCustomType()
            let right = MyCustomType()
            IO.Out.printLn(left == right)

            let values = [1, 2, 3]
            IO.Out.printLn(2 : values)
            IO.Out.printLn(4 in values)

            let total = 0
            for (value : values) {
                total += value
            }
            IO.Out.printLn(total)

            let doubled = [value * 2 for value : values]
            IO.Out.printLn(doubled.get(2))
        """,
        contains=["true", "false", "6"],
        not_contains=["runtime error", "semantic error", "parse error", "emit error"],
    ),
    Case(
        name="typeof_modules_functions_and_values_runtime",
        source="""
            use <IO>
            use <Random>

            fn quadroot(x: Number): Number {
                ret x
            }

            print(typeof(Random))
            printLn("")
            printLn(typeof(quadroot))
            printLn(typeof(printLn))
            printLn(typeof(12))
        """,
        contains=["Module", "Fn", "Integer"],
        not_contains=["runtime error", "semantic error", "parse error", "emit error"],
    ),
    Case(
        name="probabilistic_operator_runtime",
        source="""
            use <IO>

            1 ?> printLn("Always")
            0 ?> printLn("Never")

            let ran = 1 ?> printLn("Also")
            printLn(ran)
        """,
        contains=["Always", "Also", "true"],
        not_contains=["Never", "runtime error", "semantic error", "parse error", "emit error"],
    ),
    Case(
        name="probabilistic_operator_bytecode",
        args=["--bytecode"],
        source="""
            use <IO>

            0.5 ?> printLn("Maybe")
        """,
        contains=["RAND_RANDOM", "LT", "JMP_IF_NOT", "PRINTLN"],
        not_contains=["semantic error", "parse error", "emit error"],
    ),
    Case(
        name="os_path_module_runtime",
        source="""
            use <IO>
            use <OS>
            use <Path>

            let path = "lib" / "myfolder" / "test.py"
            printLn(path)
            printLn(Path.basename(path))
            printLn(Path.dirname(path))
            printLn(Path.extension(path))
            printLn(typeof(OS.platform()))
            printLn(OS.exists(path))
            printLn(OS.isDir("."))
            let entries = OS.listdir(".")
            printLn(typeof(entries))
        """,
        contains=[
            "lib/myfolder/test.py",
            "test.py",
            "lib/myfolder",
            ".py",
            "String",
            "List",
            "false",
            "true",
        ],
        not_contains=["runtime error", "semantic error", "parse error", "emit error", "verify warning"],
    ),
    Case(
        name="native_document_literals_runtime",
        source="""
            use <IO>
            use <List>
            use <XML>
            use <JSON>
            use <YAML>
            use <CSV>

            let name = "Axiom"

            imm doc: XML = xml <test>{name}</test>
            IO.Out.printLn(doc.text("test"))
            let matches = doc.getElementsByTagName("test")
            IO.Out.printLn(matches.length)
            let changed = doc.setText("test", "Done")
            IO.Out.printLn(changed.text("test"))

            imm data: JSON = json {"name": name}
            IO.Out.printLn(data.get("name"))
            let updated = data.set("lang", "Axiom")
            IO.Out.printLn(updated.get("lang"))
            IO.Out.printLn(updated.toJson())

            imm config: YAML = yaml "name: {name}"
            IO.Out.printLn(config.get("name"))
            let config2 = config.set("mode", "dev")
            IO.Out.printLn(config2.get("mode"))

            imm table: CSV = csv "name,score\\n{name},10"
            IO.Out.printLn(table.cell(1, 0))
            let table2 = table.setCell(1, 1, "11")
            IO.Out.printLn(table2.cell(1, 1))
        """,
        contains=["Axiom", "1", "Done", '"lang":"Axiom"', "dev", "11"],
        not_contains=["runtime error", "semantic error", "parse error", "emit error", "verify warning"],
    ),
    Case(
        name="multiline_xml_literals_runtime",
        source="""
            use <IO>
            use <String>
            use <XML>

            fn page(title: String): XML {
                ret xml <body>
                    <head>{title}</head>
                    <content>
                        Loaded
                    </content>
                </body>
            }

            let doc = page("Axiom")
            IO.Out.printLn(doc.text("head"))
            IO.Out.printLn(doc.text("content").trim())

            let wrapped = xml (
                <body>
                    <content>Wrapped</content>
                </body>
            )
            IO.Out.printLn(wrapped.text("content"))

            let grouped = (xml <body>
                <content>Grouped</content>
            </body>)
            IO.Out.printLn(grouped.text("content"))
        """,
        contains=["Axiom", "Loaded", "Wrapped", "Grouped"],
        not_contains=["runtime error", "semantic error", "parse error", "emit error", "verify warning"],
    ),
    Case(
        name="syntax_type_system_feature_pass_runtime",
        source="""
            use <IO>
            use <List>
            use <Map>

            fn double(x: Int): Int {
                ret x * 2
            }

            fn add(x: Int, y: Int): Int {
                ret x + y
            }

            let big = 1_000
            let hex = 0x10
            let binary = 0b1010
            let octal = 0o7
            IO.Out.printLn(big + hex + binary + octal)

            let logic = not false and true or false
            IO.Out.printLn(logic)

            let maybe = null
            let fallback = maybe ?? "fallback"
            IO.Out.printLn(fallback)

            let score = 9
            let category = score > 5 ? "high" : "low"
            IO.Out.printLn(category)
            IO.Out.printLn(score is Int)
            IO.Out.printLn(score as Float)

            let piped = 5 |> double
            IO.Out.printLn(piped)
            let pipedCall = 5 |> add(7)
            IO.Out.printLn(pipedCall)

            let values = [1, 2, 3, 4]
            let [first, second, ...rest] = values
            IO.Out.printLn(first)
            IO.Out.printLn(second)
            IO.Out.printLn(rest.length)

            let [withDefault = 42] = [null]
            IO.Out.printLn(withDefault)

            let table = map {"name": "Ada", "age": 36}
            let {name, age: years} = table
            IO.Out.printLn(name)
            IO.Out.printLn(years)

            let nested = [map {"x": 8}]
            let [{x}] = nested
            IO.Out.printLn(x)

            let a = 0
            let b = 0
            [a, b] = [11, 12]
            IO.Out.printLn(a + b)

            let expanded = [0, ...values, 5]
            IO.Out.printLn(expanded.length)
            let merged = map {...table, "city": "NYC"}
            IO.Out.printLn(merged.get("city"))
        """,
        contains=[
            "1033",
            "true",
            "fallback",
            "high",
            "9.000000",
            "10",
            "12",
            "3",
            "42",
            "Ada",
            "36",
            "8",
            "23",
            "6",
            "NYC",
        ],
        not_contains=["runtime error", "semantic error", "parse error", "emit error", "verify warning"],
    ),
    Case(
        name="time_module_runtime",
        source="""
            use <IO>
            use <Time>

            printLn(typeof(Time.now()))
            printLn(Time.elapsed(1.0, 3.5))
        """,
        contains=["Float", "2.500000"],
        not_contains=["runtime error", "semantic error", "parse error", "emit error", "verify warning"],
    ),
    Case(
        name="lowered_ellipsis_stdlib_bytecode",
        args=["--bytecode"],
        source="""
            use <OS>
            use <Path>
            use <Time>

            let now = Time.now()
            Time.sleep(0)
            let cwd = OS.cwd()
            let base = Path.basename("lib/file.ax")
        """,
        contains=["TIME_NOW", "SLEEP", "OS_CWD", "PATH_BASENAME"],
        not_contains=[
            "NAMESPACE_CALL",
            "CALL Time_now",
            "CALL OS_cwd",
            "CALL Path_basename",
            "semantic error",
            "parse error",
            "verify error",
            "emit error",
        ],
    ),
    Case(
        name="invalid_lower_body_diagnostic",
        args=["--check"],
        source="""
            @lower
            fn bad(): Int {
                ret bytecode("TIME_NOW")
            }
        """,
        exit_code=1,
        contains=["verify error AXV1503: @lower functions must use `...` instead of a bytecode wrapper body"],
        not_contains=["parse error", "semantic error", "emit error"],
    ),
    Case(
        name="omit_dir_decorator",
        args=["--bytecode"],
        source="""
            @omitDir
            fn hidden(): Int {
                ret 1
            }

            fn visible(): Int {
                ret 2
            }

            struct Tool {
                value: Int

                @omitDir
                @method
                fn hiddenMethod(): Int {
                    ret self.value
                }

                @method
                fn visibleMethod(): Int {
                    ret self.value
                }
            }

            fn main(): Void {
                @omitDir
                let hiddenAlias = visible
                let visibleAlias = visible
                let scopeInfo = dir()
                let toolInfo = dir(Tool(value=1))
            }

            main()
        """,
        contains=[
            '~"visible"',
            '~"visibleAlias"',
            '~"visibleMethod"',
            '~"value"',
        ],
        not_contains=[
            '~"hidden"',
            '~"hiddenAlias"',
            '~"hiddenMethod"',
            "semantic error",
            "parse error",
            "emit error",
        ],
    ),
    Case(
        name="union_type_annotations_check",
        args=["--check"],
        source="""
            typealias Identifier = Int | String

            fn passthrough(value: Identifier): Identifier {
                ret value
            }

            let numeric: Identifier = 7
            let textual: Identifier = "user"
            let optional: Int | Null = null
            let explicit: List<Int | String> = [1, "two"]
        """,
        not_contains=["semantic error", "parse error", "verify error", "emit error"],
    ),
    Case(
        name="union_type_rejection_diagnostic",
        args=["--check"],
        source="""
            typealias Identifier = Int | String
            let bad: Identifier = true
        """,
        exit_code=1,
        contains=["semantic error: Cannot assign Boolean to Integer | String"],
    ),
    Case(
        name="collection_generic_rejection_diagnostic",
        args=["--check"],
        source="""
            let numbers: Set<Int> = set {"bad", 1}
            let table: Map<String, Int> = map {"ok": 1, "bad": "two"}
        """,
        exit_code=1,
        contains=[
            "semantic error: Cannot assign Set<String | Integer> to Set<Integer>",
            "semantic error: Cannot assign Map<String, Integer | String> to Map<String, Integer>",
        ],
        not_contains=["parse error", "verify error", "emit error"],
    ),
    Case(
        name="stdlib_surface_check",
        args=["--check"],
        source="""
            use <IO>
            use <Math>
            use <Random>
            use <Error>
            use <JSON>

            let truth: Bool = true
            let inverted: Bool = truth.not()
            let truthInt: Int = truth.toInt()
            let truthFloat: Float = truth.toFloat()
            let truthString: String = truth.toString()

            let integer: Int = -7
            let intAbs: Int = integer.abs()
            let intFloat: Float = integer.toFloat()
            let intBool: Bool = integer.toBool()
            let intString: String = integer.toString()

            let decimal: Float = -7.5
            let floatAbs: Float = decimal.abs()
            let rounded: Float = decimal.round()
            let floored: Float = decimal.floor()
            let ceiled: Float = decimal.ceil()
            let rooted: Float = 9.0.sqrt()
            let decimalInt: Int = decimal.toInt()
            let decimalBool: Bool = decimal.toBool()
            let decimalString: String = decimal.toString()
            let nanCheck: Bool = decimal.isNaN()
            let infCheck: Bool = decimal.isInf()

            let title: String = " Axiom "
            let titleLen: Int = title.length
            let upper: String = title.toUpperCase()
            let lower: String = title.toLowerCase()
            let trimmed: String = title.trim()
            let found: Int = title.find("x")
            let sub: String = title.substring(1)
            let parts: List<String> = title.split("i")
            let joined: String = title.concat("Lang")
            let same: Bool = title.equals(" Axiom ")
            let titleSelf: String = title.toString()

            let values: List<Any> = [3, 1, 2]
            let listLen: Int = values.length
            let cloned: List<Any> = values.clone()
            values.push(4)
            let popped: Any = values.pop()
            values.fill(2, 9)
            values.insert(1, 7)
            values.erase(0)
            values.reverse()
            values.sort()
            let item: Any = values.get(0)
            values.set(0, 5)
            let sliced: List<Any> = values.slice(0)
            let mergedList: List<Any> = values.concat([8, 9])
            let listFind: Int = values.find(5)
            let listSet: Set<Any> = values.toSet()
            let listVector: Vector = [1, 2, 3, 4].toVector()
            let listMatrix: Matrix = [1, 2, 3, 4].toMatrix(2, 2)
            values.clear()

            let table: Map<String, Any> = map {"name": "Axiom", "version": 1}
            let hasName: Bool = table.has("name")
            let mapValue: Any = table.get("name")
            table.set("stable", true)
            table.delete("version")
            let keys: List<String> = table.keys()
            let mapValues: List<Any> = table.values()
            let entries: List<Any> = table.entries()
            let mergedMap: Map<String, Any> = table.merge(map {"other": 2})
            let mapList: List<Any> = table.toList()
            let mapKeySet: Set<Any> = table.keysSet()
            let mapValueSet: Set<Any> = table.valuesSet()

            let seen: Set<Any> = set {1, 2}
            seen.add(3)
            let hasTwo: Bool = seen.has(2)
            seen.delete(1)
            let unioned: Set<Any> = seen.union(set {4})
            let intersected: Set<Any> = seen.intersect(set {2})
            let differenced: Set<Any> = seen.difference(set {3})
            let symdiffed: Set<Any> = seen.symmetricDifference(set {5})

            let vector: Vector = vec [1, 2, 3]
            let vectorLen: Int = vector.length
            vector.push(4)
            let vectorItem: Float = vector.get(0)
            vector.set(0, 9)
            let vectorOther: Vector = vec [3, 2, 1, 0]
            let vectorAdd: Vector = vector.add(vectorOther)
            let vectorSub: Vector = vector.subtract(vectorOther)
            let vectorScale: Vector = vector.scale(2)
            let vectorDot: Float = vector.dot(vectorOther)
            let vectorMag: Float = vector.magnitude()
            let vectorNorm: Vector = vector.normalize()
            let vectorDistance: Float = vector.distance(vectorOther)
            let vectorLerp: Vector = vector.lerp(vectorOther, 0.5)
            let vectorAngle: Float = vector.angle(vectorOther)
            let vectorProject: Vector = vector.project(vectorOther)
            let vectorReflect: Vector = vector.reflect(vectorOther)
            let vectorList: List<Any> = vector.toList()
            let vectorSet: Set<Any> = vector.toSet()
            let vectorMatrix: Matrix = vector.toMatrix(2, 2)
            let vector3: Vector = vec [1, 0, 0]
            let vectorCross: Vector = vector3.cross(vec [0, 1, 0])

            let matrix: Matrix = mat [[1, 0], [0, 1]]
            let rows: Int = matrix.rows()
            let cols: Int = matrix.cols()
            let matrixLen: Integer = matrix.length
            let matrixItem: Float = matrix.get(0)
            matrix.set(0, 3)
            let matrixOther: Matrix = mat [[2, 0], [0, 2]]
            let matrixAdd: Matrix = matrix.add(matrixOther)
            let matrixSub: Matrix = matrix.subtract(matrixOther)
            let matrixMul: Matrix = matrix.multiply(matrixOther)
            let matrixScale: Matrix = matrix.scale(2)
            let matrixTranspose: Matrix = matrix.transpose()
            let matrixDet: Float = matrix.determinant()
            let matrixInv: Matrix = matrix.inverse()
            let matrixRank: Int = matrix.rank()
            let matrixTrace: Float = matrix.trace()
            let matrixRref: Matrix = matrix.rref()
            let matrixList: List<Any> = matrix.toList()
            let matrixSet: Set<Any> = matrix.toSet()
            let matrixVector: Vector = matrix.toVector()

            let r0: Number = Math.acos(0.5)
            let r1: Number = Math.acosh(2)
            let r2: Number = Math.acot(2)
            let r3: Number = Math.acoth(2)
            let r4: Number = Math.acsc(2)
            let r5: Number = Math.acsch(2)
            let r6: Number = Math.asec(2)
            let r7: Number = Math.asech(0.5)
            let r8: Number = Math.asin(0.5)
            let r9: Number = Math.asinh(2)
            let r10: Number = Math.atan(1)
            let r11: Number = Math.atan2(1, 2)
            let r12: Number = Math.atanh(0.5)
            let r13: Number = Math.cos(1)
            let r14: Number = Math.cosh(1)
            let r15: Number = Math.cot(1)
            let r16: Number = Math.coth(1)
            let r17: Number = Math.csc(1)
            let r18: Number = Math.csch(1)
            let r19: Number = Math.hypot(3, 4)
            let r20: Number = Math.sec(1)
            let r21: Number = Math.sech(1)
            let r22: Number = Math.sin(1)
            let r23: Number = Math.sinh(1)
            let r24: Number = Math.tan(1)
            let r25: Number = Math.tanh(1)
            let r26: Number = Math.ln(2)
            let r27: Number = Math.log(8, 2)
            let r28: Number = Math.log2(8)
            let r29: Number = Math.log10(100)
            let r30: Number = Math.sqrt(9)
            let r31: Number = Math.cbrt(8)
            let r32: Number = Math.pow(2, 3)
            let r33: Number = Math.exp(1)
            let r34: Number = Math.clamp(10, 0, 5)
            let r35: Number = Math.abs(-3)
            let r36: Number = Math.round(3.4)
            let r37: Number = Math.floor(3.9)
            let r38: Number = Math.ceil(3.1)
            let r39: Number = Math.sign(-3)
            let r40: Number = Math.max(1, 2)
            let r41: Number = Math.min(1, 2)
            let r42: Int = Math.lcm(6, 8)
            let r43: Int = Math.gcd(6, 8)
            let r44: Number = Math.deg2rad(180)
            let r45: Number = Math.rad2deg(3.14)

            let generatedFloat: Float = Random.random()
            let generatedInt: Int = Random.randomInt(1, 3)
            let generatedRange: Number = Random.randomRange(1, 3)

            let err: Error = errorNew("Example", "message")
            let errType: String = err.type()
            let errMessage: String = err.message()
            let errMatches: Bool = err.is("Example")
            assert(true, "stdlib assert")

            let jsonValue: Any = JSON.parse("{\\"name\\":\\"Axiom\\",\\"values\\":[1,2]}")
            let jsonTextFromModule: String = JSON.stringify(jsonValue)
            let jsonValueAlias: Any = JSON.fromString("[1,2]")
            let jsonTextAlias: String = JSON.toString(jsonValueAlias)

            IO.Out.print("x")
            IO.Out.printLn("x")
            IO.Out.println("x")
            let exists: Bool = IO.In.fileExists("missing.ax")
            let readText: String = IO.In.readFile("missing.ax")
            let readJson: Any = IO.In.readJson("missing.json")
            let jsonText: String = IO.Out.toJson([1, 2])
            let parsedJson: Any = IO.In.parseJson("[1,2]")
            IO.Out.writeFile("tmp.txt", "x")
            IO.Out.appendFile("tmp.txt", "y")
            IO.Out.writeJson("tmp.json", map {"value": 1})
            JSON.write("json-api-test.json", map {"name": "Axiom", "value": 1})
            JSON.writeFile("json-api-test-file.json", [1, 2, 3])
            let jsonFromFile: Any = JSON.read("json-api-test.json")
            let jsonFromFileAlias: Any = JSON.readFile("json-api-test-file.json")
            IO.Out.deleteFile("tmp.txt")
            let now: Any = IO.timeNow()
            IO.sleep(0)
        """,
        not_contains=["semantic error", "parse error", "emit error"],
    ),
    Case(
        name="collection_generators_runtime",
        source="""
            use <IO>
            use <Random>

            let rows = 4
            let cols = 8
            let matrix: Matrix = mat [[Random.randomRange(0.0, 100.0) for col in [0..cols]] for row in [0..rows]]
            let values: List<Any> = matrix.toList()
            let unique: Set<Any> = matrix.toSet()
            let vector: Vector = values.toVector()
            let evenSquares: List<Any> = [(i * i) for i in [0..10] if ((i % 2) == 0)]
            let squareSet: Set<Any> = set {(i * i) for i in [0..10]}
            let squareVector: Vector = vec [(i * i) for i in [0..4]]
            let squareMap: Map<String, Any> = map {i.toString(): (i * i) for i in [0..4]}

            IO.Out.printLn(matrix.rows())
            IO.Out.printLn(matrix.cols())
            IO.Out.printLn(values.length)
            IO.Out.printLn(vector.length)
            IO.Out.printLn(evenSquares.length)
            IO.Out.printLn(squareMap.keys().length)
        """,
        contains=["4", "8", "32", "5"],
        not_contains=["runtime error", "semantic error", "parse error"],
    ),
    Case(
        name="types_interop_runtime",
        source="""
            use <IO>
            use <Types>

            struct Point extends Object {
                x: Int
                y: Int
            }

            let point = Point(2, 3)
            printLn(point.toString())
            printLn(point.toList().length)
            printLn(point.toMap().get("type"))
            printLn(Types.toString([1, 2]))
            printLn(Types.toList(set {1, 2}).length)
            printLn(Types.toSet([1, 2]).has(2))
            printLn("42".toInt())
            printLn("3.5".toFloat())
            printLn(true.toList().length)
            printLn((7).toMap().get("value"))
            printLn((vec [1, 2]).toString())
            printLn((mat [[1, 2], [3, 4]]).toMap().get("value").toString())
        """,
        contains=[
            "Point{x: 2, y: 3}",
            "Struct",
            "[1, 2]",
            "true",
            "42",
            "3.500000",
            "vec(1.000000, 2.000000)",
            "[1.000000, 2.000000, 3.000000, 4.000000]",
        ],
        not_contains=["runtime error", "semantic error", "parse error", "emit error"],
    ),
    Case(
        name="inline_functions_runtime",
        source="""
            use <IO>

            let values = [0..10]
            let evens = values.filter((x, idx) => { ret (x % 2) == 0 })
            let doubled = evens.map((x, idx) => { ret x * 2 })
            let total = doubled.reduce((acc, x, idx) => { ret acc + x }, 0)
            let addOne: Fn = (x) => { ret x + 1 }

            let vecValues = vec [1, 2, 3, 4]
            let vecFiltered = vecValues.filter((x) => { ret x > 2 })
            let vecMapped = vecFiltered.map((x) => { ret x * 10 })
            let vecTotal = vecMapped.reduce((acc, x) => { ret acc + x }, 0)

            IO.Out.printLn(evens.length)
            IO.Out.printLn(total)
            IO.Out.printLn(addOne(3))
            IO.Out.printLn(vecFiltered.length)
            IO.Out.printLn(vecTotal)
        """,
        contains=["5", "40", "4", "2", "70"],
        not_contains=["runtime error", "semantic error", "parse error", "emit error"],
    ),
    Case(
        name="tuple_type_annotations_runtime",
        source="""
            use <IO>

            let bounds: [Int, Int] = [10, 20]
            let values = [1, 2, 3]
            let doubled = values.map((x) => { ret x * 2 })

            IO.Out.printLn(bounds[0])
            IO.Out.printLn(bounds[1])
            IO.Out.printLn(doubled.length)
        """,
        contains=["10", "20", "3"],
        not_contains=["runtime error", "semantic error", "parse error", "emit error"],
    ),
    Case(
        name="struct_constructor_runtime",
        source="""
            use <IO>

            struct Point {
                x: Int = 0
                y: Int = 0

                @constructor
                fn init(x: Int, y: Int) {
                    self.x = x
                    self.y = y
                }

                @method
                fn sum() -> Int {
                    ret self.x + self.y
                }
            }

            let point = Point(3, 4)
            IO.Out.printLn(point.x)
            IO.Out.printLn(point.sum())
        """,
        contains=["3", "7"],
        not_contains=["runtime error", "semantic error", "parse error", "emit error"],
    ),
    Case(
        name="struct_keyword_constructor_runtime",
        source="""
            use <IO>

            struct User {
                imm id: Int
                name: String = "Guest"
                age: Int = 0
            }

            let first = User(id=7, age=4)
            let second = User(9, name="Ada")

            IO.Out.printLn(first.id)
            IO.Out.printLn(first.name)
            IO.Out.printLn(second.name)
            IO.Out.printLn(second.age)
        """,
        contains=["7", "Guest", "Ada", "0"],
        not_contains=["runtime error", "semantic error", "parse error", "emit error"],
    ),
    Case(
        name="defer_runtime",
        source="""
            use <IO>

            @defer
            fn exit() {
                IO.Out.printLn("Program Exitted")
            }

            IO.Out.printLn("Body")
        """,
        contains=["Body", "Program Exitted"],
        not_contains=["runtime error", "semantic error", "parse error", "emit error"],
    ),
    Case(
        name="entry_and_defer_runtime",
        source="""
            use <IO>

            @defer
            fn cleanup() {
                IO.Out.printLn("cleanup")
            }

            @entry
            fn start() -> Void {
                IO.Out.printLn("entry")
            }

            IO.Out.printLn("init")
        """,
        contains=["init", "entry", "cleanup"],
        not_contains=["runtime error", "semantic error", "parse error", "emit error"],
    ),
    Case(
        name="char_native_runtime",
        source="""
            use <IO>
            use <Char>

            fn show(ch: Char) -> Char {
                ret ch
            }

            let ch: Char = 'A'
            IO.Out.printLn(show(ch))
            IO.Out.printLn(ch.toInt())
            IO.Out.printLn(typeof(ch))
        """,
        contains=["A", "65", "Char"],
        not_contains=["runtime error", "semantic error", "parse error", "emit error"],
    ),
    Case(
        name="struct_inheritance_runtime",
        source="""
            use <IO>

            interface Named {
                fn name() -> String
            }

            struct Base {
                protected value: Int = 5

                @method
                fn read() -> Int {
                    ret self.value
                }
            }

            struct Child extends Base implements Named {
                protected nameValue: String = "Ada"

                @method
                fn name() -> String {
                    ret self.nameValue
                }

                @method
                fn total() -> Int {
                    ret self.value + 1
                }
            }

            let child = Child()

            IO.Out.printLn(child.read())
            IO.Out.printLn(child.total())
            IO.Out.printLn(child.name())
        """,
        contains=["5", "6", "Ada"],
        not_contains=["runtime error", "semantic error", "parse error", "emit error"],
    ),
    Case(
        name="struct_assignability_check",
        args=["--check"],
        source="""
            interface Named {
                fn name() -> String
            }

            struct Base {
            }

            struct Child extends Base implements Named {
                @method
                fn name() -> String {
                    ret "Ada"
                }
            }

            let child = Child()
            let base: Base = child
            let named: Named = child
        """,
        not_contains=["semantic error", "parse error", "emit error"],
    ),
    Case(
        name="struct_runtime_dispatch_and_private_access",
        source="""
            use <IO>

            struct SecretBase {
                private hidden: Int = 9

                @method
                fn reveal() -> Int {
                    ret self.hidden
                }
            }

            struct SecretChild extends SecretBase {
                @method
                fn plusOne() -> Int {
                    ret self.reveal() + 1
                }
            }

            let child = SecretChild()
            let base: SecretBase = child

            IO.Out.printLn(base.reveal())
            IO.Out.printLn(child.plusOne())
        """,
        contains=["9", "10"],
        not_contains=["runtime error", "semantic error", "parse error", "emit error"],
    ),
    Case(
        name="language_features_check",
        args=["--check"],
        source="""
            use <IO>
            use <Error>

            typealias Identifier = Int

            interface Named {
                fn name(): String
            }

            struct Person implements Named {
                nameValue: String
                age: Int = 0

                @method
                fn name(): String {
                    ret self.nameValue
                }

                @property
                fn displayName(): String {
                    ret self.nameValue
                }

                @staticmethod
                fn guest() -> Person {
                    ret Person("Guest", 0)
                }
            }

            exception MissingUser {
                @property
                fn message(): String {
                    ret "missing user"
                }
            }

            namespace People {
                fn make(name: String, *, age: Int = 1): Person {
                    ret Person(name, age)
                }
            }

            @escaping
            fn ping(name: String = "pong"): String {
                ret name
            }

            fn choose(status: Int): String {
                match (status) {
                    case 400:
                    case 200:
                        ret "ok"
                    case 401..500:
                        ret "auth"
                    default:
                        ret "none"
                }
            }

            fn looped(limit: Int): Int {
                let i = 0
                do {
                    i += 1
                } while (i < limit) else {
                    i += 10
                }

                for (n in [0..3]) {
                    if (n == 1) {
                        continue
                    } elif (n == 2) {
                        break
                    } else {
                        i += n
                    }
                } else {
                    i += 100
                }
                ret i
            }

            fn guardVoid(): Void {
                guard (true)
            }

            fn guardString(): String {
                guard (true), "ok"
                ret "fallback"
            }

            let id: Identifier = 7
            let person = People.make("Axiom", age=4)
            let display: String = person.displayName
            let guest = Person.guest()
            let pingRef: Fn = ping
            let printer: Fn = IO.Out.printLn
            let pong: String = ping "pong"
            let matrixInfo = dir(mat [[1, 2], [3, 4]])
            let scopeInfo = dir()
            guard (id > 0) else {
                assert(true, "guard")
            }
            assert(true, "works")
            printer("from ref")
            pingRef("from ref")
            let selected = choose(401)
            let count = looped(2)
            guardVoid()
            let guardResult = guardString()
            label done
            goto done
        """,
        not_contains=["semantic error", "parse error", "emit error"],
    ),
    Case(
        name="module_exports_check",
        args=["--check"],
        extra_files={
            "Tools.ax": """
                module Tools

                namespace Format {
                    fn shout(value: String): String {
                        ret value.toUpperCase()
                    }
                }

                struct Widget {
                    name: String

                    @method
                    fn displayName(): String {
                        ret self.name
                    }
                }

                fn visible(): String {
                    ret "visible"
                }

                fn hidden(): String {
                    ret "hidden"
                }

                export Format
                export Widget
                export visible
            """,
        },
        source="""
            use <Tools>

            let widget = Widget("Axiom")
            let display = widget.displayName()
            let loud = Format.shout(visible())
        """,
        not_contains=["semantic error", "parse error", "emit error"],
    ),
    Case(
        name="include_keyword_diagnostic",
        source="include <Random>",
        exit_code=1,
        contains=[
            "parse error: Use `use <Module>` for imports; `include` is not a valid import keyword",
            "-->",
            "#L1:1",
            "^",
        ],
    ),
    Case(
        name="immutable_mutating_method_diagnostic",
        args=["--check"],
        source="""
            imm values: List<Any> = [1, 2]
            values.push(3)
        """,
        exit_code=1,
        contains=[
            "semantic error: Cannot call mutating method `push` on immutable binding `values`",
            "-->",
            "#L2:1",
        ],
    ),
    Case(
        name="keyword_assignment_diagnostic",
        args=["--check"],
        source="""
            fn sum(*, x: Int, y: Int): Int {
                ret x + y
            }

            let value = sum(x: 1, y: 2)
        """,
        exit_code=1,
        contains=["parse error", "-->", "#L5:"],
    ),
    Case(
        name="invalid_property_decorator_diagnostic",
        args=["--check"],
        source="""
            @property
            fn value(): Int {
                ret 1
            }
        """,
        exit_code=1,
        contains=[
            "semantic error: @property is only valid on struct methods or namespace extension methods",
            "-->",
            "#L1:1",
        ],
    ),
    Case(
        name="invalid_constructor_decorator_diagnostic",
        args=["--check"],
        source="""
            struct Broken {
                @constructor
                fn build() {
                }
            }
        """,
        exit_code=1,
        contains=[
            "semantic error: @constructor must annotate a method named `init`",
            "-->",
            "#L3:5",
        ],
    ),
    Case(
        name="invalid_defer_decorator_diagnostic",
        args=["--check"],
        source="""
            @defer
            fn exit(code: Int) {
            }
        """,
        exit_code=1,
        contains=[
            "semantic error: @defer function `exit` cannot take parameters",
            "-->",
            "#L2:1",
        ],
    ),
    Case(
        name="invalid_entry_decorator_diagnostic",
        args=["--check"],
        source="""
            @entry
            fn start(code: Int) -> Int {
                ret code
            }
        """,
        exit_code=1,
        contains=[
            "semantic error: @entry function `start` cannot take parameters",
            "semantic error: @entry function `start` must not declare a non-Void return type",
            "-->",
            "#L2:1",
        ],
    ),
    Case(
        name="invalid_struct_keyword_constructor_diagnostic",
        args=["--check"],
        source="""
            struct User {
                id: Int
                name: String
            }

            let user = User(name="Ada", id=1, name="Grace")
        """,
        exit_code=1,
        contains=[
            "verify error AXV2301: Duplicate argument `name`",
            "-->",
            "#L6:",
        ],
    ),
    Case(
        name="verify_ret_outside_function_diagnostic",
        args=["--check"],
        source="""
            ret 1
        """,
        exit_code=1,
        contains=[
            "verify error AXV1201: `ret` is only valid inside a function",
            "#L1:1",
        ],
    ),
    Case(
        name="verify_missing_return_diagnostic",
        args=["--check"],
        source="""
            fn value() -> Int {
                let x = 1
            }
        """,
        exit_code=1,
        contains=[
            "verify error AXV1501: Function `value` must return a value on every path",
            "#L1:1",
        ],
    ),
    Case(
        name="verify_invalid_namespace_member_diagnostic",
        args=["--check"],
        source="""
            namespace Tools {
                struct Hidden {
                    value: Int
                }
            }
        """,
        exit_code=1,
        contains=[
            "verify error AXV1301: Namespaces may only contain functions, variables, or nested namespaces",
            "#L2:5",
        ],
    ),
    Case(
        name="verify_invalid_assignment_target_diagnostic",
        args=["--check"],
        source="""
            1 = 2
        """,
        exit_code=1,
        contains=[
            "verify error AXV2201: Left side of assignment must be a variable, field, or index",
            "#L1:1",
        ],
    ),
    Case(
        name="verify_unknown_goto_label_diagnostic",
        args=["--check"],
        source="""
            goto missing
        """,
        exit_code=1,
        contains=[
            "verify error AXV1208: `goto` references unknown label `missing`",
            "#L1:1",
        ],
    ),
    Case(
        name="private_field_access_diagnostic",
        args=["--check"],
        source="""
            struct Secret {
                private code: Int = 7
            }

            let secret = Secret()
            let code = secret.code
        """,
        exit_code=1,
        contains=["semantic error: Cannot access private field `code` on struct Secret"],
    ),
    Case(
        name="protected_field_access_diagnostic",
        args=["--check"],
        source="""
            struct Parent {
                protected value: Int = 7
            }

            let parent = Parent()
            let value = parent.value
        """,
        exit_code=1,
        contains=["semantic error: Cannot access protected field `value` on struct Parent"],
    ),
    Case(
        name="field_shadowing_diagnostic",
        args=["--check"],
        source="""
            struct Parent {
                value: Int
            }

            struct Child extends Parent {
                value: Int
            }
        """,
        exit_code=1,
        contains=["semantic error: Field `value` on struct Child cannot shadow inherited field of the same name"],
    ),
    Case(
        name="override_mismatch_diagnostic",
        args=["--check"],
        source="""
            struct Parent {
                @method
                fn value(x: Int) -> Int {
                    ret x
                }
            }

            struct Child extends Parent {
                @method
                fn value(x: String) -> Int {
                    ret 1
                }
            }
        """,
        exit_code=1,
        contains=["semantic error: Override parameter `x` on `value` has type String, expected Integer"],
    ),
    Case(
        name="unexported_symbol_diagnostic",
        args=["--check"],
        extra_files={
            "PrivateTools.ax": """
                module PrivateTools

                fn hidden(): String {
                    ret "hidden"
                }
            """,
        },
        source="""
            use <PrivateTools>
            let value = hidden()
        """,
        exit_code=1,
        contains=["semantic error: Unknown function or callable: hidden", "-->", "#L2:13"],
    ),
    Case(
        name="runtime_trace_diagnostic",
        source="""
            use <IO>

            let xs = [1]
            IO.Out.printLn(xs.get(5))
        """,
        exit_code=1,
        contains=[
            "runtime error: IndexError",
            "-->",
            "#L",
        ],
        not_contains=["(fn=", "(pc=", "[exec]"],
    ),
    Case(
        name="defer_runtime_error",
        source="""
            use <IO>

            @defer
            fn exit() {
                IO.Out.printLn("Program Exitted")
            }

            let xs = [1]
            IO.Out.printLn(xs.get(5))
        """,
        exit_code=1,
        contains=[
            "Program Exitted",
            "runtime error: IndexError",
        ],
        not_contains=["(fn=", "(pc=", "[exec]"],
    ),
]


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--axiom", required=True, type=Path)
    parser.add_argument("--project-root", required=True, type=Path)
    args = parser.parse_args()

    failures: list[str] = []
    for case in CASES:
        ok, message = run_case(args.axiom, args.project_root, case)
        if ok:
            print(f"PASS {message}")
        else:
            print(f"FAIL {case.name}", file=sys.stderr)
            failures.append(message)

    if failures:
        print("\n\n".join(failures), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
