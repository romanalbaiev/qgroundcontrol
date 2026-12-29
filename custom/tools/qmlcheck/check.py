#!/usr/bin/env python3
"""Loads every QML screen of this plugin in a real Qt engine and reports what fails.

Why this exists: on 29.12 the Windows build started to a blank screen because a settings row
used onChanged on a component whose signal is called moved. The file is valid QML, qmllint
without a type environment passes it, the build succeeds - and the window never appears,
because QML refuses to build the component at load time.

This loads each component with PySide6 (same Qt version as the build) against small stubs for
the objects the application injects, and instantiating them is what exposes the faults.

    QT_QPA_PLATFORM=offscreen python3 -I custom/tools/qmlcheck/check.py [Component ...]

Exit code 1 if anything fails. Run it before committing QML.
"""
import shutil
import sys
import tempfile
from pathlib import Path

from PySide6.QtCore import QUrl, QtMsgType, qInstallMessageHandler
from PySide6.QtGui import QGuiApplication
from PySide6.QtQml import QQmlComponent, QQmlEngine

HERE = Path(__file__).resolve().parent
CUSTOM = HERE.parent.parent                      # custom/
CONTROLS = CUSTOM / "res" / "StabK" / "Controls"
LOOSE = [CUSTOM / "src" / "FlyViewCustomLayer.qml"]

# Faults worth failing on. "Unable to assign [undefined]" is left out: it comes from the stubs
# standing in for the aircraft, not from the QML being wrong.
REAL = ("is not a type", "non-existent property", "is not installed", "does not exist",
        "Cannot assign to", "Invalid property name")

messages = []
qInstallMessageHandler(
    lambda mode, ctx, text: messages.append(text)
    if mode in (QtMsgType.QtWarningMsg, QtMsgType.QtCriticalMsg, QtMsgType.QtFatalMsg) else None
)
app = QGuiApplication(sys.argv[:1])

# A module directory the engine can import, built fresh so the repository stays clean
work = Path(tempfile.mkdtemp(prefix="qmlcheck-"))
module = work / "StabK" / "Controls"
module.parent.mkdir()
shutil.copytree(CONTROLS, module)
lines = ["module StabK.Controls"]
for f in sorted(module.glob("*.qml")):
    singleton = "pragma Singleton" in f.read_text(encoding="utf-8")
    lines.append(f"{'singleton ' if singleton else ''}{f.stem} 1.0 {f.name}")
(module / "qmldir").write_text("\n".join(lines) + "\n", encoding="utf-8")

engine = QQmlEngine()
engine.addImportPath(str(HERE / "stubs"))
engine.addImportPath(str(work))

wanted = sys.argv[1:]
targets = sorted(CONTROLS.glob("*.qml")) + [p for p in LOOSE if p.exists()]
if wanted:
    targets = [p for p in targets if p.stem in wanted]

failures = {}
for path in targets:
    messages.clear()
    # load the copy for module members so relative imports resolve inside the module
    source = module / path.name if (module / path.name).exists() else path
    component = QQmlComponent(engine, QUrl.fromLocalFile(str(source)))
    errors = [e.toString() for e in component.errors()]
    created = None
    if not errors:
        created = component.create()
        errors = [e.toString() for e in component.errors()]
    problems = errors + [m for m in messages if any(r in m for r in REAL)]
    if problems:
        failures[path.stem] = problems
    if created is not None:
        created.deleteLater()

for name, problems in failures.items():
    print(f"\n=== {name}")
    for p in dict.fromkeys(problems):
        print("   ", p.replace(f"file://{module}/", "").replace(f"file://{CUSTOM}/", ""))

shutil.rmtree(work, ignore_errors=True)
print(f"\n{len(targets)} screens, {len(failures)} with problems")
sys.exit(1 if failures else 0)
