"""Writes the C++ API to .api/cpp.json. Needs doxygen on the PATH."""

from __future__ import annotations

import json
import re
import tempfile
from collections import defaultdict
from pathlib import Path

from doxygen_xml import SITE, Element, description, run, section_note, text_of

SECTIONS = {
    "public-type": "Types",
    "public-static-func": "Static functions",
    "public-func": "Functions",
    "public-static-attrib": "Constants",
    "public-attrib": "Fields",
}


def reference(text: str, target: str | None) -> str:
    return f"[`{text}`](ref:{target})" if target else f"`{text}`"


def tidy(text: str) -> str:
    """The spaces of clang-format instead of those of doxygen."""
    text = re.sub(r"([<(])\s+", r"\1", text)
    return re.sub(r"\s+>", ">", re.sub(r"\s+", " ", text))


def tokens(node: Element | None) -> list:
    """The text of a type, with what it links."""
    if node is None:
        return []
    result = [tidy(node.text or "")]
    for child in node:
        result.append([text_of(child), child.get("refid")])
        result.append(tidy(child.tail or ""))
    return [token for token in result if token]


def declared(type_: list, name: str) -> list:
    glued = type_ and isinstance(type_[-1], str) and type_[-1].endswith(("&", "*"))
    return [*type_, name if glued or not type_ or not name else f" {name}"]


def parameter(node: Element) -> list:
    result = declared(tokens(node.find("type")), node.findtext("declname") or "")
    if node.find("defval") is not None:
        result += [" = ", *tokens(node.find("defval"))]
    return result


def template(node: Element) -> list:
    if node.find("templateparamlist") is None:
        return []
    arguments = []
    for param in node.find("templateparamlist"):
        text = tidy(text_of(param.find("type")))
        if param.find("declname") is not None:
            text += f" {param.findtext('declname')}"
        if param.find("defval") is not None:
            text += f" = {tidy(text_of(param.find('defval')))}"
        arguments.append(text)
    return [f"template <{', '.join(arguments)}> "]


def signature(node: Element) -> dict:
    kind = node.get("kind")
    name = node.findtext("name")
    type_ = tokens(node.find("type"))
    if kind == "typedef":
        return {"pre": [f"using {name} = ", *type_]}
    if kind == "variable":
        pre = ["static "] if node.get("static") == "yes" else []
        value = tidy(text_of(node.find("initializer")))
        return {
            "pre": pre
            + declared(type_, name)
            + ([value if value[0] == "{" else f" {value}"] if value else [])
        }
    pre = template(node)
    for word in ("static", "explicit"):
        if node.get(word) == "yes":
            pre.append(f"{word} ")
    if node.get("virt") != "non-virtual":
        pre.append("virtual ")
    suffix = node.findtext("argsstring").rpartition(")")[2]
    return {
        "pre": pre + declared(type_, name),
        "params": [parameter(p) for p in node.findall("param")],
        "post": [re.sub(r"\s*=\s*", " = ", suffix)] if suffix else [],
    }


def is_public(item: dict) -> bool:
    """Whether a caller can use it: not if it takes or gives an internal type."""
    return "internal::" not in json.dumps(item["signature"])


def member(node: Element) -> dict:
    return {
        "id": node.get("id"),
        "name": node.findtext("name"),
        "kind": node.get("kind"),
        "signature": signature(node),
        "doc": description(node, reference),
    }


def enum(node: Element, name: str) -> dict:
    return {
        "id": node.get("id"),
        "name": name,
        "kind": "enum",
        "signature": {"pre": [f"enum class {name.split('::')[-1]}"]},
        "doc": description(node, reference),
        "values": [
            {
                "id": value.get("id"),
                "name": value.findtext("name"),
                "doc": description(value, reference),
            }
            for value in node.findall("enumvalue")
        ],
    }


def with_deprecation(item: dict, section: Element) -> dict:
    """The sections say it once for all of their members."""
    note = section_note(section, reference)
    if note.startswith("Deprecated"):
        item["doc"] = "\n\n".join(filter(None, (item["doc"], note)))
    return item


def compound(node: Element) -> dict:
    name = node.findtext("compoundname").removeprefix("odr::")
    short = name.split("::")[-1]
    bases = [
        base
        for base in node.findall("basecompoundref")
        if base.get("prot") != "private"
    ]
    base_names = {text_of(base).split("<")[0].strip().split("::")[-1] for base in bases}
    members = []
    notes = {}
    for section in node.findall("sectiondef"):
        kind = section.get("kind")
        if kind not in SECTIONS and kind not in ("user-defined", "friend"):
            continue
        if text := section_note(section, reference):
            notes[section.findtext("header")] = text
        for entry in section.findall("memberdef"):
            # a friend function is public wherever it stands, a friend class is none
            if entry.get("kind") == "friend":
                if not (entry.findtext("argsstring") or "").startswith("("):
                    continue
            elif entry.get("prot") != "public":
                continue
            # an inherited constructor
            if entry.findtext("name") in base_names:
                continue
            if entry.get("kind") == "enum":
                item = enum(entry, entry.findtext("name"))
            else:
                item = member(entry)
            if not is_public(item):
                continue
            if item["name"] == short:
                item["section"] = "Constructors"
            elif kind == "friend":
                item["section"] = "Functions"
            elif kind == "user-defined":
                item["section"] = section.findtext("header")
            else:
                item["section"] = SECTIONS[kind]
            members.append(with_deprecation(item, section))
    final = " final" if node.get("final") == "yes" else ""
    return {
        "id": node.get("id"),
        "name": name,
        "kind": node.get("kind"),
        "signature": {"pre": [*template(node), f"{node.get('kind')} {short}{final}"]},
        "doc": description(node, reference),
        "bases": [[tidy(text_of(base)), base.get("refid")] for base in bases],
        "notes": notes,
        "members": members,
    }


def header(node: Element) -> str:
    return Path(node.find("location").get("file")).name


def main() -> None:
    with tempfile.TemporaryDirectory() as directory:
        compounds = run(Path(directory))

    pages = []
    free = defaultdict(list)
    for node in compounds:
        name = node.findtext("compoundname")
        if not name.startswith("odr") or "internal" in name:
            continue
        if node.get("kind") != "namespace":
            item = compound(node)
            # many, and each is little more than its name; nobody constructs one
            if header(node) == "exceptions.hpp":
                item["members"] = [
                    m for m in item["members"] if m["section"] != "Constructors"
                ]
                free["exceptions.hpp"].append({**item, "section": "Exceptions"})
            elif item["members"] or item["doc"]:
                pages.append({"file": header(node), "items": [item]})
            continue
        scope = name.removeprefix("odr").removeprefix("::")
        for entry in node.iter("memberdef"):
            if entry.get("kind") == "enum":
                item = enum(
                    entry, "::".join(filter(None, [scope, entry.findtext("name")]))
                )
                pages.append({"file": header(entry), "items": [item]})
                continue
            item = member(entry)
            if scope:
                item["name"] = f"{scope}::{item['name']}"
            item["section"] = {"typedef": "Types", "variable": "Constants"}.get(
                item["kind"], "Functions"
            )
            if is_public(item):
                free[header(entry)].append(item)
    for file, items in free.items():
        pages.append({"file": file, "title": f"odr/{file}", "items": items})

    (SITE / ".api").mkdir(exist_ok=True)
    (SITE / ".api/cpp.json").write_text(json.dumps({"pages": pages}, indent=1))


if __name__ == "__main__":
    main()
