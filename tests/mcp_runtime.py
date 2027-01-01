"""Exercise the packaged Zword MCP server through the real TUI and chat loop."""
import os
import json
from pathlib import Path
import shutil
import tempfile

from loopback import chat_server, terminal


def check(home, server):
    config = home / ".keebcode" / "config"
    config.mkdir(parents=True)
    (config / "models.toml").write_text(
        '[general]\nmodel = "test"\n'
        f'[test]\nendpoint = "http://127.0.0.1:{server.server_port}/v1"\n'
        'model = "fixture"\ncontext = 1048576\nmax_tokens = 128\n')
    (config / "settings.toml").write_text(
        '[tools]\nenabled = ["shell","list","find","search","web_search","web_fetch"]\n[history]\nenabled = true\n')
    path_probe = Path.cwd() / "zword-path-probe.txt"
    path_probe.write_text("zword-path-marker\n")
    binary_probe = Path.cwd() / "zword-import-probe"
    shutil.copyfile("/bin/true", binary_probe)
    server.script = [
        ("BASELINE_DONE", 25, 4, 3, "stop"),
        ([("zword_list_store", {})], 95000, 12, 4, "stop"),
        ("MCP_DONE", 96000, 4, 3, "stop"),
        ([("zword_discover_tools", {"name": "read_native_bytes"})], 95000, 12, 4, "stop"),
        ("DISCOVERY_DONE", 96000, 4, 3, "stop"),
        ([("zword_invoke_tool", {"name": "read_symbols",
                                 "arguments": {"path": str(binary_probe), "limit": 1}})],
         95000, 12, 4, "stop"),
        ("INVOKE_DONE", 96000, 4, 3, "stop"),
        ([("list", {}), ("find", {"pattern": path_probe.name}),
          ("search", {"query": "zword-path-marker", "path": str(path_probe)})],
         96000, 4, 3, "stop"),
        ("PATHS_DONE", 96000, 4, 3, "stop"),
        ([("shell", {"command": "touch zword-shell-should-not-run"})], 96000, 4, 3, "stop"),
        ("SHELL_BLOCKED_DONE", 96000, 4, 3, "stop"),
        ("DISABLED_DONE", 40, 4, 3, "stop"),
        ("RESUMED_DONE", 97000, 4, 3, "stop"),
    ]
    with terminal(str(home), 140, work=Path.cwd()) as (master, child, wait_for, _):
        os.write(master, b"baseline\r")
        wait_for(b"BASELINE_DONE")
        assert not any(tool["function"]["name"].startswith("zword_")
                       for tool in server.requests[0]["tools"])
        os.write(master, b"/zword\r")
        wait_for(b"Zword MCP active: 22 tools", timeout=15)
        os.write(master, b"!printf local-zword > zword-local.txt\r")
        wait_for(b"OK shell exit=0")
        assert (Path.cwd() / "zword-local.txt").read_text() == "local-zword"
        assert len(server.requests) == 1
        os.write(master, b"use zword\r")
        wait_for(b"MCP_DONE", timeout=15)
        request = server.requests[1]
        tools = [tool["function"]["name"] for tool in request["tools"]]
        assert len(tools) == 27 and "zword_list_store" in tools and "shell" not in tools, (len(tools), tools)
        assert {"list", "find", "search", "web_search", "web_fetch"} <= set(tools)
        assert {"zword_discover_tools", "zword_invoke_tool", "zword_invoke_read_tool"} <= set(tools)
        assert "zword_read_native_bytes" not in tools and "zword_read_symbols" not in tools
        result = [message["content"] for message in server.requests[2]["messages"]
                  if message["role"] == "tool"]
        assert len(result) == 1 and result[0].startswith("OK ") and '"binaries":[]' in result[0], result
        os.write(master, b"discover bytes\r")
        wait_for(b"DISCOVERY_DONE", timeout=15)
        result = [message["content"] for message in server.requests[4]["messages"]
                  if message["role"] == "tool"]
        assert result and result[-1].startswith("OK ") and 'read_native_bytes' in result[-1], result[-1:]
        os.write(master, b"invoke symbols\r")
        wait_for(b"INVOKE_DONE", timeout=15)
        result = [message["content"] for message in server.requests[6]["messages"]
                  if message["role"] == "tool"]
        assert result and result[-1].startswith("OK ") and '"binary_id"' in result[-1], result[-1:]
        os.write(master, b"locate path\r")
        wait_for(b"PATHS_DONE", timeout=15)
        assert all(tool["function"]["name"] != "shell" for tool in server.requests[7]["tools"])
        paths = [message["content"] for message in server.requests[8]["messages"]
                 if message["role"] == "tool"][-3:]
        assert len(paths) == 3 and all(str(path_probe) in item for item in paths), paths
        os.write(master, b"try shell\r")
        wait_for(b"SHELL_BLOCKED_DONE", timeout=15)
        assert all(tool["function"]["name"] != "shell" for tool in server.requests[9]["tools"])
        result = [message["content"] for message in server.requests[10]["messages"]
                  if message["role"] == "tool"]
        assert result and "Tool unavailable" in result[-1]
        assert not (Path.cwd() / "zword-shell-should-not-run").exists()
        os.write(master, b"/zword\r")
        wait_for(b"Zword MCP disabled")
        os.write(master, b"after disable\r")
        wait_for(b"DISABLED_DONE")
        disabled_tools = [tool["function"]["name"] for tool in server.requests[11]["tools"]]
        assert disabled_tools == ["shell", "list", "find", "search", "web_search", "web_fetch"], disabled_tools
        os.write(master, b"/zword\r")
        wait_for(b"Zword MCP active: 22 tools", timeout=15)
        os.write(master, b"/quit\r")
        assert child.wait(timeout=3) == 0
    with terminal(str(home), 140, work=Path.cwd()) as (master, child, wait_for, _):
        os.write(master, b"/history\r")
        wait_for(b"Project history")
        os.write(master, b"r")
        wait_for(b"Session resumed")
        wait_for(b"Execute + Zword", timeout=15)
        os.write(master, b"after resume\r")
        wait_for(b"RESUMED_DONE", timeout=15)
        resumed_tools = [tool["function"]["name"] for tool in server.requests[12]["tools"]]
        assert "zword_list_store" in resumed_tools and "shell" not in resumed_tools
        os.write(master, b"/quit\r")
        assert child.wait(timeout=3) == 0
    logs = list((home / ".keebcode" / "history").glob("*.jsonl"))
    assert len(logs) == 1, logs
    events = [json.loads(line) for line in logs[0].read_text().splitlines()]
    assert any(event["type"] == "session_resume" for event in events)
    assert any(event.get("state", {}).get("zword_mcp") for event in events)
    saved_path = os.environ["PATH"]
    try:
        os.environ["PATH"] = "/usr/bin:/bin"
        with terminal(str(home), 140, work=Path.cwd()) as (master, child, wait_for, _):
            os.write(master, b"/zword\r")
            wait_for(b"Zword MCP failed: Start zword-mcp", timeout=10)
            os.write(master, b"/quit\r")
            assert child.wait(timeout=3) == 0
    finally:
        os.environ["PATH"] = saved_path
        path_probe.unlink(missing_ok=True)
        binary_probe.unlink(missing_ok=True)
        (Path.cwd() / "zword-local.txt").unlink(missing_ok=True)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(dir=Path.cwd()) as directory, chat_server() as fixture:
        check(Path(directory), fixture)
