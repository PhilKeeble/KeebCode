"""Check the interactive question tool and its exact continuation."""
import json
import os
from pathlib import Path
import shutil
import threading


def exercise_questions(server, home, terminal):
    root = Path(home) / "questions"
    config = root / ".keebcode" / "config"
    config.mkdir(parents=True)
    source = Path(home) / ".keebcode" / "config"
    shutil.copyfile(source / "models.toml", config / "models.toml")
    (config / "settings.toml").write_text(
        '[tools]\nenabled = ["ask_user","shell"]\n'
        '[history]\nenabled = true\nflush_interval_ms = 1\n')
    server.requests.clear()
    question = "Which file should I edit?\nPlease use the path from your project."
    server.script = [
        ([("ask_user", {"question": question})], 90, 5, 2, "tool_calls"),
        ("Understood.", 120, 5, 2, "stop"),
        ([("ask_user", {"question": "Second?"}),
          ("shell", {"command": "echo must-not-run > danger.txt"})], 90, 5, 2, "tool_calls"),
        ("Batch rejected.", 120, 5, 2, "stop"),
        ([("ask_user", {"question": "Cancelled?"})], 90, 5, 2, "tool_calls"),
        ("New turn.", 120, 5, 2, "stop"),
    ]
    with terminal(str(root), 80, rows=24) as (master, child, wait_for, _):
        def submit(text):
            os.write(master, text.encode() + b"\r")

        submit("Do the first task")
        shown = wait_for(b"Please use the path from your project.")
        assert b"? Which file should I edit?" in shown
        assert b"38;2;255;140;186m  ? Which file should I edit?" in shown
        assert len(server.requests) == 1
        submit("/approve off")
        wait_for(b"Shell auto")
        assert len(server.requests) == 1
        submit("/approve on")
        wait_for(b"Shell approval on")
        answer = "Use src/main.cpp\nKeep the name\nUse the current style\nThen continue"
        os.write(master, b"Use src/main.cpp\033[13;2uKeep the name\033[13;2u"
                         b"Use the current style\033[13;2uThen continue")
        expanded = wait_for(b"Then continue")
        assert b"Use src/main.cpp" in expanded and b"Keep the name" in expanded
        os.write(master, b"\r")
        wait_for(b"Understood.")
        assert server.requests[1]["messages"] == [
            {"role": "user", "content": "Do the first task"},
            {"role": "assistant", "content": "", "reasoning_content": "checking",
             "tool_calls": [{"id": "call_0", "type": "function", "function": {
                 "name": "ask_user", "arguments": json.dumps({"question": question})}}]},
            {"role": "tool", "tool_call_id": "call_0", "content":
             json.dumps({"answer": answer, "status": "answered"}, separators=(",", ":")).replace("\\n", "\\u000a")},
        ]
        assert len(server.requests[0]["tools"]) == 2
        assert server.requests[0]["tools"][0]["function"] == {
            "name": "ask_user",
            "description": "Ask the user one clarifying question and pause until they answer. Use when an answer is needed to continue.",
            "parameters": {"type": "object", "properties": {"question": {"type": "string"}},
                           "required": ["question"]},
        }
        submit("Try a mixed batch")
        wait_for(b"Batch rejected.")
        assert not (root / "work" / "danger.txt").exists()
        results = [m for m in server.requests[3]["messages"] if m["role"] == "tool"][-2:]
        assert len(results) == 2 and all("must be the only call" in m["content"] for m in results), results
        submit("Ask again")
        wait_for(b"? Cancelled?")
        os.write(master, b"\033[27u")
        wait_for(b"Context retained")
        submit("After cancel")
        wait_for(b"New turn.")
        assert "Cancelled?" not in json.dumps(server.requests[-1]["messages"])

        # A question can take over the input while a queued message is being edited.
        server.started = threading.Event()
        server.release = threading.Event()
        server.hold_thinking = True
        server.script = [
            ([("ask_user", {"question": "Which colour?"})], 140, 5, 2, "tool_calls"),
            ("Colour confirmed.", 180, 5, 2, "stop"),
            ("Queue received.", 200, 5, 2, "stop"),
        ]
        submit("Pick a colour")
        assert server.started.wait(3)
        submit("next task")
        os.write(master, b"local draft\033[A\001edited task")
        wait_for(b"edited task")
        server.hold_thinking = False
        server.release.set()
        wait_for(b"? Which colour?")
        os.write(master, b"blue\033[A\r")
        wait_for(b"Esc send original")
        assert server.requests[-1]["messages"][-1] == {
            "role": "tool", "tool_call_id": "call_0", "content": '{"answer":"blue","status":"answered"}'}
        os.write(master, b"\r")
        restored = wait_for(b"Queue received.")
        assert b"local draft" in restored
        assert server.requests[-1]["messages"][-1] == {"role": "user", "content": "edited task"}

    resume = Path(home) / "question_resume"
    resumed_config = resume / ".keebcode" / "config"
    resumed_config.mkdir(parents=True)
    shutil.copyfile(config / "models.toml", resumed_config / "models.toml")
    shutil.copyfile(config / "settings.toml", resumed_config / "settings.toml")
    server.requests.clear()
    server.script = [
        ([("ask_user", {"question": "Resume this question?"})], 90, 5, 2, "tool_calls"),
        ("Resumed answer.", 120, 5, 2, "stop"),
    ]
    with terminal(str(resume), 80) as (master, child, wait_for, _):
        os.write(master, b"save a question\r")
        wait_for(b"? Resume this question?")
        os.write(master, b"\004")
        assert child.wait(timeout=3) == 0
    assert len(server.requests) == 1
    with terminal(str(resume), 80) as (master, child, wait_for, _):
        os.write(master, b"/history\r")
        wait_for(b"Project history")
        os.write(master, b"r")
        wait_for(b"? Resume this question?")
        assert len(server.requests) == 1
        os.write(master, b"Yes\r")
        wait_for(b"Resumed answer.")
        assert server.requests[1]["messages"][-1] == {
            "role": "tool", "tool_call_id": "call_0",
            "content": json.dumps({"answer": "Yes", "status": "answered"}, separators=(",", ":")),
        }

    protected_inputs(server, Path(home) / "protected_inputs", terminal)


def protected_inputs(server, root, terminal):
    config = root / ".keebcode" / "config"
    config.mkdir(parents=True)
    (config / "models.toml").write_text(
        '[general]\nmodel = "test"\n[test]\nmodel = "fixture"\n'
        f'endpoint = "http://127.0.0.1:{server.server_port}/v1"\n'
        'context = 4096\nmax_tokens = 128\n')
    settings = config / "settings.toml"
    settings.write_text(
        '[tools]\nenabled = ["ask_user"]\n[history]\nenabled = true\n'
        '[compaction]\nkeep_recent_percent = 0\n[prompts]\ncompaction = "fixture summary"\n')
    server.requests.clear()
    server.wire.clear()
    question = "Which file?"
    server.script = [
        ("INITIAL_REPLY", 500, 10, 3, "stop"),
        ([("ask_user", {"question": question})], 700, 10, 3, "tool_calls"),
        ("FILE_CHOSEN", 880, 10, 3, "stop"),
        ("handoff one", 990, 10, 3, "stop"),
        ("FOLLOWUP_REPLY", 650, 10, 3, "stop"),
        ("handoff two", 780, 10, 3, "stop"),
        ("COMPACTED_REPLY", 600, 10, 3, "stop"),
        ("AFTER_RESUME", 800, 10, 3, "stop"),
    ]

    def send(text, marker):
        os.write(master, text.encode() + b"\r")
        return wait(marker)

    def compact():
        send("/compact", b"A accept")
        os.write(master, b"a")
        wait(b"Compaction applied")
        assert "tools" not in server.requests[-1]

    def user(text):
        return {"role": "user", "content": text}

    def reply(text):
        return {"role": "assistant", "content": text, "reasoning_content": "checking"}

    task, follow = "Fix it", "Keep RAIL-728 verbatim"
    answer = " main.cpp  "
    pair = [
        {**reply(""), "tool_calls": [{"id": "call_0", "type": "function", "function": {
            "name": "ask_user", "arguments": json.dumps({"question": question})}}]},
        {"role": "tool", "tool_call_id": "call_0",
         "content": json.dumps({"answer": answer, "status": "answered"}, separators=(",", ":"))},
    ]
    prefix = [user(task), user(follow), *pair]
    prompt = user("fixture summary")
    with terminal(str(root), 160) as (master, child, wait, _):
        send(task, b"INITIAL_REPLY")
        send("/mark recorded correction", b"recorded correction")
        send(follow, b"? Which file?")
        send(answer, b"FILE_CHOSEN")
        compact()
        assert server.requests[3]["messages"] == [
            user(task), reply("INITIAL_REPLY"), user(follow), *pair, reply("FILE_CHOSEN"), prompt]
        send("/context", b"2 protected user messages (~16 tokens). 1 answered questions")
        # An identical follow-up is a second submission, not a duplicate to discard.
        send(follow, b"FOLLOWUP_REPLY")
        once = prefix + [{"role": "assistant", "content": "handoff one"}, user(follow)]
        assert server.requests[4]["messages"] == once
        compact()
        assert server.requests[5]["messages"] == once + [reply("FOLLOWUP_REPLY"), prompt]
        send("continue", b"COMPACTED_REPLY")
        twice = prefix + [user(follow), {"role": "assistant", "content": "handoff two"}, user("continue")]
        assert server.requests[6]["messages"] == twice
        os.write(master, b"/quit\r")
        assert child.wait(timeout=3) == 0

    log, = (root / ".keebcode" / "history").glob("*.jsonl")
    recorded = [json.loads(line) for line in log.read_bytes().splitlines()]
    # Removing the tool definition must not remove an answered exchange.
    settings.write_text(settings.read_text().replace('["ask_user"]', '[]'))
    with terminal(str(root), 3500, rows=40) as (master, child, wait, _):
        send("/history", b"Project history")
        send("", b"Request 7/7")
        os.write(master, b"\033OQ")
        wait(server.wire[6])
        os.write(master, b"\033[D")
        wait(server.wire[5])
        os.write(master, b"\033[27u")
        wait(b"R resume")
        os.write(master, b"r")
        wait(b"Session resumed.")
        assert len(server.requests) == 7
        send("again", b"AFTER_RESUME")
        assert "tools" not in server.requests[7]
        assert server.requests[7]["messages"] == twice + [reply("COMPACTED_REPLY"), user("again")]
        os.write(master, b"/quit\r")
        assert child.wait(timeout=3) == 0

    # Simulate a recording from before automatic input protection. Its F2
    # view used only the original task and a recorded correction. On resume
    # the actual user submissions and answered exchange can all be restored.
    for event in recorded:
        event.get("state", {}).pop("protect_user_inputs", None)
        if event["type"] == "mark":
            event["type"] = "pin"
    log.write_text("".join(json.dumps(event) + "\n" for event in recorded))
    correction = user("recorded correction")
    previous = [user(task), correction, *twice[-2:]]
    expected = json.dumps({**server.requests[6], "messages": previous},
                          sort_keys=True, separators=(",", ":")).encode()
    settings.write_text(settings.read_text().replace("[compaction]",
                        "[compaction]\ntrigger_percent = 1\nautomatic = true"))
    with terminal(str(root), 3500, rows=40) as (master, child, wait, _):
        send("/history", b"Project history")
        send("", b"Request 7/7")
        os.write(master, b"\033OQ")
        wait(expected)
        os.write(master, b"\033[27u")
        wait(b"R resume")
        os.write(master, b"r")
        wait(b"Context threshold reached. Use /compact")
        assert len(server.requests) == 8
        settings.write_text(settings.read_text().replace("trigger_percent = 1", "trigger_percent = 95"))
        send("/reload", b"Reloaded configuration")
        server.script = [("OLD_RESUMED", 810, 10, 3, "stop")]
        send("again", b"OLD_RESUMED")
        assert server.requests[-1]["messages"] == [
            twice[0], correction, *twice[1:], reply("COMPACTED_REPLY"), user("again")]
        os.write(master, b"/quit\r")
        assert child.wait(timeout=3) == 0
