#!/usr/bin/env python3
"""Small stdin/stdout filter for shell configuration edits.

Used by scripts/setup-chromebook.sh so shell rc edits are deterministic,
idempotent, and preserve unrelated lines. Modes:

  install    remove any managed block, remove the legacy Chromebook pio
             workaround (a pio shell function/alias that references
             ev-chromebook.ini), then append one managed PATH block
  migrate    remove only the legacy Chromebook pio workaround
  uninstall  remove the managed PATH block only
"""

import re
import sys

START_MARKER = "# >>> scioly-ev Chromebook compatibility >>>"
END_MARKER = "# <<< scioly-ev Chromebook compatibility <<<"

MANAGED_BLOCK = "\n".join(
    [
        START_MARKER,
        "# Managed by scripts/setup-chromebook.sh. Do not edit this block by hand.",
        'case ":$PATH:" in',
        '  *":$HOME/.local/bin:"*) ;;',
        '  *) export PATH="$HOME/.local/bin:$PATH" ;;',
        "esac",
        END_MARKER,
    ]
) + "\n"

FUNC_START_RE = re.compile(
    r"^\s*(?:function\s+pio(?:\s*\(\s*\))?|pio\s*\(\s*\))\s*(?:\{)?"
)
LEGACY_REFERENCE = "ev-chromebook.ini"


def strip_managed_block(text):
    lines = text.splitlines(keepends=True)
    output = []
    inside = False
    removed = False
    for line in lines:
        bare = line.rstrip("\r\n")
        if bare == START_MARKER:
            inside = True
            removed = True
            # Drop the blank separator line our installer added before the block.
            if output and output[-1].strip() == "":
                output.pop()
            continue
        if bare == END_MARKER:
            inside = False
            continue
        if not inside:
            output.append(line)
    return "".join(output), removed


def _brace_delta(line, state):
    """Count { and } outside shell quotes/comments for one line."""
    delta = 0
    index = 0
    length = len(line)
    while index < length:
        char = line[index]
        if state["comment"]:
            break
        if state["single"]:
            if char == "'":
                state["single"] = False
            index += 1
            continue
        if state["double"]:
            if char == "\\" and index + 1 < length:
                index += 2
                continue
            if char == '"':
                state["double"] = False
            index += 1
            continue
        if char == "\\" and index + 1 < length:
            index += 2
            continue
        if char == "#" and (index == 0 or line[index - 1].isspace()):
            break
        if char == "'":
            state["single"] = True
        elif char == '"':
            state["double"] = True
        elif char == "{":
            delta += 1
        elif char == "}":
            delta -= 1
        index += 1
    return delta


def remove_legacy_workaround(text):
    lines = text.splitlines(keepends=True)
    output = []
    removed = 0
    index = 0
    total = len(lines)
    while index < total:
        line = lines[index]
        if FUNC_START_RE.match(line):
            block = []
            depth = 0
            seen_brace = False
            state = {"comment": False, "single": False, "double": False}
            scan = index
            while scan < total:
                current = lines[scan]
                block.append(current)
                delta = _brace_delta(current, state)
                if "{" in current:
                    seen_brace = True
                depth += delta
                scan += 1
                if seen_brace and depth <= 0:
                    break
                if not seen_brace and scan - index > 3:
                    break
            block_text = "".join(block)
            if LEGACY_REFERENCE in block_text:
                removed += 1
                index = scan
                continue
            output.extend(block)
            index = scan
            continue

        stripped = line.lstrip()
        if (
            stripped.startswith("alias ")
            and "pio" in stripped
            and LEGACY_REFERENCE in stripped
        ):
            removed += 1
            index += 1
            continue

        output.append(line)
        index += 1
    return "".join(output), removed


def _separator(text):
    if not text:
        return ""
    if text.endswith("\n\n"):
        return text
    if text.endswith("\n"):
        return text + "\n"
    return text + "\n\n"


def install_block(text):
    text, _legacy = remove_legacy_workaround(text)
    text, _removed = strip_managed_block(text)
    return _separator(text) + MANAGED_BLOCK


def migrate(text):
    return remove_legacy_workaround(text)[0]


def uninstall_block(text):
    return strip_managed_block(text)[0]


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if len(argv) != 1 or argv[0] not in ("install", "migrate", "uninstall"):
        print(
            "usage: ev_shell_config.py install|migrate|uninstall < input > output",
            file=sys.stderr,
        )
        return 2
    mode = argv[0]
    data = sys.stdin.read()
    if mode == "install":
        result = install_block(data)
    elif mode == "migrate":
        result = migrate(data)
    else:
        result = uninstall_block(data)
    sys.stdout.write(result)
    return 0


if __name__ == "__main__":
    sys.exit(main())
