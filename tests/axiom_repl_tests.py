#!/usr/bin/env python3
import argparse
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Optional


def run_repl(axiom: Path, aic: Path, source: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [str(axiom), "repl", "--aic", str(aic)],
        input=source,
        text=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        check=False,
    )


def require(name: str, completed: subprocess.CompletedProcess[str], expected: list[str],
            forbidden: Optional[list[str]] = None) -> list[str]:
    errors: list[str] = []
    combined = completed.stdout + completed.stderr
    if completed.returncode != 0:
        errors.append(f"{name}: expected exit 0, got {completed.returncode}")
    for text in expected:
        if text not in combined:
            errors.append(f"{name}: missing {text!r}")
    for text in forbidden or []:
        if text in combined:
            errors.append(f"{name}: unexpected {text!r}")
    return errors


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--axiom", required=True, type=Path)
    parser.add_argument("--aic", required=True, type=Path)
    args = parser.parse_args()

    failures: list[str] = []

    state = run_repl(
        args.axiom,
        args.aic,
        """
let x: Int = 4
x + 3
x = x + 1
x
fn double(value: Int): Int {
    ret value * 2
}
double(x)
/**
 * Triples a number.
 */
@omitDir
fn triple(value: Int): Int {
    ret value * 3
}
triple(x)
:type x
:history
:quit
""".lstrip(),
    )
    failures.extend(require(
        "state",
        state,
        ["7\n", "5\n", "10\n", "15\n", "Integer\n", "let x: Int = 4", "fn double", "fn triple"],
        ["runtime error", "parse error", "semantic error"],
    ))

    multiline_xml = run_repl(
        args.axiom,
        args.aic,
        """
use <XML>
let doc = xml <body>
    <content>Axiom</content>
</body>
doc.text("content")
:quit
""".lstrip(),
    )
    failures.extend(require(
        "multiline_xml",
        multiline_xml,
        ["Axiom\n"],
        ["runtime error", "parse error", "semantic error", "Unterminated XML"],
    ))

    recovery = run_repl(
        args.axiom,
        args.aic,
        """
missing + 1
2 + 2
:bytecode
:reset
:history
:quit
""".lstrip(),
    )
    failures.extend(require(
        "recovery",
        recovery,
        ["Unknown identifier: missing", "4\n", ".main", "Session reset.", "use <IO>"],
        ["runtime error"],
    ))

    with tempfile.TemporaryDirectory(prefix="axiom-repl-test-") as temp:
        root = Path(temp)
        loaded = root / "loaded.ax"
        saved = root / "saved.ax"
        loaded.write_text("let loadedValue: Int = 8\n", encoding="utf-8")
        files = run_repl(
            args.axiom,
            args.aic,
            f":load {loaded}\nloadedValue + 1\n:save {saved}\n:quit\n",
        )
        failures.extend(require("load_save", files, ["9\n"], ["repl error", "runtime error"]))
        if not saved.exists() or "let loadedValue: Int = 8" not in saved.read_text(encoding="utf-8"):
            failures.append("load_save: saved session does not contain loaded source")

    if failures:
        print("\n".join(failures), file=sys.stderr)
        return 1
    print("PASS axiom_repl")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
