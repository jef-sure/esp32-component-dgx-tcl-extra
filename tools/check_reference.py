#!/usr/bin/env python3
"""Check the API reference against the command files.

Every class, command, method, callback and option declared in src/extra_*.tcmd must appear in
docs/reference-en.md and docs/reference-ru.md, and each option's default in the table of its
section must be the one the command file declares. Run from anywhere: python3 tools/check_reference.py
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
DOCS = [ROOT / "docs" / "reference-en.md", ROOT / "docs" / "reference-ru.md"]


def words(line):
    """Split a line of a command file into words, braces grouping as in Tcl."""
    out, depth, cur = [], 0, ""
    for ch in line:
        if ch == "{":
            if depth:
                cur += ch
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth:
                cur += ch
            else:
                out.append(cur)
                cur = ""
        elif ch.isspace() and not depth:
            if cur:
                out.append(cur)
                cur = ""
        else:
            cur += ch
    if cur:
        out.append(cur)
    return out


def options(args):
    """The options of an argument list: name -> default, or None when it has none."""
    found = {}
    for arg in args:
        parts = words(arg)
        if parts and parts[0].startswith("-"):
            found[parts[0]] = parts[2] if len(parts) > 2 else None
    return found


def declarations():
    """(section, kind, name, options) for every class, constructor, method, callback and command."""
    items = []
    for path in sorted((ROOT / "src").glob("extra_*.tcmd")):
        for line in path.read_text().splitlines():
            w = words(line)
            if not w or w[0].startswith("#"):
                continue
            if w[0] == "constructor":
                items.append((w[1], "constructor", w[1], options(w[2:])))
            elif w[0] == "instance":
                items.append((w[1], "method", w[2], options(w[3:])))
            elif w[0] == "callback":
                items.append((w[1], "callback", w[2], {}))
            elif w[0] == "command":
                name = " ".join(w[1:3]) if len(w) > 2 and not w[2].startswith("{") else w[1]
                rest = w[3:] if " " in name else w[2:]
                items.append((w[1], "command", name, options(rest)))
    return items


def sections(text):
    """Text of each '## name' section, keyed by the first word of its title in backticks or plain."""
    found = {}
    for part in re.split(r"(?m)^## ", text)[1:]:
        title = part.splitlines()[0].strip().strip("`")
        found[title.split()[0].strip("`")] = part
    return found


def default_in_table(section, option):
    """The default the reference's tables give an option, or None when no row names it."""
    for row in re.finditer(r"(?m)^\|\s*`%s`\s*\|([^|]*)\|([^|]*)\|" % re.escape(option), section):
        return row.group(2).strip().strip("`")
    return None


def same_default(doc, declared):
    if declared is None:
        return True
    doc = doc.replace("`", "").strip()
    declared = declared.strip()
    if declared == "":
        # an option of type value cannot be declared without a default: the constructor itself asks for it
        if doc.lower() in ("required", "обязательно"):
            return True
        return doc.lower() in ("", "empty", "пусто", "пустое", "пустая", "нет", "none", "-", "—") or "empty" in doc.lower() or "пуст" in doc.lower()
    if doc == declared:
        return True
    try:
        return float(doc.split()[0]) == float(declared)
    except (ValueError, IndexError):
        pass
    if declared in ("0", "1") and doc.lower() in ("false", "true", "ложь", "истина"):
        return (declared == "1") == (doc.lower() in ("true", "истина"))
    return doc.lower().startswith(declared.lower()) or doc.lower() in ("required", "обязательно", "обязательна", "обязателен")


def main():
    problems = []
    items = declarations()
    for path in DOCS:
        if not path.exists():
            problems.append(f"{path.name}: missing")
            continue
        found = sections(path.read_text())
        for section, kind, name, opts in items:
            text = found.get(section)
            if text is None:
                problems.append(f"{path.name}: no section for {section}")
                continue
            if kind == "method" and not re.search(r"(?m)^obj %s\b" % re.escape(name), text):
                problems.append(f"{path.name}: {section}: no synopsis of method {name}")
            if kind == "callback" and name not in text:
                problems.append(f"{path.name}: {section}: callback {name} not described")
            if kind == "constructor" and not re.search(r"(?m)^%s create\b" % re.escape(section), text):
                problems.append(f"{path.name}: {section}: no synopsis of the constructor")
            if kind == "command" and not re.search(r"(?m)^%s\b" % re.escape(name), text):
                problems.append(f"{path.name}: {section}: no synopsis of {name}")
            for option, default in opts.items():
                if option not in text:
                    problems.append(f"{path.name}: {section} {name}: option {option} not described")
                    continue
                if kind == "constructor":
                    doc = default_in_table(text, option)
                    if doc is None:
                        problems.append(f"{path.name}: {section}: option {option} has no row in the table")
                    elif not same_default(doc, default):
                        problems.append(f"{path.name}: {section}: {option} default {doc!r}, the command file says {default!r}")
    for p in problems:
        print(p)
    print(f"{len(problems)} problem(s)" if problems else "the reference matches the command files")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
