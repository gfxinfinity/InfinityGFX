#!/usr/bin/env python3
"""Validate GLSL shaders for GLES compatibility, precision qualifiers, and syntax."""

from __future__ import annotations

import argparse
import re
import shutil
import subprocess
import sys
from pathlib import Path

SHADER_EXTENSIONS = {".glsl", ".vert", ".frag", ".vs", ".fs"}
FRAGMENT_EXTENSIONS = {".frag", ".fs"}
VALID_VERSIONS = {"100", "300 es", "310 es", "320 es"}
SNIPPET_RE = re.compile(r"(?://\s*@snippet\b|/\*\s*@snippet\b)")
PRECISION_RE = re.compile(r"\bprecision\s+(?:lowp|mediump|highp)\s+float\s*;")
VERSION_LINE_RE = re.compile(r"^\s*#version\b(.*)$")


def strip_comments(source: str) -> str:
    """Remove // line comments and /* */ block comments while preserving newlines."""
    out: list[str] = []
    i = 0
    n = len(source)
    in_line = False
    in_block = False

    while i < n:
        ch = source[i]
        nxt = source[i + 1] if i + 1 < n else ""

        if in_line:
            if ch == "\n":
                in_line = False
                out.append("\n")
            i += 1
        elif in_block:
            if ch == "*" and nxt == "/":
                in_block = False
                i += 2
            else:
                if ch == "\n":
                    out.append("\n")
                i += 1
        else:
            if ch == "/" and nxt == "/":
                in_line = True
                i += 2
            elif ch == "/" and nxt == "*":
                in_block = True
                i += 2
            else:
                out.append(ch)
                i += 1

    return "".join(out)


def check_delimiters(stripped: str) -> str | None:
    """Verify balanced {} and () in comment-stripped source."""
    brace_depth = 0
    paren_depth = 0
    line = 1

    for ch in stripped:
        if ch == "\n":
            line += 1
        elif ch == "{":
            brace_depth += 1
        elif ch == "}":
            brace_depth -= 1
            if brace_depth < 0:
                return f"unbalanced braces: unexpected '}}' at line {line}"
        elif ch == "(":
            paren_depth += 1
        elif ch == ")":
            paren_depth -= 1
            if paren_depth < 0:
                return f"unbalanced parentheses: unexpected ')' at line {line}"

    if brace_depth != 0:
        return f"unbalanced braces: {brace_depth} unclosed '{{'"
    if paren_depth != 0:
        return f"unbalanced parentheses: {paren_depth} unclosed '('"
    return None


def check_version(stripped: str) -> str | None:
    """Validate #version placement and GLES version string."""
    non_empty_lines = [ln for ln in stripped.splitlines() if ln.strip()]
    version_indices = [
        idx for idx, ln in enumerate(non_empty_lines) if VERSION_LINE_RE.match(ln)
    ]
    if not version_indices:
        return None

    if len(version_indices) > 1:
        return "multiple #version directives found"

    idx = version_indices[0]
    if idx != 0:
        return "#version must appear on the first non-whitespace line"

    match = VERSION_LINE_RE.match(non_empty_lines[0])
    assert match is not None
    ver_arg = " ".join(match.group(1).strip().split())
    if ver_arg not in VALID_VERSIONS:
        return f"unsupported #version '{ver_arg}' (allowed: 100, 300 es, 310 es, 320 es)"
    return None


def validate_file(path: Path, glslang: str | None) -> list[str]:
    errors: list[str] = []
    source = path.read_text(encoding="utf-8")
    is_snippet = bool(SNIPPET_RE.search(source))
    stripped = strip_comments(source)

    version_err = check_version(stripped)
    if version_err:
        errors.append(f"{path}: {version_err}")

    if path.suffix.lower() in FRAGMENT_EXTENSIONS and not is_snippet:
        if not PRECISION_RE.search(stripped):
            errors.append(
                f"{path}: missing float precision qualifier (lowp/mediump/highp float)"
            )

    delim_err = check_delimiters(stripped)
    if delim_err:
        errors.append(f"{path}: {delim_err}")

    if glslang and not is_snippet and path.suffix.lower() in {".vert", ".frag", ".vs", ".fs"}:
        stage = "vert" if path.suffix.lower() in {".vert", ".vs"} else "frag"
        proc = subprocess.run(
            [glslang, "-S", stage, str(path)],
            capture_output=True,
            text=True,
        )
        if proc.returncode != 0:
            detail = (proc.stdout + proc.stderr).strip()
            errors.append(f"{path}: glslangValidator failed: {detail}")

    return errors


def main() -> int:
    parser = argparse.ArgumentParser(description="Validate GLSL shader files.")
    parser.add_argument("shaders_dir", type=Path, help="Directory containing shader files")
    args = parser.parse_args()

    if not args.shaders_dir.is_dir():
        print(f"No shaders directory found at {args.shaders_dir}; skipping.")
        return 0

    shader_files = [
        p
        for p in sorted(args.shaders_dir.rglob("*"))
        if p.is_file() and p.suffix.lower() in SHADER_EXTENSIONS
    ]
    if not shader_files:
        print(f"No shader files found in {args.shaders_dir}; skipping.")
        return 0

    glslang = shutil.which("glslangValidator")
    all_errors: list[str] = []
    for shader_path in shader_files:
        all_errors.extend(validate_file(shader_path, glslang))

    if all_errors:
        for err in all_errors:
            print(err, file=sys.stderr)
        return 1

    print(f"Validated {len(shader_files)} shader file(s) successfully.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
