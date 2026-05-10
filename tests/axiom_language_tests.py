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
            let matrix: Matrix = mat [[Random.randomRange(0, 100) for col in [0..cols]] for row in [0..rows]]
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
            fn ping(): String {
                ret "pong"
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
            let pong: String = ping
            guard (id > 0) else {
                assert(true, "guard")
            }
            assert(true, "works")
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
            "LIST_GET",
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
