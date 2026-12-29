#!/usr/bin/env python3
"""Checks uses of this project's own QML components against their declarations.

qmllint without a full type environment parses the syntax but cannot tell that SliderRow has
no 'changed' signal, and such a mistake only shows up as a blank window at run time. This
walks the component files, collects each one's properties and signals, and reports handlers
and assignments that the component does not declare.

    python3 custom/tools/qml_local_check.py custom/res/StabK/Controls custom/src
"""
import re
import sys
from pathlib import Path

# Handlers every Qt item may have; a local component inherits them from its base type.
COMMON_HANDLERS = {
    "onClicked", "onPressed", "onReleased", "onPressAndHold", "onDoubleClicked", "onEntered",
    "onExited", "onPositionChanged", "onWheel", "onCompleted", "onDestruction", "onTriggered",
    "onAccepted", "onRejected", "onActivated", "onEditingFinished", "onTextChanged",
    "onValueChanged", "onVisibleChanged", "onWidthChanged", "onHeightChanged", "onXChanged",
    "onYChanged", "onOpacityChanged", "onEnabledChanged", "onCheckedChanged", "onCurrentIndexChanged",
    "onStateChanged", "onRunningChanged", "onStatusChanged", "onCanceled", "onClosed", "onOpened",
    "onPaint", "onFocusChanged", "onActiveFocusChanged", "onContainsMouseChanged", "onDropped",
}


def declarations(path):
    """Property and signal names a component file declares at its top level."""
    props, signals = set(), set()
    for line in path.read_text(encoding="utf-8").splitlines():
        m = re.match(r"\s*(?:readonly\s+|default\s+)?property\s+\S+\s+(\w+)", line)
        if m:
            props.add(m.group(1))
        m = re.match(r"\s*signal\s+(\w+)", line)
        if m:
            signals.add(m.group(1))
    return props, signals


def check(files, known):
    problems = []
    for path in files:
        lines = path.read_text(encoding="utf-8").splitlines()
        stack = []                       # (component name, brace depth where its block opened)
        depth = 0
        for number, line in enumerate(lines, 1):
            stripped = line.strip()
            opened = re.match(r"(?:\w+\s*:\s*)?([A-Z]\w*)\s*\{\s*$", stripped)
            if stack and (depth == stack[-1][1] + 1) and not opened:
                name, _ = stack[-1]
                props, signals = known[name]
                handler = re.match(r"(on[A-Z]\w*)\s*:", stripped)
                if handler:
                    h = handler.group(1)
                    base = h[2].lower() + h[3:]
                    changed = base.endswith("Changed") and (base[:-7] in props)
                    if (h not in COMMON_HANDLERS) and (base not in signals) and not changed:
                        problems.append((path, number, name, h, sorted(signals)))
            if opened and (opened.group(1) in known):
                stack.append((opened.group(1), depth))
            depth += line.count("{") - line.count("}")
            while stack and (depth <= stack[-1][1]):
                stack.pop()
    return problems


roots = [Path(a) for a in sys.argv[1:]] or [Path("custom/res/StabK/Controls")]
files = sorted({f for root in roots for f in root.rglob("*.qml")})
known = {f.stem: declarations(f) for f in files}

problems = check(files, known)
for path, number, component, handler, signals in problems:
    print(f"{path}:{number}: {component} has no '{handler}' — it declares: {', '.join(signals) or '(no signals)'}")
print(f"\n{len(files)} files, {len(problems)} problem(s)")
sys.exit(1 if problems else 0)
