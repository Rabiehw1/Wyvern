#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Wyvern contributors
# SPDX-License-Identifier: GPL-3.0+
"""Build Wyvern's settings catalogue for Arcadia.

Reads every setting that Wyvern's full-screen settings draw (wyvern/ImGui/FullscreenUI_Settings.cpp), so the
catalogue always matches the settings in the game menu, and writes it as the JSON array Arcadia reads
(assets/ps2-settings.json there). `wyvern --list-settings` prints the same file from the resources folder.

usage: tools/list_settings.py [--check] [--labels labels.json]
  writes bin/resources/settings-catalogue.json; --check only compares it with the source.
  --labels also writes the choice labels, by "section.key" then value, for Arcadia's "choice_labels".
"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "wyvern/ImGui/FullscreenUI_Settings.cpp"
OUTPUT = ROOT / "bin/resources/settings-catalogue.json"

# Page names by the function that draws them.
PAGES = {
    "DrawInterfaceSettingsPage": "Interface",
    "DrawBIOSSettingsPage": "BIOS",
    "DrawEmulationSettingsPage": "Emulation",
    "DrawGraphicsSettingsPage": "Graphics",
    "DrawGraphicsDisplaySettings": "Graphics",
    "DrawGraphicsRenderingSettings": "Graphics",
    "DrawGraphicsHardwareFixesSettings": "Graphics fixes",
    "DrawGraphicsUpscalingFixesSettings": "Graphics fixes",
    "DrawGraphicsTextureReplacementSettings": "Graphics",
    "DrawGraphicsPostProcessingSettings": "Graphics",
    "DrawGraphicsMediaCaptureSettings": "Media capture",
    "DrawGraphicsAdvancedSettings": "Graphics advanced",
    "DrawOSDSettingsPage": "On-screen display",
    "DrawAudioSettingsPage": "Audio",
    "DrawMemoryCardSettingsPage": "Memory cards",
    "DrawNetworkHDDSettingsPage": "Network and HDD",
    "DrawFoldersSettingsPage": "Folders",
    "DrawAchievementsSettingsPage": "Achievements",
    "DrawControllerGlobalSettings": "Controllers",
    "DrawControllerSettingsPage": "Controllers",
    "DrawAdvancedSettingsPage": "Advanced",
    "DrawGameFixesSettingsPage": "Game fixes",
}

DRAWERS = ("DrawToggleSetting", "DrawIntListSetting", "DrawIntRangeSetting", "DrawIntSpinBoxSetting",
           "DrawFloatRangeSetting", "DrawFloatSpinBoxSetting", "DrawStringListSetting", "DrawFloatListSetting",
           "DrawIPAddressSetting", "DrawFolderSetting", "DrawPathSetting")


def strip_comments(text):
    out, i, n = [], 0, len(text)
    while i < n:
        if text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            i = n if j < 0 else j + 2
        elif text[i] in "\"'":
            q, j = text[i], i + 1
            while j < n and text[j] != q:
                j += 2 if text[j] == "\\" else 1
            out.append(text[i:j + 1])
            i = j + 1
        else:
            out.append(text[i])
            i += 1
    return "".join(out)


def split_args(text, start):
    """Arguments of the call whose '(' is at start. Returns (args, end)."""
    args, depth, cur, i = [], 0, [], start + 1
    while i < len(text):
        ch = text[i]
        if ch in "\"'":
            j = i + 1
            while text[j] != ch:
                j += 2 if text[j] == "\\" else 1
            cur.append(text[i:j + 1])
            i = j + 1
            continue
        if ch in "([{":
            depth += 1
        elif ch in ")]}":
            if depth == 0:
                args.append("".join(cur).strip())
                return args, i
            depth -= 1
        elif ch == "," and depth == 0:
            args.append("".join(cur).strip())
            cur = []
            i += 1
            continue
        elif ch == "<" and re.match(r"\w", text[i - 1:i]) and re.match(r"static_cast|reinterpret_cast", "".join(cur).strip()[-16:] if cur else ""):
            pass
        cur.append(ch)
        i += 1
    raise ValueError("unbalanced call")


def literals(text):
    """Concatenated string literal(s) in an expression, unescaped."""
    parts = re.findall(r'"((?:[^"\\]|\\.)*)"', text)
    if not parts:
        return None
    return "".join(parts).encode().decode("unicode_escape").encode("latin-1").decode("utf-8")


def title_of(arg):
    # FSUI_ICONSTR(icon, "Title"), FSUI_CSTR("Title") or a plain literal; icon macros carry no quotes.
    return literals(arg) or ""


def windows_settings(text):
    """Select the Windows x64 release branches in the settings UI, even on Linux CI."""
    flags = {"_WIN32", "ENABLE_OPENGL", "ENABLE_VULKAN", "ENABLE_RAINTEGRATION"}
    stack = []
    active = True
    result = []
    for line in text.splitlines(keepends=True):
        directive = line.strip().split()
        if not directive or not directive[0].startswith("#"):
            if active:
                result.append(line)
            continue
        op = directive[0]
        if op in ("#ifdef", "#ifndef", "#if"):
            if op == "#if" and directive[1:] != ["0"]:
                raise ValueError(f"Unhandled platform condition: {line}")
            flag = directive[1]
            if flag not in flags | {"__APPLE__", "WYVERN_DEVBUILD", "0"}:
                raise ValueError(f"Unknown release flag: {flag}")
            stack.append(active)
            active = active and ((flag in flags) != (op == "#ifndef"))
        elif op == "#else":
            active = stack[-1] and not active
        elif op == "#endif":
            active = stack.pop()
        elif op == "#elif":
            raise ValueError(f"Unhandled platform condition: {line}")
    if stack:
        raise ValueError("Unterminated platform condition")
    return "".join(result)


def load_sources():
    text = {}
    for path in list((ROOT / "wyvern").rglob("*.cpp")) + list((ROOT / "wyvern").rglob("*.h")):
        try:
            text[path] = strip_comments(path.read_text(encoding="utf-8", errors="replace"))
        except OSError:
            pass
    text[SOURCE] = windows_settings(text[SOURCE])
    fp = ROOT / "common/FPControl.h"
    text[fp] = strip_comments(fp.read_text(encoding="utf-8"))
    return text


def find_array(sources, name):
    bare = name.split("::")[-1]
    # Lists filtered at run time ("s_shown_...") come from the full list ("s_...").
    if bare.startswith("s_shown_"):
        bare = "s_" + bare[len("s_shown_"):]
    pattern = re.compile(r"\b%s\s*\[[^\]]*\]\s*=\s*\{" % re.escape(bare))
    for text in sources.values():
        m = pattern.search(text)
        if m:
            items, _ = split_args(text, m.end() - 1)
            items = [x for x in items if x]
            values = []
            for item in items:
                s = literals(item)
                if s is None:
                    if item.strip() == "nullptr":
                        continue
                    try:
                        s = repr(float(item.rstrip("fF"))) if "." in item else str(int(item, 0))
                    except ValueError:
                        return None
                values.append(s)
            return values
    return None


def find_constant(sources, name):
    bare = name.split("::")[-1]
    pattern = re.compile(r"\b%s\s*=\s*([^;,}\n]+)" % re.escape(bare))
    for text in sources.values():
        m = pattern.search(text)
        if m:
            return m.group(1).strip()
    return None


def enum_value(sources, qualified):
    """Value of Enum::Name, counting from the enum's first entry."""
    parts = qualified.split("::")
    if len(parts) < 2:
        return None
    enum_name, member = parts[-2], parts[-1]
    pattern = re.compile(r"enum\s+(?:class\s+)?%s\b[^{;]*\{" % re.escape(enum_name))
    for text in sources.values():
        m = pattern.search(text)
        if not m:
            continue
        body, _ = split_args(text, m.end() - 1)
        value = -1
        for entry in body:
            entry = entry.strip()
            if not entry:
                continue
            name, _, init = entry.partition("=")
            name = name.strip()
            if init.strip():
                try:
                    value = int(init.strip().rstrip("uU"), 0)
                except ValueError:
                    resolved = enum_value(sources, enum_name + "::" + init.strip().split("::")[-1]) if "::" in init or init.strip().isidentifier() else None
                    if resolved is None:
                        return None
                    value = resolved
            else:
                value += 1
            if name == member:
                return value
    return None


def evaluate(sources, expr, depth=0):
    """A default value: literal, true/false, a named constant or static_cast<int>(Enum::Value)."""
    expr = expr.strip()
    if depth > 4 or not expr:
        return None
    s = literals(expr)
    if s is not None and expr.startswith('"'):
        return s
    if expr in ("true", "false"):
        return expr == "true"
    m = re.fullmatch(r"static_cast<\w+>\((.*)\)", expr)
    if m:
        return evaluate(sources, m.group(1), depth + 1)
    try:
        if re.fullmatch(r"-?\d+", expr):
            return int(expr)
        if re.fullmatch(r"-?\d*\.\d*f?", expr):
            return float(expr.rstrip("f"))
    except ValueError:
        pass
    if "::" in expr and re.fullmatch(r"[\w:]+", expr):
        v = enum_value(sources, expr)
        if v is not None:
            return v
    if re.fullmatch(r"[\w:]+", expr):
        c = find_constant(sources, expr)
        if c is not None and c != expr:
            return evaluate(sources, c, depth + 1)
    return None


def main():
    check = "--check" in sys.argv
    labels_out = None
    if "--labels" in sys.argv:
        labels_out = Path(sys.argv[sys.argv.index("--labels") + 1])

    sources = load_sources()
    text = sources[SOURCE]
    functions = [(m.start(), m.group(1)) for m in re.finditer(r"\n\w[\w:<>\s\*&]*?FullscreenUI::(\w+)\s*\(", text)]
    headings = [(m.start(), literals(m.group(1)) or "") for m in re.finditer(r"MenuHeading\(([^;]*?)\);", text)]

    catalogue, seen, choice_labels = [], set(), {}
    call = re.compile(r"\b(%s)\s*\(" % "|".join(DRAWERS))
    for m in call.finditer(text):
        name = m.group(1)
        # Skip the helpers' own definitions.
        before = text[max(0, m.start() - 40):m.start()]
        if "FullscreenUI::" in before[-14:] or re.search(r"(void|bool)\s+$", before):
            continue
        func = next((f for pos, f in reversed(functions) if pos < m.start()), None)
        page = PAGES.get(func)
        if page is None:
            continue
        try:
            args, _ = split_args(text, m.end() - 1)
        except (ValueError, IndexError):
            continue
        if not args or args[0] != "bsi":
            continue
        group = next((h for pos, h in reversed(headings) if pos < m.start() and pos > next((p for p, f in reversed(functions) if p < m.start()), 0)), "")

        entry = None
        if name in ("DrawFolderSetting", "DrawPathSetting"):
            section, key = literals(args[2]), literals(args[3])
            default = evaluate(sources, args[4]) if name == "DrawPathSetting" else ""
            entry = dict(kind="string", title=title_of(args[1]), hint="", section=section, key=key, default=default if default is not None else "")
        else:
            title, hint = title_of(args[1]), (literals(args[2]) or "")
            section, key = literals(args[3]), literals(args[4])
            if section is None or key is None:
                continue
            default = evaluate(sources, args[5]) if len(args) > 5 else None
            entry = dict(title=title, hint=hint, section=section, key=key)
            if name == "DrawToggleSetting":
                entry.update(kind="bool", default=bool(default) if default is not None else False)
            elif name == "DrawIntListSetting":
                options = find_array(sources, args[6].strip()) if len(args) > 6 else None
                offset = evaluate(sources, args[9]) if len(args) > 9 else 0
                if options:
                    values = [str(i + (offset or 0)) for i in range(len(options))]
                    entry.update(kind="enum", choices=values, default=str(default if default is not None else values[0]))
                    choice_labels[f"{section}.{key}"] = dict(zip(values, options))
                else:
                    entry.update(kind="integer", default=default if isinstance(default, int) else 0)
            elif name in ("DrawIntRangeSetting", "DrawIntSpinBoxSetting"):
                entry.update(kind="integer", default=default if isinstance(default, int) else 0)
            elif name in ("DrawFloatRangeSetting", "DrawFloatSpinBoxSetting"):
                entry.update(kind="number", default=float(default) if isinstance(default, (int, float)) else 0.0)
            elif name == "DrawFloatListSetting":
                names = find_array(sources, args[6].strip())
                values = find_array(sources, args[7].strip())
                if names and values and len(names) == len(values):
                    values = [repr(float(v)) for v in values]
                    entry.update(kind="enum", choices=values, default=repr(float(default)) if isinstance(default, (int, float)) else values[0])
                    choice_labels[f"{section}.{key}"] = dict(zip(values, names))
                else:
                    entry.update(kind="number", default=float(default) if isinstance(default, (int, float)) else 0.0)
            elif name == "DrawStringListSetting":
                names = find_array(sources, args[6].strip()) if len(args) > 8 else None
                values = find_array(sources, args[7].strip()) if len(args) > 8 else None
                if names and values and len(names) == len(values):
                    entry.update(kind="enum", choices=values, default=default if isinstance(default, str) else values[0])
                    choice_labels[f"{section}.{key}"] = dict(zip(values, names))
                else:
                    entry.update(kind="string", default=default if isinstance(default, str) else "")
            elif name == "DrawIPAddressSetting":
                entry.update(kind="string", default=default if isinstance(default, str) else "")
        if entry is None or not entry.get("section") or not entry.get("key"):
            continue
        ident = (entry["section"], entry["key"])
        if ident in seen:
            continue
        seen.add(ident)
        entry.setdefault("choices", [])
        # A default written differently from its choice ("1.000000" for "1") takes the choice's spelling.
        if entry["kind"] == "enum" and str(entry["default"]) not in entry["choices"]:
            for choice in entry["choices"]:
                try:
                    if float(choice) == float(entry["default"]):
                        entry["default"] = choice
                        break
                except ValueError:
                    pass
        if entry["kind"] == "enum" and default is None:
            raise ValueError(f"Cannot resolve {section}.{key} default: {args[5]}")
        catalogue.append({"section": entry["section"], "key": entry["key"], "kind": entry["kind"],
                          "default": entry["default"], "choices": entry["choices"], "title": entry["title"],
                          "page": page, "group": group, "hint": entry["hint"]})
        if func == "DrawGameFixesSettingsPage":
            catalogue[-1]["scope"] = "game"

    body = json.dumps(catalogue, indent=1, ensure_ascii=False) + "\n"
    if check:
        if not OUTPUT.exists() or OUTPUT.read_text(encoding="utf-8") != body:
            print(f"{OUTPUT.relative_to(ROOT)} is out of date: run tools/list_settings.py", file=sys.stderr)
            return 1
        print(f"{len(catalogue)} settings, catalogue up to date")
        return 0
    OUTPUT.write_text(body, encoding="utf-8")
    if labels_out:
        labels_out.write_text(json.dumps(choice_labels, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"{len(catalogue)} settings written to {OUTPUT.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
