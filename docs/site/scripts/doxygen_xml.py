"""The C++ headers as doxygen reads them, for the C++ and the Python reference."""

from __future__ import annotations

import re
import subprocess
from collections.abc import Callable
from pathlib import Path
from xml.etree import ElementTree

SITE = Path(__file__).resolve().parent.parent

Element = ElementTree.Element
# the markdown of a reference: its text, its doxygen id, and whether it is code
Reference = Callable[[str, "str | None"], str]


def run(directory: Path) -> list[Element]:
    """Every compound of the public headers."""
    config = (SITE / "doxygen/Doxyfile").read_text()
    subprocess.run(
        ["doxygen", "-"],
        input=f"{config}\nOUTPUT_DIRECTORY = {directory}\n",
        text=True,
        check=True,
        cwd=SITE,
    )
    return [
        ElementTree.parse(file).getroot().find("compounddef")
        for file in sorted((directory / "xml").glob("*.xml"))
        if file.name.startswith(("class", "struct", "namespace"))
    ]


def text_of(node: Element | None) -> str:
    return "" if node is None else "".join(node.itertext())


def escape(text: str) -> str:
    return re.sub(r"([\\`*_\[\]<>])", r"\\\1", text)


def markdown(node: Element, reference: Reference) -> str:
    parts = [escape(node.text or "")]
    for child in node:
        if child.tag == "ref":
            parts.append(reference(text_of(child), child.get("refid")))
        elif child.tag == "computeroutput":
            ref = child.find("ref")
            whole = ref is not None and text_of(ref) == text_of(child)
            # doxygen keeps the comment marker of a code span that wraps
            code = re.sub(r"\s+/\s+", " ", text_of(child))
            parts.append(reference(code, ref.get("refid") if whole else None))
        elif child.tag == "para":
            parts.append(markdown(child, reference) + "\n\n")
        elif child.tag in ("itemizedlist", "orderedlist"):
            parts.append("\n\n")
            for item in child:
                parts.append("- " + " ".join(markdown(item, reference).split()) + "\n")
            parts.append("\n")
        elif child.tag == "parameterlist":
            parts.append("\n\n")
            for item in child:
                names = ", ".join(
                    (
                        reference(text_of(name), ref.get("refid"))
                        if (ref := name.find("ref")) is not None
                        else reference(text_of(name), None)
                    )
                    for name in item.iter("parametername")
                )
                text = markdown(item.find("parameterdescription"), reference)
                verb = "Throws " if child.get("kind") == "exception" else ""
                parts.append(f"- {verb}{names}: {' '.join(text.split())}\n")
            parts.append("\n")
        elif child.tag == "simplesect":
            title = {"return": "Returns ", "note": "Note: "}.get(child.get("kind"), "")
            parts.append(f"\n\n{title}{markdown(child, reference).strip()}\n\n")
        elif child.tag == "programlisting":
            for space in child.iter("sp"):
                space.text = " "
            lines = [text_of(line) for line in child]
            language = child.get("filename", ".cpp").removeprefix(".")
            parts.append(f"\n\n```{language}\n" + "\n".join(lines) + "\n```\n\n")
        else:
            parts.append(markdown(child, reference))
        parts.append(escape(child.tail or ""))
    return "".join(parts)


def description(node: Element, reference: Reference) -> str:
    text = "".join(
        markdown(node.find(tag), reference) + "\n\n"
        for tag in ("briefdescription", "detaileddescription")
        if node.find(tag) is not None
    )
    return re.sub(r"\n{3,}", "\n\n", re.sub(r"[ \t]+\n", "\n", text)).strip()


def section_note(section: Element, reference: Reference) -> str:
    """What a `@name` group says of all of its members."""
    if section.find("description") is None:
        return ""
    return markdown(section.find("description"), reference).strip()
