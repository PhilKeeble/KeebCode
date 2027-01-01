"""Check the TUI, tool wire format, recovery, and isolated filesystem together."""
import json
import os
import re


def exercise_tools(server, config, terminal):
    work = config.parent / "work"
    (config / "config" / "settings.toml").write_text(
        '[tools]\n'
        'enabled = ["read","write","edit","search","find","shell"]\n'
        'max_result_bytes = 512\n'
        '[compaction]\nkeep_recent_percent = 5\n'
        '[prompts]\ncompaction = "fixture summary"\n')
    models = config / "config" / "models.toml"
    models.write_text(models.read_text().replace("context = 1000", "context = 32768"))
    server.requests.clear()
    example = "line one\nunique\nline three\n" + "alpha\n" * 200 + "tail"
    (work / "source.txt").write_text(example)
    (work / "link").symlink_to("source.txt")
    target = {"path": "source.txt"}
    new = {"path": "sub/new.txt"}
    change = {"old": "unique", "new": "replacement", **target}
    script = [
        [("find", {"pattern": "*.txt"}), ("search", {"query": "unique"}),
         ("edit", change), ("write", {**new, "content": "new\n"})],
        [("read", target), ("edit", {**change, "old": "line one", "new": "first"}), ("read", new)],
        [("edit", {**change, "old": "tail"}),
         ("write", {**target, "content": "unique"}), ("edit", change)],
        [("shell", {"command": r"echo changed > sub/new.txt; printf '\033[31mmarker\033[0m\n' >&2; exit 7"}),
         ("edit", {**new, "old": "new", "new": "wrong"}), ("read", new)],
        [("write", {**new, "content": "correct\n"}),
         ("read", {"path": "link"}), ("read", {"path": "../outside"}),
         ("shell", {"command": r"printf '\033[38;5;27m%.0s' {1..100}; cat sub/new.txt; printf '\033[m'"}),
         ("read", new), ("shell", {"command": "rm sub/new.txt"}),
         ("edit", {**new, "old": "correct", "new": "wrong"}),
         ("write", {**new, "content": "correct\n"})],
        "completed-tool-flow",
    ]
    server.script = [(reply, 500 * i, 10, 3, "stop") for i, reply in enumerate(script, 1)]
    with terminal(str(config.parent), 140) as (master, child, wait_for, _):
        def submit(line):
            os.write(master, line.encode() + b"\r")

        submit(r"!printf private-local > local.txt; printf '\033[32mlocal-plain\033[m\n'; ls")
        local = wait_for(b"OK shell exit=0")
        assert b"  local-plain\033[K" in local
        assert b"Created file" not in local and not server.requests
        assert (work / "local.txt").read_text() == "private-local"
        submit("!echo running-local; sleep 20")
        wait_for(b"Running   Esc")
        os.write(master, b"\033[Z")
        wait_for(b"before switching modes")
        os.write(master, b"\033[27u")
        wait_for(b"Cancelled")
        assert not server.requests
        submit("/approve off")
        submit("perform task")
        output = wait_for(b"Context 3007/32768")
        assert b"completed-tool-flow" in output and len(server.requests) == 6
        assert b"48;2;79;24;36m" in output and b"48;2;18;55;37m" in output
        assert b"48;2;54;34;69m  TOOL  read" in output
        assert b"48;2;14;31;26m  correct\033[K" in output
        assert b"48;2;47;18;27m  marker\033[K" in output
        assert b"1 + changed" not in output
        assert b"Edited file  source.txt  \033[38;2;149;235;176m+1 \033[38;2;255;153;158m-1" in output
        for marker in (b"2 - unique", b"2 + replacement", b"1 - changed", b"1 + correct", b"marker"):
            assert marker in output, marker
        first = server.requests[0]
        assert first["messages"] == [{"role": "user", "content": "perform task"}]
        assert [t["function"]["name"] for t in first["tools"]] == ["read", "write", "edit", "search", "find", "shell"]
        for tool, name, description, required, optional in zip(first["tools"][:3],
            ("read", "write", "edit"),
            ("Read text. start is a 1-based line, lines is a count. For PARTIAL pass next_byte_offset as byte_offset.",
             "Create or overwrite a whole text file.",
             "Replace one unique exact old string. Empty new deletes it. Include nearby text to disambiguate."),
            (["path"], ["path", "content"], ["path", "old", "new"]),
            (["start", "lines", "byte_offset"], [], [])):
            properties = {key: {"type": "string"} for key in required}
            properties.update({key: {"type": "integer"} for key in optional})
            assert tool == {"type": "function", "function": {
                "name": name, "description": description, "parameters": {
                    "type": "object", "properties": properties, "required": required}}}
        assert first["tools"][3]["function"]["description"] == (
            "Find literal text in source, scripts, configs, docs and logs. Return absolute paths, line numbers and nearby lines. Optional file or directory.")
        assert first["tools"][4]["function"]["description"] == (
            "Find files by basename glob (* and ?) under an optional directory. Return absolute file paths.")
        assert "tool_choice" not in first
        expected = first["messages"].copy()
        results = []
        for idx, actions in enumerate(script[:-1]):
            request = server.requests[idx + 1]
            expected.append({"role": "assistant", "content": "", "reasoning_content": "checking", "tool_calls": [
                {"id": f"call_{n}", "type": "function",
                 "function": {"name": name, "arguments": json.dumps(args)}}
                for n, (name, args) in enumerate(actions)]})
            for n in range(len(actions)):
                result = request["messages"][len(expected)]
                assert result["role"] == "tool" and result["tool_call_id"] == f"call_{n}"
                assert len(result["content"].encode()) <= 512
                results.append(result["content"])
                expected.append(result)
            assert request["messages"] == expected and request["tools"] == first["tools"]
            assert all(m.get("reasoning_content") == "checking" for m in request["messages"]
                       if m.get("tool_calls")) and "private-local" not in str(request)
        assert str(work / "source.txt") in results[0].splitlines()
        assert str(work / "source.txt") + ":2" in results[1] and "line three" in results[1]
        assert "updated" in results[2] and "created" in results[3]
        assert results[4].startswith("PARTIAL next_byte_offset=") and "tail" not in results[4]
        assert all("OK updated" in results[i] for i in (5, 7, 8))
        assert "updated" in results[9] and results[10] == "ERROR shell exit=7\nmarker\n"
        assert "old not found" in results[11] and "updated" in results[13]
        assert "Symlink" in results[14] and "outside workspace" in results[15]
        assert results[16] == "OK shell exit=0\ncorrect\n"
        assert results[17].endswith("correct\n") and "exit=0" in results[18]
        assert results[19] == 'ERROR edit "sub/new.txt" File missing. Use write to create it.'
        assert results[20].startswith("OK created")
        assert (work / "source.txt").read_text() == "replacement"
        assert (work / "sub/new.txt").read_text() == "correct\n"
        server.script = [("recent answer", 3100, 10, 3, "stop"), ("summary", 3000, 10, 3, "stop")]
        submit("follow-up")
        wait_for(b"Context 3107/32768")
        expected.append({"role": "assistant", "content": script[-1], "reasoning_content": "checking"})
        assert server.requests[-1]["messages"] == expected + [{"role": "user", "content": "follow-up"}]
        submit("/compact")
        wait_for(b"A accept")
        assert "tools" not in server.requests[-1]
        assert server.requests[-1]["messages"] == expected + [{"role": "user", "content": "fixture summary"}]
        os.write(master, b"a")
        wait_for(b"Compaction applied")
        server.script = [("finished", 500, 10, 3, "stop")]
        submit("after")
        wait_for(b"Context 507/32768")
        assert [m["content"] for m in server.requests[-1]["messages"]] == [
            "perform task", "summary", "follow-up", "recent answer", "after"]
        submit("!rm sub/new.txt local.txt")
        deleted = wait_for(b"OK shell exit=0")
        assert b"Deleted file" not in deleted
        assert not (work / "sub/new.txt").exists()
        submit("/quit")
        assert child.wait(timeout=3) == 0
    exercise_pages(server, config, work, terminal)
    exercise_plan(server, config, work, terminal)
    exercise_long_turn(server, config, terminal)
    exercise_activity(server, config, terminal)
    exercise_shell(server, config, terminal)
    exercise_background(server, config, terminal)
    exercise_search(server, config, work, terminal)


def exercise_search(server, config, work, terminal):
    from tempfile import TemporaryDirectory
    from pathlib import Path
    (config / "config" / "settings.toml").write_text(
        '[tools]\nenabled = ["search","find","list"]\nsearch_context = 0\n')
    server.requests.clear()
    with TemporaryDirectory(dir=work) as folder:
        root = Path(folder)
        included = sorted(["code.CPP", "build.ps1", "Makefile", "Dockerfile", ".gitignore",
                           "settings.json", "package.json", "test.toml", "guide.md", "info.txt",
                           "trace.LOG", "trace.log.1", "source.rs", "hello.py", "file.tsx"])
        excluded = ["audio.WAV", "image.png", "build.obj", "app.exe", "app.dll", "lib.a", "data.csv",
                    "model.bin", "data.json", "stats.jsonl", "data.xml", "cache.db", "archive.zip",
                    "unknown", "file.cpp.gz", "trace.log.bak"]
        for name in included + excluded:
            (root / name).write_text("needle\n")
        # A readable payload in a data file must never be searched.
        (root / "audio.WAV").write_bytes(b"needle\n" + b"a" * (4 * 1024 * 1024))
        (root / "late.log").write_bytes(b"needle\n" + b"x" * 65536 + b"\0")
        (root / "broken.cpp").write_bytes(b"needle\n\xff")
        with (root / "too-big.log").open("wb") as f:
            f.truncate(16 * 1024 * 1024 + 1)
        (root / "alias.txt").symlink_to("audio.WAV")
        query = {"query": "needle", "path": root.name}
        direct = {"query": "needle", "path": str(root / "audio.WAV")}
        batch = [("search", query), ("search", direct), ("find", {"pattern": "*.WAV", "path": root.name}),
                 ("list", {"path": root.name})]
        server.script = [(batch, 100, 10, 3, "stop"), ("SEARCH_FINISHED", 400, 10, 3, "stop")]
        with terminal(str(config.parent), 140) as (master, child, wait_for, _):
            os.write(master, b"search project\r")
            output = wait_for(b"SEARCH_FINISHED")
            assert b"Search  0:00" in output and b"Counting files" in output
            assert len(server.requests) == 2
            request = server.requests[1]
            assert request["tools"] == server.requests[0]["tools"]
            summary = " (excluded type, binary, invalid UTF-8 or >16 MiB, use read for text)\n"
            result = f"PARTIAL matches={len(included)} skipped_files={len(excluded)+3}" + summary
            result += "".join(f"{root/name}:1\n> 1 needle\n" for name in included)
            entries = sorted(p.name for p in root.iterdir())
            results = [result, "PARTIAL matches=0 skipped_files=1" + summary,
                       f"OK matches=1 skipped_files=0\n{root}/audio.WAV\n",
                       f"OK entries={len(entries)}" + "".join(f"\n{root/name}" for name in entries)]
            expected = [{"role": "user", "content": "search project"},
                        {"role": "assistant", "content": "", "reasoning_content": "checking", "tool_calls": [
                            {"id": f"call_{i}", "type": "function",
                             "function": {"name": name, "arguments": json.dumps(args)}}
                            for i, (name, args) in enumerate(batch)]}]
            expected += [{"role": "tool", "tool_call_id": f"call_{i}", "content": text}
                         for i, text in enumerate(results)]
            assert request["messages"] == expected, request["messages"]
            os.write(master, b"/quit\r")
            assert child.wait(timeout=3) == 0


def exercise_background(server, config, terminal):
    from pathlib import Path
    server.requests.clear()
    work = config.parent / "work"
    calls = [
        ("shell", {"command": r"(until test -e release-job; do sleep .05; done; printf '\033[31mlate-output\033[m\n'; exit 9) & "
                              "echo $! > pipe.pid; echo launcher"}),
        ("shell", {"command": "nohup sleep 30 > job.log 2>&1 & echo $! > sleep.pid; disown"}),
        ("shell", {"command": "setsid sleep 30 > detach.log 2>&1 & echo $! > separate.pid"}),
        ("shell", {"command": "setsid sleep 30 & echo $! > expired.pid; wait", "timeout_seconds": 1}),
        ("shell", {"command": "kill -0 $(cat pipe.pid sleep.pid separate.pid) && echo alive"}),
    ]
    server.script = [(calls, 100, 10, 3, "stop"), ("batch finished", 800, 10, 3, "stop")]
    def pid_path(filename):
        return Path("/proc") / (work / filename).read_text().strip()

    with terminal(str(config.parent), 140) as (master, child, wait_for, _):
        os.write(master, b"/approve off\rtest jobs\r")
        output = wait_for(b"Context 807/1048576", timeout=5)
        assert b"Background PID" in output and b"Background 3" in output
        assert b"Shell  0:00 / 0:01" in output
        assert not pid_path("expired.pid").exists()
        results = [m["content"] for m in server.requests[-1]["messages"] if m["role"] == "tool"]
        assert results[0] == "OK shell exit=0\nlauncher\n"
        assert results[3].startswith("ERROR shell timed out after 1s.")
        assert results[4] == "OK shell exit=0\nalive\n"
        os.write(master, b"!sleep 30 & echo $! > local.pid; echo local-launch\r")
        wait_for(b"LOCAL  OK shell exit=0")
        os.write(master, b"!sleep 30\r")
        wait_for(b"Shell  0:01    Background 4    sleep 30")
        os.write(master, b"\033[27u")
        wait_for(b"Cancelled")
        assert all(pid_path(f).exists() for f in ("local.pid", "sleep.pid", "separate.pid"))
        (work / "release-job").touch()
        output = wait_for(b"exit=9 after")
        assert b"late-output" in output and not pid_path("pipe.pid").exists()
        os.write(master, b"next\r")
        wait_for(b"Context 71/1048576")
        assert [m["content"] for m in server.requests[-1]["messages"] if m["role"] == "tool"] == results
        os.write(master, b"/quit\r")
        assert child.wait(timeout=3) == 0
        assert all(not pid_path(f).exists() for f in ("local.pid", "sleep.pid", "separate.pid"))
    log = max((config / "history").glob("*.jsonl")).read_text()
    assert 'Background PID' in log and 'late-output' in log and 'local-launch' not in log
    assert any(event["type"] == "output" and "late-output\n" in event["text"] and "\033" not in event["text"]
               for event in map(json.loads, log.splitlines()))


def exercise_shell(server, config, terminal):
    from pathlib import Path
    server.requests.clear()
    # GNU timeout creates its own process group. It and its child must both exit.
    nested = "timeout 20 bash -c 'echo $$ > nested.pid; echo progress; sleep 15'; echo finished"
    calls = [("shell", args) for args in (
        {"command": "printf failure >&2; (exit 7) | tail -1"},
        {"command": "echo $TERM $NO_COLOR | cat"},
        {"command": "exit 126"},
        {"command": "missing_keebcode_program"},
        {"command": "echo invalid", "timeout_seconds": 0},
        {"command": "echo invalid", "timeout_seconds": 1.5},
        {"command": nested, "timeout_seconds": 1},
        {"command": "sleep 0.05; echo complete", "timeout_seconds": 2},
    )]
    server.script = [(calls, 100, 10, 3, "stop"), ("shell results", 800, 10, 3, "stop")]
    with terminal(str(config.parent), 140) as (master, child, wait_for, _):
        os.write(master, b"/approve off\rshell test\r")
        output = wait_for(b"Context 807/1048576", timeout=6)
        assert b"[timeout 1s]" in output and b"ERROR shell timed out after 1s." in output
        schema, = server.requests[0]["tools"]
        assert schema["function"] == {
            "name": "shell",
            "description": "Run noninteractive Bash with pipefail. No timeout unless timeout_seconds is set. Use write or edit for file changes.",
            "parameters": {"type": "object", "properties": {
                "command": {"type": "string"}, "timeout_seconds": {"type": "integer"}}, "required": ["command"]}}
        results = [m["content"] for m in server.requests[-1]["messages"] if m["role"] == "tool"]
        assert results[0] == "ERROR shell exit=7\nfailure", results
        assert results[1] == "OK shell exit=0\ndumb 1\n"
        assert results[2].startswith("ERROR shell exit=126 Command not executable.")
        assert results[3].startswith("ERROR shell exit=127 Command unavailable.")
        assert results[4] == results[5] == "ERROR shell timeout_seconds must be a positive integer."
        assert results[6] == "ERROR shell timed out after 1s.\nprogress\n", results
        assert results[7] == "OK shell exit=0\ncomplete\n"
        pid_file = config.parent / "work/nested.pid"
        def check_stopped():
            state = Path("/proc", pid_file.read_text().strip(), "status")
            assert not state.exists(), state.read_text()
        check_stopped()
        pid_file.unlink()
        cancelling = nested.replace("echo progress", "echo cancel-running-child")
        os.write(master, f"!{cancelling}\r".encode())
        wait_for(b"  cancel-running-child\033[K")
        os.write(master, b"\033[27u")
        wait_for(b"Cancelled")
        check_stopped()
        os.write(master, b"/quit\r")
        assert child.wait(timeout=3) == 0


def exercise_activity(server, config, terminal):
    (config / "config" / "settings.toml").write_text('[tools]\nenabled = ["shell"]\n')
    server.requests.clear()
    server.script = [
        ("ready", 1408, 4, 3, "stop"),
        ([("shell", {"command": "echo started; sleep 0.35"})], 1500, 100, 90, "stop"),
        ("complete", 16049, 746, 1, "stop"),
        ([("shell", {"command": "sleep 10"})], 17000, 40, 30, "stop"),
    ]
    with terminal(str(config.parent), 145) as (master, child, wait_for, _):
        os.write(master, b"/approve off\rprepare\r")
        wait_for(b"Context 1409/1048576")
        server.hold_tool = True
        server.started.clear()
        server.release.clear()
        os.write(master, b"run\r")
        assert server.started.wait(3)
        preparing = wait_for(b"Preparing tool")
        if b"echo started" not in preparing:
            preparing += wait_for(b"echo started")
        assert b"Preparing  shell" in preparing and b"TOOL  shell" not in preparing
        assert b"Executing" in preparing
        assert len(server.requests) == 2
        first = wait_for(b"\0338")
        second = wait_for(b"\0338")
        assert first.split(b"\0338")[0][-3:] != second.split(b"\0338")[0][-3:]
        assert b"TOOL  shell" not in first + second
        server.hold_tool = False
        server.release.set()
        running = wait_for(b"Received 104   Context ~")
        assert b"Running   Esc" in running and b"Executing" in running
        done = wait_for(b"Context 16794/1048576")
        assert b"  Execute " in done and b"Sent 18957   Received 850" in done
        counts = [int(n) for n in re.findall(rb"Context ~?(\d+)/", running + done)]
        assert counts and min(counts) > 1409, counts
        assert server.requests[-1]["messages"][-1]["content"].endswith("started\n")

        os.write(master, b"cancel this\r")
        wait_for(b"Received 890   Context ~")
        os.write(master, b"\033[27u")
        stopped = wait_for(b"Context retained.")
        assert b"  Execute " in stopped and b"Cancelled" in stopped
        assert len(server.requests) == 4

        # A completed stream with reasoning only is different from a length stop.
        server.script = [
            ([("shell", {"command": "echo done"})], 17000, 40, 30, "stop"),
            ("", 18000, 8, 7, "stop"),
        ]
        os.write(master, b"empty continuation\r")
        wait_for(b"Server stopped after reasoning without an answer or tool call.")
        os.write(master, b"/context\r")
        wait_for(b"2 complete turns")
        assert len(server.requests) == 6
        os.write(master, b"/quit\r")
        assert child.wait(timeout=3) == 0


def exercise_long_turn(server, config, terminal):
    (config / "config" / "settings.toml").write_text('[tools]\nenabled = ["list"]\n')
    server.requests.clear()
    server.script = [([("list", {"path": "tree/inner", "offset": i - 1})], 100*i, 10, 3, "stop")
                     for i in range(1, 21)]
    server.script += [("finished", 2100, 10, 3, "stop"), ("next", 2200, 10, 3, "stop")]
    with terminal(str(config.parent), 140) as (master, child, wait_for, _):
        os.write(master, b"long turn\r")
        wait_for(b"Context 2107/1048576", timeout=6)
        os.write(master, b"check history\r")
        wait_for(b"Context 2207/1048576")
        messages = server.requests[-1]["messages"]
        assert len([m for m in messages if m["role"] == "tool"]) == 20
        assert messages[-2] == {"role": "assistant", "content": "finished", "reasoning_content": "checking"}
        os.write(master, b"/quit\r")
        assert child.wait(timeout=3) == 0


def exercise_pages(server, config, work, terminal):
    models = config / "config" / "models.toml"
    models.write_text(models.read_text().replace("context = 32768", "context = 1048576"))
    settings = config / "config" / "settings.toml"
    settings.write_text(settings.read_text().replace("max_result_bytes = 512", "max_result_bytes = 131072")
                        .replace('"find","shell"', '"find"'))
    server.requests.clear()
    path = {"path": "large.txt"}
    content = "🌍" * 34000 + "\nlast\n"
    (work / "large.txt").write_text(content)
    first_size = (131072 - 160 - len(path["path"])) // 4 * 4
    batches = [
        [("read", path)],
        [("read", {**path, "byte_offset": first_size}),
         ("write", {**path, "content": "temporary"})],
        [("write", {**path, "content": "new\nrow\nrow\n"}),
         ("shell", {"command": "touch unexpected"})],
        [("read", {**path, "start": 2, "lines": 1}), ("read", {**path, "lines": 0})],
        [("edit", {**path, "old": "row", "new": "X"})],
        "page tests done"
    ]
    server.script = [(r, 1000*i, 10, 3, "stop") for i, r in enumerate(batches, 1)]
    with terminal(str(config.parent), 140) as (master, child, wait_for, _):
        os.write(master, b"read large pages\r")
        wait_for(b"Context 6007/1048576")
        results = [m["content"] for m in server.requests[-1]["messages"] if m["role"] == "tool"]
        assert len(server.requests) == 6 and len(server.requests[0]["tools"]) == 5
        assert results[0].startswith(f"PARTIAL next_byte_offset={first_size} ")
        assert len(results[0].encode()) <= 131072
        assert results[0].split("\n", 1)[1] + results[1].split("\n", 1)[1] == content
        assert "OK updated" in results[2] and results[3].startswith("OK updated")
        assert "Tool unavailable" in results[4] and not (work / "unexpected").exists()
        assert results[5].endswith("lines 2-2\nrow\n") and "positive" in results[6]
        assert "Ambiguous" in results[7]
        assert (work / "large.txt").read_text() == "new\nrow\nrow\n"
        os.write(master, b"/quit\r")
        assert child.wait(timeout=3) == 0


def exercise_plan(server, config, work, terminal):
    settings = config / "config" / "settings.toml"
    enabled = ["read", "write", "edit", "search", "find", "shell", "list"]
    settings.write_text('[tools]\nenabled = ' + json.dumps(enabled) +
                        '\nmax_result_bytes = 512\n')
    folder = work / "tree"
    (folder / "inner").mkdir(parents=True)
    (folder / ".hidden").write_text("unchanged")
    (folder / "inner" / "deep").touch()
    names = [str(i) + "x" * 129 for i in range(4)]
    for name in names:
        (folder / name).touch()
    target = {"path": "tree/.hidden"}
    replies = [
        [("read", target)], "ready",
        [("list", {}), ("list", {"path": "tree"}), ("list", {"path": "tree", "offset": 4}),
         ("list", target), ("list", {"path": "../"}), ("list", {"path": "link"}),
         ("list", {"path": "tree", "offset": 7}), ("read", target)],
        [("shell", {"command": "touch unexpected"}),
         ("write", {"path": "unexpected", "content": "unsafe"}),
         ("edit", {**target, "old": "unchanged", "new": "unsafe"})],
        "plan complete", "execute restored", "no tools"
    ]
    server.requests.clear()
    server.script = [(r, 1000*i, 10, 3, "stop") for i, r in enumerate(replies, 1)]
    with terminal(str(config.parent), 140) as (master, child, wait_for, _):
        os.write(master, b"inspect file\r")
        wait_for(b"Context 2007/1048576")
        os.write(master, b"\033[Z")
        wait_for(b"Plan mode.")
        os.write(master, b"/reload\r")
        wait_for(b"Reloaded configuration")
        os.write(master, b"!echo private-local > manual.txt\r")
        wait_for(b"OK shell exit=0")
        assert (work / "manual.txt").read_text() == "private-local\n" and len(server.requests) == 2
        server.started.clear()
        server.release.clear()
        server.hold_thinking = True
        os.write(master, b"explore\r")
        assert server.started.wait(3)
        os.write(master, b"\033[Z")
        wait_for(b"before switching modes")
        server.hold_thinking = False
        server.release.set()
        output = wait_for(b"Context 5007/1048576")
        assert b"Tool unavailable" in output and b"  Plan " in output
        assert not (work / "unexpected").exists() and (folder / ".hidden").read_text() == "unchanged"
        requests = server.requests
        assert len(requests) == 5
        assert requests[2]["messages"] == requests[1]["messages"] + [
            {"role": "assistant", "content": "ready", "reasoning_content": "checking"},
            {"role": "user", "content": "explore"}]
        for request in requests[2:]:
            assert [t["function"]["name"] for t in request["tools"]] == ["read", "search", "find", "list"]
            assert "private-local" not in str(request)
        assert requests[2]["tools"][-1] == {"type": "function", "function": {
            "name": "list",
            "description": "List immediate workspace entries as absolute paths. Directories end in /. Default path is the workspace root.",
            "parameters": {"type": "object", "properties": {"path": {"type": "string"},
                                                            "offset": {"type": "integer"}}, "required": []}}}
        results = [m["content"] for m in requests[-1]["messages"] if m["role"] == "tool"][1:]
        assert str(folder) + "/" in results[0].splitlines() and str(folder / ".hidden") not in results[0]
        assert results[1].splitlines() == ["PARTIAL next_offset=4 entries=6", str(folder / "inner") + "/",
                                          str(folder / ".hidden"), *(str(folder / name) for name in names[:2])]
        assert results[2].splitlines() == ["OK entries=6", *(str(folder / name) for name in names[2:])]
        assert all(r.startswith("ERROR list") for r in results[3:7])
        assert results[7].endswith("unchanged") and len(results) == 11
        assert all("Tool unavailable" in r for r in results[8:])
        os.write(master, b"\033[9;2u")
        wait_for(b"Execute mode.")
        os.write(master, b"continue\r")
        wait_for(b"Context 6007/1048576")
        assert [t["function"]["name"] for t in requests[-1]["tools"]] == enabled
        assert requests[-1]["messages"] == requests[-2]["messages"] + [
            {"role": "assistant", "content": "plan complete", "reasoning_content": "checking"},
            {"role": "user", "content": "continue"}]
        settings.write_text('[tools]\nenabled = ["shell"]\n')
        os.write(master, b"\033[Z/new\r/reload\rcheck\r")
        wait_for(b"Context 7007/1048576")
        assert "tools" not in requests[-1] and requests[-1]["messages"] == [{"role": "user", "content": "check"}]
        os.write(master, b"/quit\r")
        assert child.wait(timeout=3) == 0
