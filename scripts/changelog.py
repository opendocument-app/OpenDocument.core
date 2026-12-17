#!/usr/bin/env python3
# Assemble the changelog.d fragments, and cut them into CHANGELOG.md.
#
#     scripts/changelog.py   print what the next section says
#
# The release run cuts them, through `scripts/release.py cut`.

import argparse
import datetime
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FRAGMENTS = ROOT / "changelog.d"
CHANGELOG = ROOT / "CHANGELOG.md"

HEADING = "## v{version} - {date}"

# groups named here come first, in this order; any other group follows in the
# order the fragments name it
GROUP_ORDER = ()

GROUP = re.compile(r"^### +(.+?)\s*$")


def fragments():
    return sorted(path for path in FRAGMENTS.glob("*.md") if path.name != "README.md")


def join(chunks):
    """List items one per line, anything else a paragraph of its own."""
    text = ""
    for chunk in chunks:
        if text:
            text += "\n" if chunk.startswith(("- ", "* ")) else "\n\n"
        text += chunk
    return text


def chunks(path):
    """Each run of lines in a fragment, with the `###` group it sits under."""
    group, lines = None, []
    for line in path.read_text(encoding="utf-8").splitlines():
        if line.startswith("## "):
            raise ValueError(f"{path.name} has a '##' heading, which would end the section")
        named = GROUP.match(line)
        if named:
            yield group, "\n".join(lines).strip("\n")
            group, lines = named.group(1), []
        else:
            lines.append(line)
    yield group, "\n".join(lines).strip("\n")


def assemble(paths):
    """The section the fragments make, with their `###` groups merged by name."""
    groups = {None: []}
    for path in paths:
        for group, chunk in chunks(path):
            if chunk:
                groups.setdefault(group, []).append(chunk)

    order = [None] + [g for g in GROUP_ORDER if g in groups]
    order += [g for g in groups if g not in order]
    blocks = []
    for group in order:
        if not groups.get(group):
            continue
        body = join(groups[group])
        blocks.append(body if group is None else f"### {group}\n\n{body}")
    return "\n\n".join(blocks)


def unreleased():
    """What the next section says. Raises ValueError if no fragment says anything."""
    body = assemble(fragments())
    if not body:
        raise ValueError(
            "changelog.d has no entries. Write what a consumer would notice there - "
            "a release with nothing worth telling them should say so, not nothing."
        )
    return body


def cut(version, date=None, changelog=CHANGELOG):
    """Write the fragments into the changelog under `version`, and delete them."""
    version = version.strip().removeprefix("v")
    text = changelog.read_text(encoding="utf-8")
    date = date or datetime.date.today().isoformat()
    heading = HEADING.format(version=version, date=date)
    if re.search(rf"^## +\[?v?{re.escape(version)}\]?(\s|$)", text, re.MULTILINE):
        raise ValueError(f"CHANGELOG.md already has a section for {version}. Edit it there.")

    body = unreleased()
    first = re.search(r"^## ", text, re.MULTILINE)
    at = first.start() if first else len(text)
    changelog.write_text(f"{text[:at]}{heading}\n\n{body}\n\n{text[at:]}", encoding="utf-8")
    for path in fragments():
        path.unlink()
    print(f"cut {heading}")


def main(argv=None):
    argparse.ArgumentParser(description="Print what the changelog.d fragments say.").parse_args(argv)
    try:
        print(unreleased())
    except ValueError as reason:
        print(reason, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
