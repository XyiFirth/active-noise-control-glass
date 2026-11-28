"""Turn compiler errors in a Gradle build log into GitHub Actions annotations.

usage: python3 tools/ci_annotate.py build.log

Picks up Kotlin errors (e: file:///path:line:col msg), clang/gcc errors (path:line:col: error: msg),
CMake errors and Gradle's "What went wrong" block. Annotations are readable through the public
check-runs API, which makes CI failures visible without downloading logs.
"""
import os
import re
import sys

log = open(sys.argv[1], errors="replace").read().splitlines()
workspace = os.environ.get("GITHUB_WORKSPACE", os.getcwd())

kotlin = re.compile(r"^e: (?:file://)?(/[^:]+):(\d+):(\d+) (.*)$")
clang = re.compile(r"^(/[^:]+):(\d+):(\d+): (?:fatal )?error: (.*)$")

errors = []
for line in log:
    m = kotlin.match(line) or clang.match(line)
    if m:
        path, ln, col, msg = m.groups()
        rel = os.path.relpath(path, workspace) if path.startswith(workspace) else path
        errors.append((rel, ln, col, msg))

seen = set()
unique = []
for e in errors:
    if e not in seen:
        seen.add(e)
        unique.append(e)

def esc(s):
    return s.replace("%", "%25").replace("\r", "").replace("\n", "%0A")


for rel, ln, col, msg in unique[:10]:
    print(f"::error file={rel},line={ln},col={col}::{esc(msg)}")

summary = [f"{r}:{l}:{c} {m}" for r, l, c, m in unique[:60]]

# Gradle's own explanation, and CMake errors.
what = []
for i, line in enumerate(log):
    if line.startswith("* What went wrong:"):
        what = log[i : i + 25]
        break
cmake = [l for l in log if "CMake Error" in l or "CMake Warning (dev)" in l][:10]

body = summary + ([""] if summary else []) + what + cmake
if not body:
    body = log[-60:]
text = "%0A".join(esc(s) for s in body)
print(f"::error title=Build failed ({len(unique)} compiler errors)::{text}")
