"""Compile the GLSL ES shaders embedded in a C++ file with glslangValidator.

usage: python3 tools/check_shaders.py android/galaxy-xr/src/main/cpp/renderer.cpp

Shaders are the raw string literals named k<Name>Vs / k<Name>Fs. Errors are printed as GitHub
Actions annotations, and the exit code is non-zero if any shader fails.
"""
import os
import re
import subprocess
import sys
import tempfile

src_path = sys.argv[1]
src = open(src_path).read()
shaders = re.findall(r'const char\* (k\w+) = R"\((.*?)\)";', src, re.S)
if not shaders:
    print(f"::error file={src_path}::no shaders found")
    sys.exit(1)

failed = 0
with tempfile.TemporaryDirectory() as tmp:
    for name, body in shaders:
        stage = "vert" if name.endswith("Vs") else "frag"
        path = os.path.join(tmp, f"{name}.{stage}")
        with open(path, "w") as f:
            f.write(body)
        r = subprocess.run(["glslangValidator", path], capture_output=True, text=True)
        if r.returncode == 0:
            print(f"{name}: ok")
        else:
            failed += 1
            msg = (r.stdout + r.stderr).strip().replace("\n", "%0A")
            print(f"::error file={src_path},title=Shader {name}::{msg}")
sys.exit(1 if failed else 0)
