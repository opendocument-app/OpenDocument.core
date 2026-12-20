"""Writes the Python API to .api/python.json.

Needs an importable pyodr, what requirements.txt lists, and doxygen. The
signatures come from the extension module. What the bindings leave without a
docstring gets the comment of its C++ namesake.
"""

from __future__ import annotations

import ast
import json
import operator
import re
import subprocess
import sys
import tempfile
from collections import defaultdict
from pathlib import Path

import pyodr
from doxygen_xml import SITE, Element, description, run, section_note


def stub(directory: Path) -> Path:
    # Silent unless it fails: it reports every expression that `valid` fixes.
    result = subprocess.run(
        [
            sys.executable, "-m", "pybind11_stubgen", "pyodr._core",
            "--output-dir", str(directory),
            "--enum-class-locations", "FontWeight|FontStyle:pyodr._core",
            "--print-invalid-expressions-as-is",
        ],
        capture_output=True,
        text=True,
    )  # fmt: skip
    if result.returncode != 0:
        sys.exit(result.stderr)
    return directory / "pyodr/_core"


def valid(text: str) -> str:
    """The stub with what pybind11 cannot name in Python written as such.

    That is a class registered after the signature, and a default value.
    """

    def default(match: re.Match[str]) -> str:
        name = match[1]
        return {"Logger": "Logger.null()", "Element": "..."}.get(name, f"{name}()")

    text = re.sub(r"<pyodr\._core\.([\w.]+) object at 0x[0-9a-f]+>", default, text)
    text = re.sub(r"\bodr::([\w:]+)", lambda m: python_name(m[1]), text)
    return re.sub(r"\bpyodr\._core\.", "", text)


# as pybind11 translates them
STANDARD_EXCEPTIONS = {
    "std::invalid_argument": "ValueError",
    "std::out_of_range": "IndexError",
    "std::runtime_error": "RuntimeError",
}


def python_name(name: str) -> str:
    """The name a C++ reference has in Python."""
    name = re.sub(r"\(.*\)$", "", name.strip())
    if name in STANDARD_EXCEPTIONS:
        return STANDARD_EXCEPTIONS[name]
    name = re.sub(r"^(odr::)+", "", name).replace("::", ".")
    if name == "Exception":
        return "Error"
    return f"{name}Error" if hasattr(pyodr, f"{name}Error") else name


def reference(text: str, target: str | None) -> str:
    # api-pages.mjs links what is in the reference
    if target or re.fullmatch(r"[A-Za-z_][\w:]*(\(\))?", text):
        return f"`{python_name(text)}`"
    return "`" + re.sub(r"\w+(::\w+)+", lambda m: python_name(m[0]), text) + "`"


def comments(compounds: list[Element]) -> dict[str, list[tuple[set[str], str]]]:
    """The documented C++ names, as Python writes them: parameters and text."""
    result = defaultdict(list)

    def add(name: str, node: Element, parameters: set[str]) -> None:
        if text := description(node, reference):
            result[name].append((parameters, text))

    for compound in compounds:
        scope = python_name(compound.findtext("compoundname"))
        scope = "" if scope == "odr" else scope
        add(scope, compound, set())
        deprecated = {
            member.get("id"): note
            for section in compound.iter("sectiondef")
            if (note := section_note(section, reference)).startswith("Deprecated")
            for member in section.iter("memberdef")
        }
        for member in compound.iter("memberdef"):
            name = ".".join(filter(None, (scope, member.findtext("name"))))
            names = {p.findtext("declname") for p in member.iter("param")}
            add(name, member, names)
            if member.get("id") in deprecated:
                result[name].append((names, deprecated[member.get("id")]))
            for value in member.iter("enumvalue"):
                add(f"{name}.{value.findtext('name')}", value, set())
    return result


# what a caller uses without naming it; every class has an `__eq__`
SPECIAL = ("__init__", "__bool__", "__iter__", "__lt__")


class Reader:
    def __init__(self, known: dict[str, list[tuple[set[str], str]]]) -> None:
        self.known = known
        self.classes: set[str] = set()

    def look_up(self, name: str, parameters: set[str]) -> str:
        # the exceptions carry a suffix that C++ leaves out
        candidates = self.known.get(name) or self.known.get(name.removesuffix("Error"))
        if not candidates:
            return ""
        return max(
            candidates, key=lambda c: len(c[0] & parameters) - len(c[0] ^ parameters)
        )[1]

    def tokens(self, node: ast.expr | None) -> list:
        if node is None:
            return []
        parts = re.split(r"([A-Za-z_][\w.]*)", ast.unparse(node))
        return [[p, p] if p in self.classes else p for p in parts if p]

    def function(self, node: ast.FunctionDef, scope: str) -> dict:
        qualified = f"{scope}.{node.name}" if scope else node.name
        constructor = node.name == "__init__"
        name = scope.split(".")[-1] if constructor else node.name
        arguments = node.args.args
        is_method = bool(arguments) and arguments[0].arg in ("self", "cls")
        defaults = [None] * (len(arguments) - len(node.args.defaults))
        params = []
        for argument, default in zip(arguments, defaults + node.args.defaults):
            if argument.arg in ("self", "cls"):
                continue
            parameter = [argument.arg]
            if argument.annotation:
                parameter += [": ", *self.tokens(argument.annotation)]
            if default is not None:
                parameter += [" = ", *self.tokens(default)]
            params.append(parameter)
        if scope and not constructor:
            section = "Methods" if is_method else "Static methods"
        else:
            section = "Constructors" if constructor else "Functions"
        text = ast.get_docstring(node) or self.look_up(
            qualified, {a.arg for a in arguments} - {"self"}
        )
        return {
            "id": f"{qualified}({ast.unparse(node.args)})",
            "name": name,
            "kind": "function",
            "section": section,
            "signature": {
                "pre": [name if constructor else f"def {name}"],
                "params": params,
                "post": [] if constructor else [" -> ", *self.tokens(node.returns)],
            },
            "doc": text,
        }

    def field(self, name: str, type_: ast.expr, scope: str, read_only: bool) -> dict:
        return {
            "id": f"{scope}.{name}",
            "name": name,
            "kind": "property",
            "section": "Properties",
            "signature": {
                "pre": [f"{name}: ", *self.tokens(type_)]
                + (["  # read-only"] if read_only else [])
            },
            "doc": self.look_up(f"{scope}.{name}", set()),
        }

    def members(self, body: list[ast.stmt], scope: str) -> list[dict]:
        result = []
        for node in body:
            if isinstance(node, ast.AnnAssign) and isinstance(node.target, ast.Name):
                if not node.target.id.startswith("__"):
                    result.append(
                        self.field(node.target.id, node.annotation, scope, False)
                    )
            elif isinstance(node, ast.FunctionDef):
                decorators = {ast.unparse(d) for d in node.decorator_list}
                if any(d.endswith(".setter") for d in decorators):
                    result = [
                        (
                            self.field(
                                node.name, node.args.args[1].annotation, scope, False
                            )
                            if item["name"] == node.name
                            else item
                        )
                        for item in result
                    ]
                elif "property" in decorators:
                    result.append(self.field(node.name, node.returns, scope, True))
                elif not node.name.startswith("__") or node.name in SPECIAL:
                    result.append(self.function(node, scope))
            elif isinstance(node, ast.ClassDef):
                qualified = f"{scope}.{node.name}" if scope else node.name
                result.append({**self.type(node, qualified), "section": "Types"})
        return result

    def type(self, node: ast.ClassDef, name: str) -> dict:
        native = operator.attrgetter(name)(pyodr._core)
        text = ast.get_docstring(node) or ""
        item = {
            "id": name,
            "name": node.name,
            "kind": "class",
            "signature": {"pre": [f"class {node.name}"]},
            "bases": [[ast.unparse(base), ast.unparse(base)] for base in node.bases],
        }
        if hasattr(native, "__members__"):
            # pybind11 appends the list of members to the docstring
            text = text.split("Members:")[0].strip()
            item["kind"] = "enum"
            item["values"] = [
                {
                    "id": f"{name}.{value}",
                    "name": value,
                    "doc": self.look_up(f"{name}.{value}", set()),
                }
                for value in native.__members__
            ]
        else:
            item["members"] = self.members(node.body, name)
        return {**item, "doc": text or self.look_up(name, set())}


def main() -> None:
    with tempfile.TemporaryDirectory() as temporary:
        (Path(temporary) / "doxygen").mkdir()
        reader = Reader(comments(run(Path(temporary) / "doxygen")))
        modules = {
            file.stem: ast.parse(valid(file.read_text()))
            for file in sorted(stub(Path(temporary)).glob("*.pyi"))
        }

    core = modules.pop("__init__")
    for node in core.body:
        if isinstance(node, ast.ClassDef):
            reader.classes.add(node.name)
            reader.classes |= {
                f"{node.name}.{inner.name}"
                for inner in node.body
                if isinstance(inner, ast.ClassDef)
            }

    pages = []
    functions = []
    errors = []
    for item in reader.members(core.body, ""):
        if item["kind"] == "function":
            functions.append(item)
        elif item["kind"] == "property":
            functions.append({**item, "section": "Constants"})
        else:
            native = getattr(pyodr._core, item["name"])
            if issubclass(native, BaseException):
                errors.append({**item, "section": "Exceptions"})
            else:
                del item["section"]
                pages.append({"items": [item]})
    pages.append({"title": "pyodr", "file": "odr.hpp", "items": functions})
    pages.append({"title": "Exceptions", "file": "exceptions.hpp", "items": errors})
    for name, tree in modules.items():
        items = []
        for node in tree.body:
            if isinstance(node, ast.FunctionDef):
                item = reader.function(node, name)
                items.append({**item, "section": "Functions"})
        pages.append({"title": f"pyodr.{name}", "file": f"{name}.hpp", "items": items})

    (SITE / ".api").mkdir(exist_ok=True)
    (SITE / ".api/python.json").write_text(json.dumps({"pages": pages}, indent=1))


if __name__ == "__main__":
    main()
