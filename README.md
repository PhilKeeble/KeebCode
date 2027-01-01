# KeebCode

Docker-first C++20 coding agent. See [overview.md](overview.md) for design and [plan.md](plan.md) for verification status.

## Set up model profiles

On a fresh checkout, run this once from the repository root before launching KeebCode.

```powershell
if (-not (Test-Path -LiteralPath .keebcode/config/models.toml)) {
    Copy-Item -LiteralPath .keebcode/config/models.example.toml -Destination .keebcode/config/models.toml
}
```

Edit endpoints and API keys in the local `models.toml`. Git ignores that file. Keep [models.example.toml](.keebcode/config/models.example.toml) safe to share by using placeholders for keys.

## Build the Ubuntu image

Use Docker Desktop with Linux containers. One [Dockerfile](Dockerfile) based on pinned Ubuntu 26.04 installs the agent's tools and the distro libcurl/OpenSSL packages, calls [build-linux.sh](scripts/build-linux.sh) to compile and test KeebCode, then creates `keebcode:dev`. The first build downloads Ubuntu packages and the checksum-verified [Zword 0.2.4](https://github.com/sai2fast/zword/releases/tag/v0.2.4) Linux CLI and MCP server. The KeebCode compilation and tests run without network access. No config, skills or history enter the image.

```powershell
cd C:\Tools\KeebCode
docker compose build
docker image inspect keebcode:dev --format '{{.Id}}'
```

Rebuild explicitly after source changes. The launcher uses an existing local `keebcode:dev` image and builds it only if absent. Save and load that image for offline VMs. The executable links to libraries inside the image; the image is the complete Linux deliverable.

If startup reports `Unknown tool read_skill` after a source update, run `docker compose build keebcode` in this repository on the host, then relaunch. Building `bin/keebcode` inside an existing container leaves the launcher’s image unchanged.

The image contains the final executable at `/opt/keebcode/bin/keebcode`. Docker builds keep CMake intermediates in a build cache. The Linux executable stays inside the image; Docker does not write `bin/keebcode` into this Windows checkout.

## Host interfaces

Shared contracts in `src/host/` cover outbound HTTP, shell processes, terminal I/O, file publication and versioning, locked history writing, the user configuration location and the `/remote` listener. Linux and Windows implementations live in `src/platform/linux/` and `src/platform/windows/`. The remote HTTP request parser, provider requests, SSE decoder, context, tools and UI stay shared. CMake selects one OS backend at build time. macOS still needs its platform adapters. See [the architecture](overview.md#shared-host-interfaces).

The outbound HTTP contract handles HTTP and HTTPS, request headers, streaming response chunks, status and cancellation. Chat, model probing and the optional web tools use Ubuntu's libcurl or native WinHTTP. The `/remote` listener is an inbound HTTP server and has its own contract.

## Native Windows

From a trusted project folder, run `C:\Tools\KeebCode\keebcode.ps1 --windows`. The launcher calls [build-windows.ps1](scripts/build-windows.ps1) to compile only KeebCode with Visual Studio's MSVC, CMake and Ninja. CMake intermediates stay under `.build/windows`; the executable is `bin/keebcode.exe`. Routine launches disable CTest and do not search for Python; the separate offline Windows tests use Python for their local HTTP fixture. On every native launch, the launcher replaces `%USERPROFILE%\.keebcode\config\models.toml`, `settings.toml` and `SYSTEM.md` from this repository. If the optional `SYSTEM.md` is absent here, the launcher removes its native copy. It mirrors the repository's `.keebcode/skills`, removing native skill files absent here. It copies missing history without replacing existing records. `--windows --version`, `--windows --probe` and `--windows --remote` are available. A native launch has no Docker isolation, and Execute uses noninteractive PowerShell for shell calls. Windows outbound HTTP and HTTPS use WinHTTP; the remote listener uses Winsock.

MinGW-w64 remains in the Docker image for cross compiling Windows-targeted projects. It is not the compiler for the native KeebCode build. macOS support is planned.

## Start from a trusted folder

With Docker Desktop running Linux containers, use PowerShell from the project directory you want mounted. The launcher uses the local image and builds it only when missing. Building on a new machine needs package access; loading a saved `keebcode:dev` image allows an offline launch. Neither path contacts your model until you use a command that requests it.

```powershell
C:\Tools\KeebCode\keebcode.ps1 --probe
C:\Tools\KeebCode\keebcode.ps1 --smoke
C:\Tools\KeebCode\keebcode.ps1
```

- `--probe` requests the model list and checks the configured alias.
- `--smoke` checks the alias, then streams one user message, `Reply with OK.`, with at most 512 output tokens. It prints the request, deltas and reported usage. A short answer can have no reasoning. A length stop counts as an incomplete response.
- No arguments opens the fullscreen chat. It makes no inference request until you send text.
- `--remote` opens the same TUI with phone control enabled. See below.

The current directory mounts read/write at `/projects/<normalized-folder-name>`. The repository's `.keebcode` mounts read/write at `/root/.keebcode`. These are the only host mounts. No container privileges, host control sockets or published ports are needed. Use a dedicated trusted workspace. **Each model shell command needs approval by default.** Shell and direct file tools can modify both mounts. Direct file tools run without a prompt. Changes to either mount persist after container removal. Cancellation does not undo changes.

## Phone control on a trusted LAN

From the project directory, run `C:\Tools\KeebCode\keebcode.ps1 --remote`. Open `http://<Docker-host-LAN-IP>:8081/remote`, for example `http://192.168.4.63:8081/remote`. The launcher publishes `0.0.0.0:8081` only for this mode. Use `127.0.0.1` for a browser on the same PC.

**Anyone who can reach the address can read the unredacted session, browse project history and run shell commands.** HTTP is unencrypted and has no login. Use only on a trusted network. The Host and Origin checks restrict browser requests and provide no authentication. Keep port 8081 off the public internet. Ordinary launches publish no port.

The phone and terminal share one controller. You can send, queue, stop, change mode or thinking, choose models and skills, inspect requests, browse and resume sessions, and run commands. Scroll and unsent drafts are local to each screen. Finish or clear a terminal draft before sending chat from the phone. You can still change shell approval from either screen. A submitted `!` command and its output appear on both screens and stay out of model requests and history.

Type `/remote` in the TUI to stop the listener and close clients, or use Disconnect on the phone. The TUI can turn access back on with `/remote`. Docker keeps the port mapping until the container exits. An open browser tab can reconnect when access returns. Close remote tabs when finished. A normal launch requires restarting with `--remote` to publish the port.

## Personal and workspace instructions

Put your personal system prompt in [`.keebcode/config/SYSTEM.md`](.keebcode/config/SYSTEM.md) in this repository. It starts empty. Use the workspace root’s `AGENTS.md` for project instructions. KeebCode ignores nested instructions and workspace copies of `SYSTEM.md`.

At startup and on `/new`, KeebCode reads both files as UTF-8. Each nonempty file becomes a separate, verbatim system message. The order is `SYSTEM.md`, `AGENTS.md`, then selected skills. This order applies to chat, tool continuations, retries and compaction. An absent or zero-byte file adds no message and costs zero tokens. A read error stops startup or leaves the current session intact on `/new`.

The TUI shows each file’s estimated cost at startup and in `/context`. Press F2 to inspect the snapshots before sending or to see the latest request afterwards. The full text counts against the model window. KeebCode preserves it through `/reload`, model switches and compaction. Local history stores the snapshots once and restores them on resume, even if the files change or disappear. Use `/new` to pick up edits.

## Skills

Save each skill as a nonempty UTF-8 Markdown file, for example `.keebcode/skills/Review.md` in this repository. The repository's skills are mirrored into native Windows on every launch. Type `/skill`, press Enter, select with the arrow keys and press Enter again. The draft shows `[Review]`. Type your prompt and send. Repeat the picker to attach another skill or toggle a staged one off. Backspace at the beginning of an empty draft removes the last staged skill. F2 previews the staged text and token estimates.

Submitting activates each selected snapshot as a separate verbatim system message, after any personal and workspace instructions and before the conversation. Names and brackets are local. The skill remains active through tool calls, model changes, compaction and history resume. Editing or deleting its file does not change a saved snapshot. Use `/new` for a clean session.

For automatic discovery, start each file with a short metadata block. For example, `Review.md` could begin with the following lines.

```markdown
---
name: Review
description: Check a change for regressions and missing tests.
---
```

With `read_skill` enabled, KeebCode scans the leading metadata at startup, `/new`, `/reload` and resume. The name must match the filename stem. Keep the description on one line. The 16 KiB metadata budget applies only to the header. Files without valid headers remain available through the manual picker.

Ordinary requests include a sorted catalogue of names and descriptions after any selected skills. Use `/context` to see its estimated cost. Summary requests omit the catalogue and tool definitions. F2 in history shows the catalogue originally sent, even after edits.

The model can fetch the full current file by name. KeebCode returns it verbatim, including the header, in a single tool result. The usual tool byte limits and pagination do not apply. The file still takes space in the model window. If it cannot fit, KeebCode can compact older material or pause with the complete result retained locally. A larger model window may be necessary. A later summary can replace older tool exchanges. Use `/skill` to keep a snapshot active through compaction.

## Profiles and settings

Docker uses the local `.keebcode/config/models.toml` and [settings.toml](.keebcode/config/settings.toml). Edit them here and use `/reload` in a running session. Native Windows uses `%USERPROFILE%\.keebcode` with the same layout. The Windows launcher replaces those two home config files and mirrors skill files from this repository on every launch. Edit the repository copies to make a lasting change shared by both runtimes. The Docker launcher never reads the host home configuration.

Manage models in your local `models.toml`. Set `model = "glimmer"` under `[general]` to choose the startup and reload profile. Each other table is a profile. Its `model` is the exact server ID advertised by `/v1/models`. Use `/models` to switch profiles for this conversation. The picker lists configured profiles. It does not load weights or change the server's loaded model.

| Profile | Context | Max output | Thinking levels |
| --- | ---: | ---: | --- |
| glimmer (default) | 312,000 | Server limit | low, medium, high, xhigh |
| nemochonk | 1,048,576 | Server limit | low, high, max |
| orca | 1,000,000 | 128,000 | Auto |
| qwen | 1,048,576 | 131,072 | off, low, high, xhigh |
| qwenfn | 262,144 | 64,000 | off, low, medium, xhigh |

The `orca` profile uses `orca/orcacyber-ergo-1.0` at `https://api.orcarouter.ai/v1`. Replace its masked `api_key` in your local `models.toml`. Select it with `/models`. Switching profiles keeps the active conversation, so use `/new` first if you want to start fresh with the external provider.

The local profiles point to `http://192.168.4.63:8080/v1`. Model profiles can use an HTTP or HTTPS OpenAI-compatible endpoint. Add `api_key = "..."` to a profile to send `Authorization: Bearer <key>` for `/models` and `/chat/completions`. The key is plain text in the read/write mounted config and is available to shell commands inside the container. Set `stream_usage` to false if a backend rejects `stream_options`. The send check uses the latest active usage plus estimates for new text. Unmeasured messages are estimated at four UTF-8 bytes per token plus framing. No separate counting requests are made. Estimates can be high or low.

The TOML reader supports the example files' subset. Use simple table and key names, double-quoted strings, booleans, decimal numbers and single-line arrays of double-quoted strings. Multiline prompt blocks use triple double quotes on separate lines with literal contents. Dotted keys, dates and nested tables are unsupported.

The `glimmer` profile uses [Meta’s recommended Glimmer 1.5 settings](https://dev.meta.ai/docs/muse-glimmer/settings). It sends `temperature = 1.0`, `top_p = 0.95`, `top_k = 64` and top-level `reasoning_effort = "xhigh"`. Tab cycles through low, medium, high and xhigh. Glimmer always reasons, including during compaction.

The `nemochonk` profile selects the loaded `mistral-nemochonk` model on NInfer-all. It sends top-level `reasoning_effort = "max"` and `preserve_thinking = true`, plus [Mistral's recommended sampling](https://huggingface.co/mistralai/NemoChonk-Nano-95B-A7B-Preview): `temperature = 1.0`, `top_p = 1.0`, `min_p = 0.005`. Mistral gives no `top_k` recommendation, so that field is omitted. The reply cap remains with the server. The server's Mistral v15 template accepts low, high and max, renders separate system messages and tool exchanges, and retains reasoning from completed assistant replies when `preserve_thinking` is true. Retained reasoning increases context use on later requests by its actual token count. The native Windows launcher copies this repository's model profiles on every launch.

KeebCode offers nine default function schemas to NemoChonk in Execute and validates returned arguments before dispatch. The hosted model's advertised startup arguments did not include `--structured-output`, and KeebCode does not send `function.strict = true`. [NInfer-all's structured-output documentation](https://iamwavecut.github.io/ninfer-all/docs/structured-output.html) says strict tools constrain arguments to their JSON schemas when the server starts with that flag; without it, `strict: true` is advisory. An earlier check of the server template rendered seven definitions, a two-call batch and both results without generation. Constrained final JSON responses are a separate `response_format` feature and are not used for ordinary KeebCode chat.

Both Qwen profiles start at `xhigh` with `temperature = 0.7`. Tab selects a level via `chat_template_kwargs`. [Strata's Flash Next template](https://github.com/Niko1221/Strata/blob/main/terminal/serve/chat_template.jinja) maps high to xhigh. [Qwen4](https://github.com/Niko1221/Strata/blob/main/terminal/serve/qwen4_dialect.py) has a distinct high level.

## Session history

History is on by default. Under `[history]`, set `enabled = false` to disable recording and browsing. `flush_interval_ms` controls how often streamed text is written and defaults to 1,000 ms. Use /new before reloading a change to enabled. The first message or mark starts a log. Each conversation is a separate JSONL file under `.keebcode/history/`, named `<normalized-folder-name>-<timestamp>.jsonl`. The viewer lists files with the current workspace prefix. Name collisions can show another project's sessions. **Logs are unredacted and retained until you remove them.** They can contain credentials, source code and tool output. Local ! commands and their results are excluded.

Open `/history`, select a session with Up/Down and press Enter to view it. Scroll as in chat. Left/Right choose a request and F2 shows its exact JSON body, including historical tools and settings. Esc goes back. Press R from the list or transcript to continue in the original file. Browsing and resuming send no requests and rerun no actions.

Resume restores personal and workspace instructions, activated skills, accepted summaries, all submitted user messages, answered questions, queued messages, exposed reasoning and every recorded tool call with its result, including cancellation. The configured profile must still match the saved model and endpoint. The next message uses the currently enabled tool definitions. Partial replies, incomplete calls, marks and display diffs stay out of model context. A call that lost its result may have changed files. Inspect the workspace before continuing after a crash. Resume restores the conversation only. A new container has its own processes and temporary files.

For evaluation, each record has a sequence ID, UTC timestamp, turn and request number. Request events reference a saved options record and the preceding transcript instead of duplicating the context. Request endings include usage and estimate flags, latency to first output (including streamed tool calls) and first answer text in milliseconds (-1 if absent), total duration and finish reason. Tool results include status and duration.

A hard stop can lose buffered text. Viewing a damaged log never changes it. On explicit resume, KeebCode locks the log and saves an incomplete final record beside it as `.jsonl.partial` before removing just those bytes. Later recoveries use numbered backups. A valid record missing its final newline stays intact. Damage earlier in the file blocks resume.

## Build and test inside KeebCode

In Execute, the model can use the installed programs through its existing shell tool. They add no tool definitions or prompt text. In either mode, you can type these commands directly into the TUI.

```text
!python -m pytest -q
!python3 -m unittest discover
!cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Debug
!cmake --build build-linux && ctest --test-dir build-linux --output-on-failure
```

MinGW-w64 remains available in the container for projects with their own Windows cross-build instructions. Run resulting `.exe` files on Windows under your control; the container does not run them through Wine or a host bridge. The KeebCode executable inside Docker uses Linux platform adapters.

Compilers and tests use the disposable Linux `/tmp` directory. Pytest uses its normal output capture. Python bytecode caching is disabled. Build directories and project caches such as `.pytest_cache` in the workspace remain on the host.

The Ubuntu image includes Python 3 with unittest, pytest and pwntools, GCC/G++, CMake, CTest, Ninja, Make, Bash, GNU coreutils, findutils, grep, sed, gawk, diffutils, tar, gzip, xz, zip/unzip, Git, ripgrep, jq, curl and libcurl. For compiled code, use file, nm, objdump, readelf, addr2line, strings, c++filt and gcov. Use `strace` to see the system calls a Linux program makes when you launch it inside the container. For Windows binaries, use the `x86_64-w64-mingw32-` versions of objdump and nm.

For Linux debugging, GDB can launch your program and stop at breakpoints. The image sets `set disable-randomization off` in `/root/.gdbinit` so programs keep their normal address randomization. GDB's `-nx` skips that file. Use batch commands through the shell since it has no interactive debugger input.

Zword's CLI is on `PATH`. Try `zword inspect ./program` and `zword decompile ./program --entry --text`. It stores analysis in `.zword` under the current directory unless you pass `--store`.

Type `/zword` to start its MCP server and make its compact 22-tool catalog available to the model in Execute mode. Type `/zword` again to stop it. The TUI reports startup errors, and saved sessions reconnect when resumed. Zword keeps its analysis in `.zword` under the workspace and can open file paths within that workspace through `--import-root`. While Zword is connected, KeebCode omits the model `shell` tool and rejects a call to it; disabling Zword restores `shell` if it is enabled in settings. Your local `!` commands remain available. Each request with Zword active carries roughly 8,000–9,000 estimated tokens of Zword tool definitions, depending on the installed version. Common analysis tools are direct; specialist operations require `discover_tools` and `invoke_tool` or `invoke_read_tool`. Plan mode does not advertise these tools. Zword keeps debugger access and `patch_write` disabled without separate server options. For native Windows, provide `zword-mcp.exe` on `PATH` or in KeebCode's current directory; KeebCode does not install it on the host. The Docker image includes Zword 0.2.4, and the launch arguments also work with 0.2.2.

## Controls

| Input | Action |
| --- | --- |
| Enter | Send a message or queue it during an active turn |
| Shift+Enter | Newline if the terminal reports the modifier separately |
| Tab | Cycle configured thinking levels |
| Shift+Tab | Switch between Execute and Plan while idle |
| F2 | Toggle the latest outgoing request |
| / | Show local commands. Keep typing to filter them |
| Up / Down | Move through visible prompt lines or an open menu. Up on the first line enters the queue |
| Right | Complete the selected suggestion at the end of the input |
| Left drag | Select text in the transcript, inspector, history or input |
| Ctrl+A | Select the entire draft, including lines outside the prompt viewport |
| Backspace / Delete | Clear a selected draft, or remove one character |
| Ctrl+C or right-click | Copy the highlighted text and clear the selection |
| Ctrl+V | Paste through the terminal into the draft |
| Esc | Clear the selection, close inspection, dismiss suggestions, discard a queue edit or cancel generation |
| Mouse wheel / PageUp / PageDown | Scroll through the transcript or inspector |
| Right-hand scrollbar | Drag the lavender handle or click the track to jump. Return to the bottom to follow live output |
| End | Return to live output |
| /models | Open the profile picker. Up/Down moves, Enter selects and Esc cancels. Active context is retained. |
| /web | Toggle the web tools listed in `[tools].enabled` between turns. Both are on by default. |
| /zword | Start or stop the Zword MCP tools for this session |
| /approve | Toggle shell review at any time, including during a turn. Use `/approve on` or `/approve off` to set it explicitly |
| /reload, /context, /new | Reload TOML, show usage or start a separate session |
| /history | View the current project's sessions and resume one |
| /mark TEXT | Add an amber local annotation, even while streaming |
| /compact | Generate a summary and open the review screen |
| !COMMAND | Run a local command inside the container. Try !pwd or !ls -la |
| /help | List commands and shortcuts |
| /exit, /quit | Quit KeebCode |

Press Enter to run the highlighted command. For a partially typed /new, /exit or /quit, the first Enter completes the name and the next runs it. The menu is local and costs no model tokens.

The active model appears at the top right. The bottom left shows **Execute** or **Plan** when idle. While busy, it shows a spinner with **Executing** or **Planning**. The header changes to **Preparing tool** when the model starts streaming tool arguments and **Running** when the tool runs. The bottom right shows the thinking level. **Thinking auto** means the server chooses its default until you select a level.

The centered footer shows cumulative **Sent** and **Received** token counts for this conversation. Sent includes the history sent again with each tool continuation. Received includes reasoning. **Context** shows the active conversation against the configured window, including completed reasoning that will be replayed. It tracks streamed arguments and completed tool results through the current turn. Cancelling keeps submitted messages and recorded tool exchanges in Context. The client uses server counts when available and marks estimates with `~`, including while streaming. Changing profiles retains totals. `/new` resets them. On narrow screens the counters move to the row above the mode and thinking level.

Drag directly in KeebCode. Wheel scrolling during a drag extends the selection. After release the highlight follows the text, even if it scrolls out of view. Resizing the terminal width clears the selection. Copy keeps real line breaks and omits visual wrapping, padding and colors. Ctrl+C and right-click do nothing without a selection. Use /quit to exit.

After Ctrl+A, typing or pasting replaces the selected draft. Esc clears the selection and keeps the draft. Copy requires a terminal that accepts OSC 52 clipboard writes. KeebCode never reads the host clipboard. Ctrl+V uses the terminal's paste binding. Multiline paste relies on bracketed paste support.

The PowerShell launcher requests Win32 input mode for interactive Windows Terminal sessions. This lets the terminal report Shift+Enter and Shift+Tab with their modifiers through Docker without a global keybinding. Other terminals use the modified-key protocol. If a terminal or intermediary sends only a plain carriage return for Shift+Enter, it is indistinguishable from Enter.

## Queued messages and loop protection

Press Enter during an active turn to queue a follow-up. The amber **Queued** area stays above the message box on the terminal and phone while thinking and replies continue uninterrupted. The terminal shows an ellipsis for long previews. The full text is available when editing.

In the terminal, press **Up** on the first line of the prompt to edit the newest queued message. Up and Down move through wrapped lines and between unchanged messages. Down past the newest one returns to your draft. Once you make a change, press **Enter** to save or **Esc** to discard the change. To remove a message, clear it with Ctrl+A and Backspace, then press Enter. Your draft and cursor position are preserved.

Delivery waits while you edit. If the turn finishes during the edit, leaving the editor releases the queue, including the original text if you pressed Esc. When the next request starts, **You / Sent from queue** appears once in pink with the saved messages in order, separated by a blank line. If the request cannot fit, the messages stay queued. Outside the editor, Esc cancels active work and leaves completed file changes in place. Queued messages can still start the next turn after cancellation.

After a manual interruption, KeebCode replays all exposed reasoning from the unfinished generation as an assistant message with empty content and its original `reasoning_content`, followed by your next message. Incomplete answer text and tool-call fragments stay local. If the full context cannot fit, the next message is held without truncation. Automatic loop interruptions omit only the looped generation's reasoning from model context.

The harness watches for repeated reasoning within a stream and across requests, and for identical read, MCP or error results repeated across tool calls. A detected pattern latches **Loop Detected** at the top center until `/new`, including after history resume. If repetition continues, KeebCode interrupts and retries once with all submitted messages, completed reasoning and completed tool exchanges. The interrupted generation's reasoning stays in local history for inspection but is omitted from model context; the retry adds no user message. If it loops again, KeebCode pauses for your input. Queued user messages take priority over the automatic retry. Manual cancellation still replays all exposed reasoning.

## Tools and commands

**Execute** is the startup mode and allows tools enabled in [settings.toml](.keebcode/config/settings.toml), except `shell` while Zword is connected. **Plan** allows the configured subset of `read`, `read_skill`, `search`, `find`, `list`, `ask_user`, `web_search` and `web_fetch`. It rejects `shell`, `write` and `edit` even if the model requests them. Switching keeps the conversation, including prior tool exchanges, and adds no prompt. Finish or cancel active work and resolve any summary review before switching. The selected mode survives /new, /reload and model changes.

**Web search and fetch are on by default** in both modes. Type `/web` between turns or tap **Web on** on the phone to turn them off for this session. Use the same control to turn them back on. The footer shows **+ Web** when at least one is active. Together their definitions cost about 155 tokens per ordinary chat request. Enabling Web sends no searches on its own.

To remove a tool across sessions, delete `"web_search"`, `"web_fetch"` or both from `enabled` under `[tools]` and run `/reload`. The `/web` command only toggles tools still listed. Fetch needs a URL returned by a search in the same conversation, even if you remove search afterward. For text-only chat, set `enabled = []`, run `/reload` and keep Zword off.

Your `/web` choice and previously returned links survive mode changes, `/reload`, compaction and history resume. Turning Web off leaves earlier exchanges in the conversation. `/new` clears the links and turns on the web tools still in your settings.

For a trial, ask the model to search for a C++ library function, fetch a result and quote the relevant declaration. F2 shows exactly what it received. Web requests use no model key or shell. Treat page content as untrusted. The tools send their results to the selected model and history records them unredacted when enabled.

Every search sends the model’s query to [DuckDuckGo HTML](https://html.duckduckgo.com/html/). If DuckDuckGo presents a CAPTCHA or returns HTTP 403 or 429, KeebCode shows a notice and sends the same query to Bing once. A short or empty list, an unrecognized page, a timeout or cancellation does not trigger Bing. The next search starts with DuckDuckGo again.

**Web settings** live in [settings.toml](.keebcode/config/settings.toml). Edit the existing sections and run `/reload` between turns. A failed reload keeps the previous settings.

```toml
[tools]
enabled = ["read", "read_skill", "write", "edit", "search", "find", "shell", "list", "ask_user", "web_search", "web_fetch"]
web_search_interval_seconds = 20

[web-search-headers]
User-Agent = "KeebCode/0.1"
# Accept = "text/html,application/xhtml+xml,*/*;q=0.8"
# Accept-Language = "en-GB,en;q=0.9"

[web-fetch-headers]
User-Agent = "KeebCode/0.1"
# Accept = "text/markdown, text/html;q=0.9, */*;q=0.1"
# Accept-Language = "en-GB,en;q=0.9"
```

`web_search_interval_seconds` sets the minimum time between search starts in this instance. Use a whole number of seconds, or `0` for no wait. The default is 20. The first search starts immediately. Subsequent calls, including those in the same batch, wait only for the time remaining since the previous search started, even if it failed. A reload applies the new interval to that same start time. Press Esc to cancel the wait. The timer survives `/new`, history resume and Web toggles. Bing fallback and page fetches start without another wait.

KeebCode passes each table to the HTTP client in file order. `[web-search-headers]` applies to DuckDuckGo and Bing. `[web-fetch-headers]` applies to every fetched URL, including continuations. Each table is independent. Removing a line removes that override. Model traffic uses its own headers.

With no explicit `Accept` under `[web-fetch-headers]`, an ordinary fetch requests Markdown first using the value in the commented example. A raw fetch uses the HTTP client's default. An explicit `Accept` applies to both modes. The client supplies the destination `Host` and protocol defaults. In Docker the defaults include `Accept: */*` and `Accept-Encoding: deflate, gzip, br, zstd`.

For native Windows, leave `Accept-Encoding` unset or use `identity`, `gzip`, `deflate` or `gzip, deflate`. [WinHTTP handles compression negotiation](https://learn.microsoft.com/en-us/windows/win32/winhttp/option-flags#winhttp_option_decompression) and can change how this header appears on the wire.

**Keep secrets out of both tables.** The settings file is tracked and every destination for a tool receives its headers. KeebCode reserves `Host`, `Content-Length` and `Transfer-Encoding` for the transport and rejects `Authorization`, `Proxy-Authorization` and `Cookie`. Each table accepts up to 100 distinct names (case-insensitive, up to 256 bytes each) and nonblank, single-line printable ASCII strings up to 16 KiB each. Use double quotes around names containing punctuation such as a dot.

KeebCode reads one results page from the responding engine and decodes wrapped links locally. The model receives up to 10 unique results in one list, capped at 8 KiB (about 2,048 estimated tokens) or the smaller tool budget. Descriptions use at most 240 UTF-8 bytes each. KeebCode marks cuts with `…` and shortens descriptions before dropping hits. Titles and URLs stay intact. Changes to either engine’s HTML can prevent extraction.

Fetch accepts exact HTTP(S) result URLs with ordinary DNS names on standard ports. Each call makes one GET and reports redirects as errors. KeebCode passes Markdown and other UTF-8 text through. For HTML it extracts the main text locally, retaining headings, paragraphs, list items, table rows and code blocks. It removes common menus, hidden elements, styles and scripts. A page that relies on JavaScript can be incomplete.

For source inspection or HTML over 4 MiB, ask the model to use `"raw": true`. This returns the original decoded UTF-8 response, including markup. A `PARTIAL` result gives the next byte offset in the chosen representation. Each continuation repeats the GET with the same mode, so changing the page or request headers can shift the boundary.

In the [documentation comparison](evals/web-search-20270101/report.md#readable-fetch-comparison), all eleven pages fit in one readable result at a 39,000-byte budget. Two fit as raw HTML.

**Shell approval starts on** at launch, on `/new` and when resuming another conversation. Use `/approve`, `/approve on` or `/approve off` even during streaming, tool execution or review. The setting changes immediately for upcoming model shell calls, including later calls in the same batch. A command already awaiting a decision still needs one. A running command continues. With approval off, the footer shows **Shell auto**. This local control never enters the message queue or model input. Text typed into a denial reason or summary guidance remains part of that field.

KeebCode shows the complete command and any timeout before each decision. Long commands wrap. Use the wheel or Page Up and Page Down to read them. Home returns to the command's start. Your unsent chat draft is set aside during review.

* Press **Y**, then **Enter** to run this call once. The timeout starts when the command runs.
* Press **N**, optionally type a reason, then **Enter** to deny this call. The model receives the denial and any reason as that call's tool result. The next call in the batch proceeds normally, with a fresh decision if approval is on.
* **Esc** backs out of a choice. At the initial prompt it cancels the turn.

On the phone, review the highlighted command and tap **Approve once** or **Deny**. Enter an optional denial reason before tapping **Deny**. Either screen can decide for the current call.

**Your own ! commands can change files in either mode.** Each command starts a fresh noninteractive Bash in the workspace with `pipefail`. Check individual commands with `!command -v NAME`. Local ! input and output stay out of model traffic and token totals.

| Tool | Behavior |
| --- | --- |
| read | UTF-8 text by path. Use `start` for the first line (1-based) and `lines` for the count. For a PARTIAL page, pass `next_byte_offset` back as `byte_offset` (zero-based) to continue. |
| read_skill | Read a listed skill by exact `name` in Plan or Execute. Returns the whole UTF-8 file in one result. |
| write | Create a file and missing parent directories, or overwrite an existing text file. |
| edit | Replace one unique exact string in the current file. An empty replacement deletes that text. |
| search | Find literal single-line text in source, scripts, configuration, documentation and logs. Returns absolute paths, line numbers and nearby lines. |
| web_search | With Web enabled, search DuckDuckGo for `query`, falling back to Bing if blocked. Return up to 10 distinct results in order with an `OK results=N` header and one JSON object per line containing the title, URL and description. |
| web_fetch | With Web enabled, GET a `url` returned by web_search in this session. Default to readable text. Set `raw` to true for source. For PARTIAL, keep the same mode and pass `next_byte_offset` as `byte_offset`. |
| find | Match file basenames with * and ?. Returns absolute file paths. Both find and search support a starting path and a match offset for paging. |
| list | Show immediate entries as absolute paths, including dotfiles, under an optional path. Defaults to the workspace root. Directories come first with a trailing slash. PARTIAL gives the next zero-based entry offset and total count. |
| shell | Review each command by default, then run Bash with `pipefail`. Stream combined stdout and stderr and show exit status. Optional positive integer `timeout_seconds` applies only to this call. |
| ask_user | Ask one clarifying question and wait for your response. The question appears in rose at the top of a taller input area; type below it and press Enter. Esc cancels the turn. Your answer becomes that call's tool result. |

Relative paths start in `/projects/<normalized-folder-name>`. Absolute paths can target container directories such as `/tmp`, `/var/tmp`, `/opt` and `/root`. Changes outside the two mounts disappear when the container is removed. Docker and filesystem permissions govern shell and direct file writes. The TUI writes session records, but tools can change those files and make a session impossible to resume. Direct file tools still require regular text targets and reject symlink paths.

`search` checks [file names and extensions](src/tools/Browse.cpp) case-insensitively before opening files. It includes plain text, numbered logs such as `server.log.1`, common build files such as `Makefile` and named configurations such as `package.json` and `settings.json`. It skips unrecognized types, including media, binaries, archives, CSVs and general JSON and XML data, even when given a single file. Use `find` or `list` to locate any file type and `read` to inspect other UTF-8 text.

The terminal and phone show elapsed time and the file count during discovery, then progress through eligible files and the amount read when space permits. Esc cancels the turn. Progress stays out of requests and history. The result counts excluded types, binary content, invalid UTF-8 and files over 16 MiB in `skipped_files`. Use `next_offset` to continue when present.

Write and edit work without an earlier read, including consecutive changes in one batch. File tools refuse symlinks, parent traversal and ambiguous replacements. They stage contents beside the destination, publish new files with a hard link and replace existing files with rename after checking for changes during the operation. Existing files over 32 MiB cannot be edited or replaced by the file tools.

KeebCode previews incoming tool arguments as they stream. Only complete calls proceed to validation and execution. Each tool call and local command fills a single block from the command through its output and final status. The full width is shaded plum while running, dark green on success or dark red on failure. The history viewer uses the same styling for recorded calls.

Write and edit show a compact diff. The heading shows the action, path and added and removed line counts when a text diff is available. Red rows show deletions with original line numbers. Green rows show additions with new line numbers. Unchanged context is muted. Dragging over code copies the code without line numbers or change markers. The original unified diff stays in the session log for model tools.

Shell and ! commands show the command, combined output and exit status. They skip workspace scans and diffs. With `pipefail`, a pipeline returns its rightmost nonzero status, including when `head` closes the pipe early. Later commands can still mask earlier failures. The row below the title keeps the command preview and timer visible as output scrolls. `Shell  0:12 / 4:40` means 12 seconds elapsed with a 280-second timeout. With no timeout only elapsed time appears.

KeebCode sets `NO_COLOR=1` and `TERM=dumb` in child shells. It strips any remaining ANSI CSI formatting from stdout and stderr before displaying, recording or sizing a result for the model. Native PowerShell information, warning and error records appear as text; XML printed by a command stays intact. Shell result offsets count the cleaned bytes. The 4 MiB process limit still counts raw bytes. The TUI keeps its own colours.

Use Bash `&` for background work. For example, run `!cmake --build build > /tmp/build.log 2>&1 & echo $!` and later `!tail /tmp/build.log`. Each call starts a fresh Bash, so shell variables, working directory changes and the Bash job table do not carry over. Use the PID to check a process across calls.

The shell result reports the launcher’s exit status. KeebCode tracks surviving processes from each call together, showing the first surviving PID, elapsed time, later unredirected output and final status in the TUI. This later output stays out of model requests. Redirect output to a file if the model needs to read it later. The 4 MiB output limit applies to the combined stream from a call.

Esc or a foreground timeout stops that call and its descendants. Previously launched jobs keep running across calls, mode switches and /new. A job started in Execute can still modify files while you are in Plan. Use `!kill PID` to stop an individual process. Quitting stops remaining jobs. History never restarts them. Local ! activity stays out of history.

Tool results share remaining context with the next reply. For tools other than `read_skill`, the default byte ceiling per result is the smaller of max_result_bytes and one eighth of the numeric token window, with a 512-byte minimum and further reductions near the limit. This allows roughly 4 KiB at 32k, 25,000 bytes at 200k and 128 KiB at 1,048,576. Actual token counts vary. Set search_context for surrounding lines (default 3). Tool rounds have no fixed limit. Repeated failures can keep using tokens and running commands until the model finishes, a request fails, the context fills or you cancel with Esc. The next inference includes the visible assistant text, calls and matching results. F2 shows the latest request.

## Compaction

Run `/compact` between turns to generate a proposed summary immediately. The review screen opens even for a single turn below the automatic threshold. Scroll with the wheel, scrollbar, arrows or Page Up and Page Down.

| Key | Action |
| --- | --- |
| A | Apply the validated summary |
| R | Regenerate from the original conversation |
| S | Enter optional guidance. Enter regenerates and Esc returns to review |
| Esc | Cancel generation or close without applying |

Each retry sends one new request using the original history. Guidance follows the configured summary prompt after a blank line and applies only to that attempt. The previous candidate stays out of the request. F2 after review shows the latest request. The history viewer includes earlier attempts.

The shared defaults live in [settings.toml](.keebcode/config/settings.toml). Use `/reload` after editing.

```toml
[compaction]
enabled = true
automatic = true
trigger_percent = 95
keep_recent_percent = 30
preview_autocompact = false
```

The trigger uses the model window. On Glimmer it starts at 296,400 tokens. The recent percentage uses **current context usage**. With the 30% example above and 100,000 tokens in use, up to 30,000 are kept from the recent conversation. KeebCode keeps whole turns where they fit. During a long single task, it can summarize older tool exchanges within the same turn and keep the newest complete exchanges.

**Every submitted user message survives compaction verbatim.** This includes follow-ups, corrections, large pastes, interrupted turns and queued text once sent. When you answer `ask_user`, KeebCode preserves the question and answer together as the original assistant tool call and matching result, including any exposed reasoning. Failed and unanswered calls receive no permanent protection.

After compaction, the system instructions, active skills and any current skill catalogue come first. User messages and answered questions from the summarized portion follow in chronological order, then the assistant summary and recent conversation. Recent messages stay in place and appear only once. Use `/context` to see separate counts and token estimates for protected user messages and answered questions. If these inputs and the required reply space cannot fit, KeebCode preserves the conversation and reports the problem. Switch to a larger window or start a separate session with `/new`.

Set `automatic = false` for manual compaction only. Set `preview_autocompact = true` to review an automatic summary before it applies. Manual compaction always requires review. With history enabled, requests, summaries, usage and decisions are logged either way.

Automatic compaction checks the 95% threshold after a reply and after each completed tool batch. If a long tool task reaches it, KeebCode checkpoints completed call/result exchanges, summarizes the older portion and continues from the latest complete tool batch after applying the summary. All calls and results in that batch stay together, even when the batch exceeds the preferred recent-history share, provided it fits with reply space. It adds no user message and never reruns completed tools. Running tools finish before the checkpoint. A preflight overflow or a length stop that exhausts the window can also trigger compaction. If no completed batch can be retained, tool work pauses before automatic summarization. A held draft stays local until you send it. Partial answers remain display-only; exposed reasoning is replayed in its original field.

Summary requests omit tool definitions, recent turns and the output cap. Completed older reasoning is attached to its original assistant message as `reasoning_content`; it is never presented as user text. Qwen uses thinking off. Glimmer uses its selected effort. The server's window still applies. KeebCode checks for a nonempty summary, a smaller estimated context and space for any held draft and normal reply allowance. Failure or cancellation leaves the original context intact.

The prompt in `prompts.compaction` asks for a concise handoff without fixed headings. Review the facts before accepting a manual summary. See the [Glimmer comparison](evals/compaction-20261221/report.md) and [Qwen comparison](tests/Compaction.md) for observed failure cases.
