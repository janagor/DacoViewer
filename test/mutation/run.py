"""Rebuild one isolated, exact patch at a time. Run from the project root."""
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

def execute(*command, check=True):
    return subprocess.run(command, cwd=root, check=check, timeout=180, text=True,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT)

manifest = json.loads(Path("test/mutation/v1.json").read_text())
results = []
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    for folder in ("include", "src", "test", "cmake"):
        shutil.copytree(folder, root / folder)
    for file in ("CMakeLists.txt", "Dependencies.cmake", "ProjectOptions.cmake"):
        shutil.copyfile(file, root / file)
    execute("cmake", "-S", ".", "-B", "build", "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Debug",
            "-DDACOVIEWER_WITH_DACOEXEC=ON")
    build = ["cmake", "--build", "build", "-j4", "--target", "tests"]
    binary = "build/test/tests"
    execute(*build)
    execute(binary)
    for path, old, new, case in manifest:
        file = root / path
        original = file.read_text()
        assert original.count(old) == 1, (path, old)
        baseline = execute(binary, case)
        assert "All tests passed" in baseline.stdout
        file.write_text(original.replace(old, new))
        try:
            execute(*build)
            result = execute(binary, case, check=False)
            status = "invalid"
            if result.returncode == 0:
                status = "survived"
            elif result.returncode > 0 and "FAILED:" in result.stdout and case in result.stdout:
                status = "killed"
        except subprocess.CalledProcessError:
            status = "invalid"
        except subprocess.TimeoutExpired:
            status = "timeout"
        finally:
            file.write_text(original)
            execute(*build)
        results.append((path, old, case, status))
        print(*results[-1], sep=" | ", flush=True)
if any(record[-1] != "killed" for record in results):
    raise SystemExit(1)
