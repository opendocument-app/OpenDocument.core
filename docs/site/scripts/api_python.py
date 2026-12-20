"""Writes the Python reference to public/python.

Needs an importable pyodr, what requirements.txt lists, and doxygen. The
signatures come from the extension module. What the bindings leave without a
docstring gets the comment of its C++ namesake.
"""

from __future__ import annotations

import ast
import operator
import os
import re
import subprocess
import sys
import tempfile
from collections import defaultdict
from pathlib import Path
from xml.etree import ElementTree

import pdoc
import pdoc.render
import pyodr

SITE = Path(__file__).resolve().parent.parent
OUTPUT = SITE / "public/python"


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
        value = {"Logger": "Logger.null()", "Element": "..."}.get(name, f"{name}()")
        return f"_Default('{value}')"

    text = re.sub(r"<pyodr\._core\.([\w.]+) object at 0x[0-9a-f]+>", default, text)
    return re.sub(r"\bodr::([\w:]+)", lambda m: python_name(m[1]), text)


def doxygen(directory: Path) -> Path:
    config = (SITE / "doxygen/Doxyfile").read_text() + f"""
OUTPUT_DIRECTORY = {directory}
GENERATE_HTML = NO
GENERATE_XML = YES
XML_PROGRAMLISTING = NO
"""
    subprocess.run(
        ["doxygen", "-"],
        input=config,
        text=True,
        check=True,
        cwd=SITE,
        env={"ODR_DOCS_VERSION": "", **os.environ},
    )
    return directory / "xml"


# what the generated module needs: `_Default` prints as the value it stands for
PRELUDE = """
import enum

class _Default:
    def __init__(self, text):
        self.text = text

    def __repr__(self):
        return self.text
"""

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


def markdown(node: ElementTree.Element) -> str:
    """The text of a doxygen description."""
    parts = [node.text or ""]
    for child in node:
        if child.tag == "ref":
            parts.append(f"`{python_name(''.join(child.itertext()))}`")
        elif child.tag == "computeroutput":
            code = "".join(child.itertext())
            if re.fullmatch(r"[A-Za-z_][\w:]*(\(\))?", code):
                code = python_name(code)
            else:
                code = re.sub(r"\w+(::\w+)+", lambda m: python_name(m[0]), code)
            parts.append(f"`{code}`")
        elif child.tag == "para":
            parts.append(markdown(child) + "\n\n")
        elif child.tag == "itemizedlist":
            parts.append("\n\n")
            for item in child:
                parts.append("- " + " ".join(markdown(item).split()) + "\n")
            parts.append("\n")
        elif child.tag == "parameterlist":
            parts.append("\n\n")
            for item in child:
                names = ", ".join(
                    f"`{python_name(''.join(name.itertext()))}`"
                    for name in item.iter("parametername")
                )
                text = " ".join(markdown(item.find("parameterdescription")).split())
                verb = "Raises " if child.get("kind") == "exception" else ""
                parts.append(f"- {verb}{names}: {text}\n")
            parts.append("\n")
        elif child.tag == "simplesect":
            title = {"return": "Returns ", "note": "Note: "}.get(child.get("kind"), "")
            parts.append("\n\n" + title + markdown(child).strip() + "\n\n")
        elif child.tag == "programlisting":
            lines = ["".join(line.itertext()) for line in child]
            parts.append("\n\n```cpp\n" + "\n".join(lines) + "\n```\n\n")
        else:
            parts.append(markdown(child))
        parts.append(child.tail or "")
    return "".join(parts)


def description(node: ElementTree.Element) -> str:
    text = "".join(
        markdown(node.find(tag)) + "\n\n"
        for tag in ("briefdescription", "detaileddescription")
        if node.find(tag) is not None
    )
    return re.sub(r"\n{3,}", "\n\n", re.sub(r"[ \t]+\n", "\n", text)).strip()


def comments(xml: Path) -> dict[str, list[tuple[set[str], str]]]:
    """The documented C++ names, as Python writes them: parameters and text."""
    result = defaultdict(list)
    for file in sorted(xml.glob("*.xml")):
        if not file.name.startswith(("class", "struct", "namespace")):
            continue
        compound = ElementTree.parse(file).getroot().find("compounddef")
        scope = python_name(compound.findtext("compoundname"))
        scope = "" if scope == "odr" else scope
        if text := description(compound):
            result[scope].append((set(), text))
        for member in compound.iter("memberdef"):
            name = ".".join(filter(None, (scope, member.findtext("name"))))
            if text := description(member):
                names = {p.findtext("declname") for p in member.iter("param")}
                result[name].append((names, text))
            for value in member.iter("enumvalue"):
                if text := description(value):
                    result[f"{name}.{value.findtext('name')}"].append((set(), text))
    return result


class Documenter:
    def __init__(self, known: dict[str, list[tuple[set[str], str]]]) -> None:
        self.known = known
        self.total = 0
        self.documented = 0

    def look_up(self, name: str, parameters: set[str]) -> str | None:
        # the exceptions carry a suffix that C++ leaves out
        candidates = self.known.get(name) or self.known.get(name.removesuffix("Error"))
        if not candidates:
            return None
        return max(
            candidates, key=lambda c: len(c[0] & parameters) - len(c[0] ^ parameters)
        )[1]

    def body(self, body: list[ast.stmt], scope: str) -> list[ast.stmt]:
        result = []
        overloads = defaultdict(list)
        for node in body:
            if isinstance(node, ast.FunctionDef) and any(
                ast.unparse(d) == "typing.overload" for d in node.decorator_list
            ):
                overloads[node.name].append(node)
        for node in body:
            name = getattr(node, "name", None)
            if name in overloads:
                group = overloads[name]
                if node is group[0]:
                    result.append(self.overloaded(group, scope))
                continue
            if isinstance(node, ast.AnnAssign) and isinstance(node.target, ast.Name):
                name = node.target.id
            if name is None:
                result.append(node)
                continue
            if name.startswith("__") and name not in ("__init__", "__all__"):
                continue

            qualified = f"{scope}.{name}" if scope else name
            parameters = set()
            if isinstance(node, ast.FunctionDef):
                parameters = {a.arg for a in node.args.args} - {"self"}

            if isinstance(node, ast.AnnAssign):
                result.append(node)
                text = self.look_up(qualified, parameters)
                self.count(text)
                if text:
                    result.append(ast.Expr(ast.Constant(text)))
                continue

            text = ast.get_docstring(node)
            if isinstance(node, ast.ClassDef):
                native = operator.attrgetter(qualified)(pyodr._core)
                if hasattr(native, "__members__"):
                    # pybind11 appends the list of members to the docstring
                    text = (text or "").split("Members:")[0].strip()
                    result.append(self.enum(native, qualified, text))
                    continue
            text = text or self.look_up(qualified, parameters)
            if name != "__init__":
                self.count(text)
            if ast.get_docstring(node) is not None:
                node.body = node.body[1:]
            if isinstance(node, ast.ClassDef):
                node.body = self.body(node.body, qualified)
            # an empty one, or pdoc shows that of a base class, as of RuntimeError
            if text or isinstance(node, ast.ClassDef):
                node.body.insert(0, ast.Expr(ast.Constant(text or "")))
            if not node.body:
                node.body = [ast.Pass()]
            result.append(node)
        return result

    def overloaded(self, group: list[ast.FunctionDef], scope: str) -> ast.FunctionDef:
        """One function for all overloads, since pdoc does not list them."""
        name = group[0].name
        qualified = f"{scope}.{name}" if scope else name
        shown = scope.split(".")[-1] if name == "__init__" else name
        parts = []
        documented = None
        for node in group:
            arguments = [a for a in node.args.args if a.arg != "self"]
            defaults = [None] * len(arguments) + list(node.args.defaults)
            lines = []
            for argument, default in zip(arguments, defaults[-len(arguments) :]):
                line = f"    {argument.arg}"
                if argument.annotation:
                    line += f": {ast.unparse(argument.annotation)}"
                if default is not None:
                    line += f" = {ast.unparse(default)}"
                lines.append(re.sub(r"_Default\('([^']*)'\)", r"\1", line) + ",\n")
            signature = f"{shown}(" + ("\n" + "".join(lines) if lines else "") + ")"
            if node.returns and name != "__init__":
                signature += f" -> {ast.unparse(node.returns)}"
            parts.append(f"```python\n{signature}\n```")
            text = ast.get_docstring(node) or self.look_up(
                qualified, {a.arg for a in arguments}
            )
            if text:
                documented = text
                parts.append(text)
        if name != "__init__":
            self.count(documented)

        is_method = any(a.arg == "self" for a in group[0].args.args)
        receiver = "self, " if is_method else ""
        function = ast.parse(f"def {name}({receiver}*args, **kwargs): ...").body[0]
        function.decorator_list = [
            d for d in group[0].decorator_list if ast.unparse(d) != "typing.overload"
        ]
        function.body = [ast.Expr(ast.Constant("\n\n".join(parts)))]
        return function

    def enum(self, native: type, name: str, text: str) -> ast.ClassDef:
        """The pybind11 enum as one of the standard library."""
        body = []
        text = text or self.look_up(name, set())
        self.count(text)
        if text:
            body.append(ast.Expr(ast.Constant(text)))
        for member, value in native.__members__.items():
            body += ast.parse(f"{member} = {int(value)}").body
            text = self.look_up(f"{name}.{member}", set())
            self.count(text)
            if text:
                body.append(ast.Expr(ast.Constant(text)))
        return ast.ClassDef(
            name=native.__name__,
            bases=[ast.Attribute(ast.Name("enum"), "Enum")],
            keywords=[],
            body=body,
            decorator_list=[],
            type_params=[],
        )

    def count(self, text: str | None) -> None:
        self.total += 1
        self.documented += text is not None


def write_package(source: Path, directory: Path, documenter: Documenter) -> None:
    """Writes the stub as a module of its own, so pdoc needs nothing native."""
    package = directory / "pyodr"
    package.mkdir()
    for file in source.glob("*.pyi"):
        name = file.stem
        scope = "" if name == "__init__" else name
        text = valid(file.read_text())
        text = re.sub(r"\bpyodr\._core\.", "" if not scope else "pyodr.", text)
        if scope:
            text = re.sub(r"^import pyodr\._core$", "import pyodr", text, flags=re.M)
        tree = ast.parse(text)
        if ast.get_docstring(tree) is not None:
            tree.body = tree.body[1:]
        tree.body = documenter.body(tree.body, scope)
        doc = pyodr.__doc__ if not scope else getattr(pyodr, scope).__doc__
        tree.body[1:1] = ast.parse(PRELUDE).body
        tree.body.insert(0, ast.Expr(ast.Constant(doc)))
        (package / f"{name}.py").write_text(
            ast.unparse(ast.fix_missing_locations(tree))
        )


def main() -> None:
    with tempfile.TemporaryDirectory() as temporary:
        directory = Path(temporary)
        for name in ("stub", "doxygen", "package"):
            (directory / name).mkdir()

        documenter = Documenter(comments(doxygen(directory / "doxygen")))
        write_package(stub(directory / "stub"), directory / "package", documenter)
        print(f"{documenter.documented} of {documenter.total} names are documented")

        for name in [n for n in sys.modules if n.split(".")[0] == "pyodr"]:
            del sys.modules[name]
        sys.path.insert(0, str(directory / "package"))
        pdoc.render.configure(
            docformat="google",
            show_source=False,
            logo="/favicon.svg",
            logo_link="/",
            footer_text=f"pyodr {os.environ.get('ODR_DOCS_VERSION', '')}".strip(),
        )
        pdoc.pdoc("pyodr", output_directory=OUTPUT)


if __name__ == "__main__":
    main()
