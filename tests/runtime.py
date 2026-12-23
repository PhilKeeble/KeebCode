"""Exercise commands in the final image through KeebCode's shell and file tools."""
import os
from pathlib import Path
import tempfile

from loopback import chat_server, terminal


def exercise_runtime(home, server):
    config = home / ".keebcode"
    config.mkdir()
    (config / "config").mkdir()
    (config / "config" / "models.toml").write_text(
        '[general]\nmodel = "test"\n'
        f'[test]\nendpoint = "http://127.0.0.1:{server.server_port}/v1"\n'
        'model = "fixture"\ncontext = 32768\nmax_tokens = 128\n')
    (config / "config" / "settings.toml").write_text(
        '[tools]\nenabled = ["shell","write","read","edit"]\n'
        '[history]\nenabled = false\n')

    project = home / "project"
    project.mkdir()
    (project / "test_example.py").write_text(
        "import unittest\nclass Example(unittest.TestCase):\n"
        "    def test_sum(self):\n        self.assertEqual(sum([1, 2]), 3)\n"
        "def test_write(tmp_path):\n    (tmp_path / 'value').write_text('42')\n")
    (project / "main.cpp").write_text(
        "#include <bit>\nint main() { return std::popcount(7u) == 3 ? 0 : 1; }\n")
    (project / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.22)\nproject(sample LANGUAGES CXX)\n"
        "add_executable(sample main.cpp)\ntarget_compile_features(sample PRIVATE cxx_std_20)\n"
        "enable_testing()\nadd_test(NAME sample COMMAND sample)\n")

    commands = [
        "python -m unittest && python3 -m pytest -q",
        "python3 -c 'import pwnlib; print(pwnlib.__version__)'",
        "cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug && "
        "cmake --build build && ctest --test-dir build --output-on-failure",
        "find . -maxdepth 1 -name '*.cpp' -printf '%f\\n' | grep -P '^main' | "
        "sed -E 's/\\.cpp$//' | awk '{print $1}' | rg '^main$' && "
        "bash -c 'echo 42' | jq -e '. == 42'",
        "x86_64-w64-mingw32-g++ -static -std=c++20 main.cpp -o sample.exe && "
        "x86_64-w64-mingw32-objdump -f sample.exe",
        "strace -e execve /bin/echo trace-check",
        "HOME=/root gdb -batch -ex 'break main' -ex run -ex bt -ex continue build/sample",
        "rizin -q -c 'aa; pdg @ main' build/sample",
        "rz-bin -I sample.exe",
    ]
    calls = [("shell", {"command": f"cd {project.relative_to(Path.cwd())} && {cmd}"}) for cmd in commands]
    server.script = [(calls, 500, 10, 3, "stop"), ("tools checked", 1200, 10, 3, "stop")]
    with terminal(str(home), 140, work=Path.cwd()) as (master, child, wait_for, _):
        os.write(master, b"build and test\r")
        wait_for(b"Context 1207/32768", timeout=30)
        results = [m["content"] for m in server.requests[-1]["messages"] if m["role"] == "tool"]
        assert len(results) == len(commands) and all(r.startswith("OK shell exit=0") for r in results), results
        assert "Ran 1 test" in results[0] and "2 passed" in results[0]
        assert "100% tests passed" in results[2]
        assert "main\ntrue" in results[3], results[3]
        assert "file format pei-x86-64" in results[4], results[4]
        assert 'execve("/bin/echo"' in results[5] and "trace-check" in results[5], results[5]
        assert "exited with 0" in results[5], results[5]
        assert "Breakpoint 1, main" in results[6] and "exited normally" in results[6], results[6]
        assert "#0" in results[6] and "Error disabling address space randomization" not in results[6], results[6]
        assert "Permission denied" not in results[6] and "Operation not permitted" not in results[6], results[6]
        assert "main(" in results[7] and "return " in results[7], results[7]
        assert "PE32+" in results[8], results[8]
        assert all("\033" not in result for result in results), results
        os.write(master, b"!for cmd in git curl tar gzip xz zip unzip diff gawk make gcc g++ file "
                         b"objdump readelf nm strings addr2line c++filt gcov; do command -v $cmd || exit 1; done\r")
        wait_for(b"LOCAL  OK shell exit=0")
        assert len(server.requests) == 2
        check_files(project, server, master, wait_for)
        check_paths(project, server, master, wait_for)
        os.write(master, b"/quit\r")
        assert child.wait(timeout=3) == 0


def check_files(project, server, master, wait_for):
    path = str(project.relative_to(Path.cwd()) / "test.txt")
    batches = [
        [("write", {"path": path, "content": "initial\n"}),
         ("write", {"path": path, "content": "one\n"}),
         ("write", {"path": path + "/child", "content": "not a directory"}),
         ("shell", {"command": "exit 2"})],
        [("read", {"path": path})],
        [("edit", {"path": path, "old": "one", "new": "two"})],
        "file checks complete",
    ]
    server.script = [(reply, 1500 + i*100, 10, 3, "stop") for i, reply in enumerate(batches)]
    os.write(master, b"check files\r")
    wait_for(b"Context 1807/32768", timeout=15)
    results = [m["content"] for m in server.requests[-1]["messages"] if m["role"] == "tool"][-6:]
    assert "OK created" in results[0] and "OK updated" in results[1], results
    assert "ENOTDIR" in results[2] and "Parent is not a directory" in results[2], results
    assert "exit=2" in results[3] and "No output." in results[3], results
    assert results[4].endswith("one\n") and "OK updated" in results[5], results
    assert (project / "test.txt").read_text() == "two\n"
    assert not list(project.glob(".keebcode-*.tmp"))


def check_paths(project, server, master, wait_for):
    # Use detached, synthetic paths. The history probe never targets a real session.
    token = project.parent.name
    config_file = Path("/root/.keebcode/config/models.toml")
    config_file.parent.mkdir(parents=True, exist_ok=True)
    config_file.write_text("before")
    scratch = f"/tmp/{token}.txt"
    history = f"/root/.keebcode/history/{token}.txt"
    Path(history).parent.mkdir(parents=True, exist_ok=True)
    calls = [
        ("write", {"path": scratch, "content": "scratch\n"}),
        ("read", {"path": scratch}),
        ("write", {"path": history, "content": "direct\n"}),
        ("write", {"path": str(config_file), "content": "updated"}),
        ("shell", {"command": f"cat {scratch} && echo temporary > /var/tmp/{token} && echo test > /dev/zero"}),
        ("shell", {"command": f"echo shell > {history}"}),
    ]
    server.script = [
        (calls, 2000, 10, 3, "stop"),
        ([("edit", {"path": scratch, "old": "scratch", "new": "edited"})], 2200, 10, 3, "stop"),
        ("scope checked", 2400, 10, 3, "stop"),
    ]
    os.write(master, b"check storage\r")
    wait_for(b"Context 2407/32768", timeout=15)
    results = [m["content"] for m in server.requests[-1]["messages"] if m["role"] == "tool"][-7:]
    assert "OK created" in results[0] and results[1].endswith("scratch\n"), results
    assert "OK created" in results[2] and "OK updated" in results[3], results
    assert "OK shell exit=0" in results[4], results
    assert "OK shell exit=0" in results[5] and "OK updated" in results[6], results
    assert config_file.read_text() == "updated"
    assert Path(scratch).read_text() == "edited\n" and Path(history).read_text() == "shell\n"
    os.write(master, f"!echo test > /dev/zero && echo local > /root/{token} && echo local > {history}\r".encode())
    wait_for(b"LOCAL  OK shell exit=0")
    assert Path("/root", token).read_text() == "local\n" and Path(history).read_text() == "local\n"
    os.write(master, f"!(sleep .4; echo background > {history}) &\r".encode())
    wait_for(b"Background PID")
    wait_for(b"exit=0 after")
    assert Path(history).read_text() == "background\n"
    for path in (Path(scratch), Path("/var/tmp", token), Path("/root", token), Path(history)):
        path.unlink()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(dir=Path.cwd()) as directory, chat_server() as fixture:
        exercise_runtime(Path(directory), fixture)
