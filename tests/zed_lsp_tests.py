#!/usr/bin/env python3
import sys
import unittest
from pathlib import Path


PROJECT_ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PROJECT_ROOT / "ext" / "zed" / "server"))

from axiom_lsp import AxiomServer  # noqa: E402


class CompletionTests(unittest.TestCase):
    def setUp(self) -> None:
        self.server = AxiomServer()
        self.server.root = PROJECT_ROOT
        self.server.extension_root = PROJECT_ROOT / "ext" / "zed"
        self.server.stdlib_root = PROJECT_ROOT / "stdlib"
        self.server.reindex_all()

    def complete(self, source: str, line: int, character: int) -> list[dict]:
        uri = "file:///tmp/axiom-zed-lsp-test.ax"
        self.server.documents[uri] = source
        self.server.index_text(uri, source)
        result = self.server.completion(
            {
                "textDocument": {"uri": uri},
                "position": {"line": line, "character": character},
                "context": {},
            }
        )
        return result["items"]

    def test_standard_module_dot_completion(self) -> None:
        items = self.complete("use <Random>\nRandom.", 1, len("Random."))
        labels = {item["label"] for item in items}

        self.assertIn("random", labels)
        self.assertIn("randomInt", labels)
        self.assertIn("randomRange", labels)
        random_item = next(item for item in items if item["label"] == "random")
        self.assertEqual(random_item["textEdit"]["newText"], "random()$0")

    def test_standard_module_partial_member_completion(self) -> None:
        items = self.complete("use <Random>\nRandom.randomI", 1, len("Random.randomI"))
        labels = {item["label"] for item in items}

        self.assertEqual(labels, {"randomInt"})
        random_int = items[0]
        self.assertEqual(random_int["textEdit"]["newText"], "randomInt(${1:min}, ${2:max})$0")
        self.assertEqual(
            random_int["textEdit"]["range"],
            {
                "start": {"line": 1, "character": len("Random.")},
                "end": {"line": 1, "character": len("Random.randomI")},
            },
        )

    def test_document_module_completion(self) -> None:
        items = self.complete("use <", 0, len("use <"))
        labels = {item["label"] for item in items}

        self.assertIn("<XML>", labels)
        self.assertIn("<JSON>", labels)
        self.assertIn("<YAML>", labels)
        self.assertIn("<CSV>", labels)

    def test_document_method_completion_skips_self(self) -> None:
        source = "use <XML>\nimm doc: XML = xml <test></test>\ndoc."
        items = self.complete(source, 2, len("doc."))
        labels = {item["label"] for item in items}

        self.assertIn("getElementsByTagName", labels)
        item = next(item for item in items if item["label"] == "getElementsByTagName")
        self.assertEqual(item["textEdit"]["newText"], "getElementsByTagName(${1:tag})$0")

    def test_types_and_object_member_completion(self) -> None:
        source = (
            "use <Types>\n"
            "struct Point extends Object {\n"
            "    x: Int\n"
            "}\n"
            "let value: Any = [1, 2]\n"
            "value.\n"
            "let point: Point = Point(1)\n"
            "point."
        )

        any_items = self.complete(source, 5, len("value."))
        any_labels = {item["label"] for item in any_items}
        self.assertIn("toString", any_labels)
        self.assertIn("toList", any_labels)
        self.assertIn("toMap", any_labels)

        point_items = self.complete(source, 7, len("point."))
        point_labels = {item["label"] for item in point_items}
        self.assertIn("toString", point_labels)
        self.assertIn("toList", point_labels)
        self.assertIn("x", point_labels)

    def test_integer_base_and_bit_completion(self) -> None:
        source = "let value: Int = 255\nvalue."
        items = self.complete(source, 1, len("value."))
        labels = {item["label"] for item in items}

        for label in {"toBase", "toBinary", "toOctal", "toHex", "bitCount", "bitLength"}:
            self.assertIn(label, labels)

        globals_ = self.complete("", 0, 0)
        global_labels = {item["label"] for item in globals_}
        for label in {"bin", "oct", "hex", "formatInt", "parseInt"}:
            self.assertIn(label, global_labels)

    def test_new_syntax_snippets_and_keywords(self) -> None:
        items = self.complete("", 0, 0)
        labels = {item["label"] for item in items}

        for label in {
            "destructure",
            "destructuremap",
            "coalesce",
            "ternary",
            "pipe",
            "typecheck",
            "cast",
            "spreadlist",
            "spreadmap",
            "lowerfn",
            "and",
            "or",
            "not",
            "is",
            "as",
        }:
            self.assertIn(label, labels)


if __name__ == "__main__":
    unittest.main(verbosity=2)
