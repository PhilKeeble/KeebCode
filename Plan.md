# KeebCode implementation plan

Read [overview.md](overview.md) for the design and [AGENTS.md](AGENTS.md) before changes. Maintain this file as a handoff. Separate written code from verified behavior.

## Slow workspace text search

- [x] Checked a running Docker session without interrupting it. The local `search` call had no path restriction. The process read another 280 MB in three seconds and later passed 10 GB. Open files included WAVs and compiled objects. Search was reading each eligible file in full before checking for NUL bytes.
- [x] The user approved a source, script, config, docs and log filter for directory and direct file searches, plus the revised description and skipped-file message. Estimated increase of 7–8 tokens per enabled request and about 4 per existing partial result with skips. The affected turn recorded cancellation after 210 seconds.
- [x] Filter before opening files, including direct paths. Accept common source, script, config, documentation and log names case-insensitively. Recognize named JSON and XML configurations and skip general datasets. Check eligible files for NUL and invalid UTF-8 across read boundaries. Keep file counts, bytes and elapsed time on the terminal and phone only.
- [x] Both Linux builds through `docker compose --progress plain build keebcode` passed all four offline CTests and the packaged runtime and MCP checks. Fixtures covered exact requests and results, direct paths, symlinks, unchanged find and list coverage, discovery and scan cancellation, pagination, a Unicode match split across the probe, late NUL, invalid UTF-8, oversized files and zero content bytes from excluded types.
- [x] In a network-disabled packaged Linux fixture with 128 sparse 8 MiB WAVs and one text match, the process read 1,073,754,353 bytes before and 12,529 after, including loopback traffic. Elapsed time fell from 483 ms to 49 ms. Both runs found the text and counted 128 skips. This measures synthetic local files. Windows bind-mount latency remains unmeasured.
- [x] A second packaged fixture with 2,048 eligible log paths showed progress in the terminal and loopback phone response. Esc cancelled in 16 ms after 141 files. The log recorded one cancellation with no progress messages, and there was no continuation request. No live inference, native Windows run, physical phone test or repeat scan of the user's workspace.

## Protect user messages and answered questions

- [x] Remove the manual pin command, help entry and live journal writer. Keep every submitted user message, delivered queue entry and recorded steering message verbatim, including identical submissions. Keep each answered `ask_user` call with its matching result, original text, reasoning and ID. Leave the configured compaction prompt unchanged.
- [x] Preserve chronological order through repeated compaction and long tool checkpoints. Count each input once and show user and clarification costs separately in `/context`. Preserve the original transcript. The local journal records the retention rule for exact historical F2 and restores protected inputs on resume.
- [x] The first Docker build exposed a wrapped `/context` line in the terminal fixture. Moved the input costs to their own line and fixed a compiler warning. The next builds passed all four offline CTests and the packaged runtime and MCP checks, including a repeated-summary test with identical corrections, whitespace around the answer, changing tool availability, F2 and resume.
- [x] Verified the recorded success flag for answered questions. The earlier-recording test initially inherited a large context window. With an explicit 4,096-token profile and a 1% trigger, F2 reproduced the original request, resume made no inference request and the next chat restored the follow-ups and answered question. The final `docker compose --progress plain build keebcode` passed all four offline CTests and the packaged runtime and MCP checks.
- [x] Ran the packaged Linux TUI in a disposable container without host mounts or external networking. Across eight loopback requests and two automatic compactions in one tool turn, the queued instructions and both complete clarifications appeared in order, once each, alongside the latest tool batch. Both summaries omitted tool definitions. No live inference, native Windows or physical phone testing for this change.

## Web enabled by default

- [x] List the approved `web_search` and `web_fetch` tools in `[tools].enabled` by default. Together they cost about 155 estimated tokens per ordinary chat request. Start with Web on in Plan and Execute, including after `/new`. Keep `/web` as a session toggle for the configured subset, restore the saved choice on resume and leave summaries tool-free.
- [x] Corrected fixtures that assumed nine tools or omitted the web names. The final `docker compose --progress plain build keebcode` passed all four offline CTests and the packaged runtime and MCP checks. Verified both tools, either tool alone and neither, configured order, rejected calls to removed tools, phone controls, `/reload`, `/new`, and resume with Web on and off. F2 reproduced both original definitions after search was removed, and the resumed request contained only fetch.
- [x] Ran the packaged Linux app offline with a copy of the repository settings and a fixture profile. After synchronizing input with each terminal redraw, the check saw all eleven tools at launch, Web off after `/web` and Web on again after `/new`. No session log was created. No live inference, public web requests, physical phone or native Windows test for this change.

## Readable web fetch evaluation

- [x] User approved the readable default, optional boolean `raw`, output format, offsets and errors. The two web definitions together cost about 155 estimated tokens when enabled, up 24.
- [x] Prefer Markdown on ordinary fetches unless the user supplies Accept. Render HTML locally in C++ and preserve source on `raw=true`. Keep Markdown and other text intact. Count offsets in the selected representation. Separate `[web-search-headers]` for DuckDuckGo and Bing from `[web-fetch-headers]` for all page requests. Both keep file order, with independent Accept overrides.
- [x] Compared public Microsoft Learn documentation with direct GETs and no model or search engine calls. Both pages returned the same Markdown for `Accept: text/markdown` and `Accept: text/markdown, text/html;q=0.9, */*;q=0.1`. The Markdown bodies measured 12,324 and 17,303 bytes, compared with 65,645 and 70,489 bytes for the HTML. Both kept syntax, parameters, return value, remarks and requirements.
- [x] The other nine documentation targets in the search trial returned HTML. An offline format check estimated 2,366–29,096 bytes of visible content before formatting. The first shell check failed to pass its final URL due to a trailing carriage return. The retry returned HTTP 200 and a trailing shell line failed after download. Verified all saved lengths and matching Markdown pairs. Only disposable public HTML and Markdown samples were used for the comparison.

- [x] After correcting a missing closing brace, `docker compose --progress plain build keebcode` ran `scripts/build-linux.sh` through the Dockerfile. The final build passed all four offline CTests and the packaged runtime and MCP checks. Verified the approved schema, raw booleans, header isolation, reload, Content-Type handling, missing headers, gzip, code and tables, malformed input, cancellation, byte offsets, the 4 MiB boundary, errors, raw retries, F2, resume and omission of tools from summaries.
- [x] [Packaged Linux comparison](evals/web-search-20270101/report.md#readable-fetch-comparison) used saved public pages with scripted loopback chat. All 11 default results fit the first 39,000 bytes. Total result bytes fell 86.6% compared with the full HTML. Reconstructed raw source exactly and verified all 36 preformatted blocks. The test made one GET per tool call. No live inference, live search or native Windows build. HTML extraction is heuristic and cannot render script-generated content.

## Ordered web headers and configurable search interval

- [x] Captured the previous packaged Linux requests over loopback HTTPS. DuckDuckGo, Bing and the result page each received the destination `Host`, `Accept: */*`, `Accept-Encoding: deflate, gzip, br, zstd` and `User-Agent: KeebCode/0.1`, in that order.
- [x] The two independent ordered header tables each ship with `User-Agent = "KeebCode/0.1"`. The WinHTTP adapter maps supported `Accept-Encoding` values to decompression flags and rejects unsupported values at settings load.
- [x] Added `tools.web_search_interval_seconds` with a default of 20. Zero disables waiting. Keep the last valid search start so the next call honors a shorter or longer interval after `/reload`. Model requests and tool definitions are unchanged.
- [x] `docker compose --progress plain build keebcode` ran `scripts/build-linux.sh` through the Dockerfile. All four offline CTests and the packaged runtime and MCP checks passed. Loopback HTTPS checked header order, overrides with gzip decoding, validation, clearing the list, failed reloads, resumed fetches, a one-second interval in a batch, extending the delay to 45 seconds, cancelling and switching to zero.
- [x] A packaged run used a temporary copy of the repository settings with loopback HTTPS. Reloading from 20 to 2 seconds produced a 2.008-second search start gap. Reloading to zero produced a 0.107-second gap including an intervening fetch and reload. All eight web GETs matched the configured order, including the uncommented examples and removal of User-Agent. The twelve loopback chat requests excluded the custom headers and local settings. No live searches, live inference or native Windows build.

## Space out web searches

- [x] The rapid trial encountered five CAPTCHAs. The original 20-second interval is now the configurable default. Keep the first call immediate and show a cancellable local wait when needed. Keep the existing tool definitions and result formats.
- [x] Rebuilt the Linux Docker image through the Dockerfile. All four offline CTests and the packaged runtime and MCP checks passed. The fixtures checked invalid queries, successful and failed searches followed by `/new`, `/web` and `/reload`, cancellation while waiting, immediate Bing fallback and fetch, and HTTP 429 on a fetched page without sending a search to Bing.
- [x] A separate timed loopback run of the packaged image sent two searches in one tool batch. The first request reached the server after 22 ms. The server held its response for 1.5 seconds and measured a 20.005-second gap between request starts. The two results arrived in order in one continuation. Esc cancelled a third search while waiting in 17 ms, with no third GET or continuation. Wait notices stayed out of the model request.
- [x] [Paced trial](evals/web-search-20270101/report.md#twenty-second-spacing) repeated the same ten queries with the packaged C++ tools, real web requests and scripted loopback chat. After roughly five minutes without a search, the first query already got a CAPTCHA. All ten used Bing over 180.5 seconds. Bing returned ten links each time and found only the vector reference, at rank nine. The nine waits stayed out of the model payload. Spacing did not clear the challenges in this run. The cause and cooldown period remain unknown. No live model inference or native Windows test.

- [x] At 14:16 UTC on 1 January 2027, about 42 minutes after the paced trial, a single DuckDuckGo HTML GET from the Linux container with `KeebCode/0.1` for `CMake add_executable documentation` returned HTTP 200 in 608 ms. There was no CAPTCHA. Seven distinct results included the official CMake page at rank one. No retry, redirect or Bing request.

## DuckDuckGo first with a Bing fallback

- [x] The user approved a one-page search for up to 10 results. Send the query to Bing once only when DuckDuckGo returns a CAPTCHA, HTTP 403 or HTTP 429. Keep the existing result format and fetch behavior. Both web definitions together cost about 131 estimated tokens when enabled.
- [x] Implemented the C++ DuckDuckGo HTML parser, single-page Bing fallback and shared limits. The Linux and Windows HTTP adapters report status codes separately from transport errors. The fallback notice goes to the display and local history. The model receives one list with no provider field. Removed the second-page Bing request.
- [x] `docker compose --progress plain build keebcode` ran `scripts/build-linux.sh` through the Dockerfile. All four offline CTests and packaged runtime and MCP checks passed. The fixtures covered the exact tool schema, wrapped and direct links, ads, duplicate URLs, UTF-8 clipping, activation, cancellation, F2, resume, a ten-result limit, real empty and short lists, malformed pages, 2 MiB overflow, the three fallback triggers, failure of both engines and fetching a Bing result.
- [x] [Packaged Linux trial](evals/web-search-20270101/report.md#packaged-c-verification) with real web requests and scripted loopback chat returned 7–10 results for each query. Searches 4, 7, 8, 9 and 10 hit CAPTCHAs and used Bing. The other five found the target at rank one or two. Bing missed its five targets. Both page fetches worked. The definitions occupied 522 bytes. Replaying the ten original DuckDuckGo result sections offline matched all 93 expected records byte for byte. No live inference, native Windows build or physical phone test.

## DuckDuckGo HTML comparison

- [x] On 1 January 2027, repeated the five Bing documentation searches and added five new queries with predefined targets. [Query ranks, costs and method](evals/web-search-20270101/report.md). The packaged Bing tool found one target at rank nine. DuckDuckGo HTML found all ten on the first GET, nine first and one second. No live model or native Windows run.
- [x] Each DuckDuckGo GET returned 6–10 URLs. Submitting the advertised Next form once by POST brought the distinct count to 20–25. Median times were 337 ms for the Bing tool, 617 ms for the DuckDuckGo GET and 1,106 ms for both DuckDuckGo transfers combined. All 20 DuckDuckGo responses returned HTTP 200 and parseable cards.
- [x] Replayed the extracted fields through the existing C++ formatter with loopback HTTPS. All ten combined lists retained 20 complete titles and URLs with nonempty descriptions within 6,746–7,983 bytes. Resumed the temporary history and opened all ten target URLs with the packaged `web_fetch` without redirects. Two cppreference pages filled the first chunk before the HTML body. This comparison used the earlier Bing implementation.

## Bing search result limit

- [x] The user approved raising the search limit to 20 and asked to revisit search pagination. A direct request with `count=20` for `cppreference std::vector` returned ten organic links. Bing advertised `first=11` but returned page one again, including when using the Next link. The CMake query also repeated page one.
- [x] Keep titles, URLs and short descriptions as requested. The new `web_search` schema has only `query`. Both web definitions together cost about 125 estimated tokens per enabled request. Search returns one `OK results=N` list, with descriptions capped at 240 UTF-8 bytes including any ellipsis. Reserve complete titles and URLs, then fit the descriptions under 8 KiB or the lower current result budget. Only `web_fetch` retains byte offsets.
- [x] The Linux Docker build passed the four offline CTests and packaged runtime and MCP checks. C++ tests covered duplicate pages, 20 distinct results, a rejected search offset, escaped quotes, UTF-8 clipping and a 512-byte budget. The HTTPS fixture served two overlapping pages, verified the exact schema and one ordered list, fetched result 20 and rejected result 21. Raw fetch paging, cancellation, F2 history and resume still passed.
- [x] Repeated the five documentation queries below through the packaged C++ tools with scripted loopback chat. All five still returned ten distinct results after requesting 20 and checking the advertised next page. The results took 306–548 ms per round, used 2,139–2,557 bytes each and had descriptions up to 171 bytes. The same single target appeared at rank nine. Bing repeated page one, so the extra GET increased latency without improving relevance in this sample. No live inference or native Windows build.

## Initial Bing web tools trial

- [x] Inspect the shared HTTP path and Bing's public search page. A direct container GET for `python urllib.request documentation` returned HTTP 200 and ten organic results in 132 ms. They included the Python documentation home page but missed the requested module. Bing wrapped the destination links in `/ck/a` URLs. No model was contacted.
- [x] User approved the original definitions, line-delimited search records and raw UTF-8 fetch results. Both tools use C++20 and the existing host HTTP client. Toggle together with `/web` between turns and preserve the choice on resume.
- [x] Implement the tools in C++ without a new dependency, API key, shell, browser or separate search service. Decode Bing tracking URLs locally and allow fetch only for links delivered in the session. Preserve the raw UTF-8 page, with another GET for each continuation. `/web` works in Plan and Execute. The terminal and phone display the state.
- [x] A packaged Linux trial used real web GETs and scripted loopback chat replies. Each of five queries returned ten results, taking 161–226 ms per round including the local fixture. Result sizes were 2,139–2,557 bytes (about 535–640 tokens). Only `cppreference std::vector` found the target path, at rank nine. `CMake add_executable documentation`, `curl_easy_setopt man page`, `C++ std::jthread reference` and `CMake documentation` missed `/command/add_executable`, `/curl_easy_setopt`, `/thread/jthread` and `/documentation` respectively. The two CMake queries returned the same leading links.
- [x] Fetched raw HTML from cmake.org. A separate repeat of the vector query returned ten descriptions. Three fetches of the [vector reference](https://en.cppreference.com/cpp/container/vector) took 81, 81 and 98 ms with continuation offsets 38,969, 77,938 and 116,906 in a 312k window. The first `<body` began at byte 85,011 and the first `<h1` at 88,905. Two full chunks of mostly header data came before the main content.
- [x] `docker compose --progress plain build keebcode` ran `scripts/build-linux.sh` through the Dockerfile. The final image passed core, loopback, remote and HTTPS CTests and the packaged runtime and MCP checks. The fixture now accounts for scrolling in the longer command menu, declares the redirect body size and accepts a reset on cancellation. Checked exact schemas and results, mode and toggle changes, refusal during an active GET, gzip, URL restrictions, missing credentials on web requests, raw CRLF and UTF-8 boundaries, binary and offset errors, redirects, Esc, historical F2 reconstruction, resume with no requests, summary omission and `/new`. A JavaScript DOM simulation checked the phone button and draft preservation. The final image repeated the rank-nine result and the first two fetch offsets.
- No live model inference, native Windows build or physical phone test. Search relevance and the cost of raw markup remain limitations. Model choice of queries, links and continuation offsets still needs a user trial.

## Personal system prompt

- [x] Created `.keebcode/config/SYSTEM.md` and verified its length is zero bytes.
- [x] The user approved one verbatim system message before AGENTS.md and skills on every session request, including summaries. A missing or zero-byte file costs nothing. Otherwise the estimate is 4 plus the UTF-8 byte count divided by 4 and rounded up. Snapshot at startup and /new and preserve it through compaction and resume.
- [x] Implemented the protected prompt, token count, F2 previews, history recording and Windows launcher mirroring. The PowerShell syntax check passed.
- [x] `docker compose --progress plain build keebcode` rebuilt `keebcode:dev` via the Dockerfile and `scripts/build-linux.sh`. All four offline CTests and the packaged runtime and MCP checks passed. Verified exact order and UTF-8 text, empty and absent files, token estimates, invalid input and oversized prompt handling, tool and queue continuations, loop retry, manual and automatic compaction, phone previews, historical F2 bodies and resume with and without a saved prompt.
- [x] The first history check needed more terminal rows to display the first diff below the additional notices. A later run failed while waiting for the interrupted log. The fixture now waits for the held stream and checks the newly created file directly. After the full build passed, the packaged image passed three additional loopback history runs. Its mounted SYSTEM.md was empty. No live inference, native Windows build or physical phone test.

## Edit queued messages

- [x] Keep waiting messages above the terminal and phone inputs. Only the combined sent message enters the transcript. Keep original submissions, edits and removals in the local journal and restore outstanding items on resume.
- [x] Up on the first visual line edits the newest queued message in the terminal. Hold delivery during editing, keep the original draft and cursor, and allow Enter to save or remove an empty entry. Esc restores the saved version. If the turn finished during editing, show that leaving the edit releases the queue.
- [x] `docker compose --progress plain build keebcode` ran `scripts/build-linux.sh` through the Dockerfile and rebuilt `keebcode:dev`. Core, loopback, remote and HTTPS CTests passed, along with the packaged runtime and MCP checks. Verified continuous thinking across submissions, exact joined user text, a question during editing, removal, command rejection, hard and wrapped lines, resizing to 40×10, the 1 MiB limit, held queue replay and resume without sending. The remote fixture verified incremental queue transfer and replacement without a transcript reset. A JavaScript DOM simulation checked the separate queue area, streaming, sent label and phone draft.
- No live inference, native Windows build or physical phone test. Queue editing uses the terminal keyboard. The phone shows saved updates.

## Discoverable skills and live shell approval

- [x] Reproduced `Unknown tool read_skill` offline with the installed Docker image. The workspace binary accepted the same fixture and found all three repository skills. The launcher reuses the installed image.
- [x] Scan only leading metadata in small blocks. Keep the approved catalogue instruction and tool schema. A loopback request returned a complete 135 KB skill with CRLF and UTF-8 despite a 512-byte result setting. Core tests covered a file over 1 MiB, cancellation, split UTF-8, malformed headers and deferred body validation.
- [x] Count the catalogue and tool definitions together on new turns, loop retries and continuations after compaction. Loopback checks verified estimates without server usage, a full skill retained across automatic compaction, a pause when the complete result could not fit, changed metadata after reload and resume, exact F2 reconstruction and disabled discovery.
- [x] Allow `/approve` and explicit on/off commands during active turns and review. Verified a change during tool generation, another while the first shell command ran, review of the next command in that batch, and no implicit decision for a pending command. Verified local changes during questions, compaction and remote control without inserting chat messages.
- [x] Show waiting submissions in amber and the combined request in pink when sent. Verified terminal, phone protocol and history labels, held messages and exact joined user text. A JavaScript DOM simulation checked phone labels, button text, draft restoration and denial text across setting changes.
- [x] `docker compose --progress plain build keebcode` ran `scripts/build-linux.sh` via the Dockerfile. All four offline CTests (core, loopback, remote, HTTPS) and both packaged runtime checks passed. A network-disabled run of the rebuilt image with read-only repository settings and skills loaded all nine tools and all three skills, reported ~186 catalogue tokens, switched approval off and on and exited cleanly. No live inference, native Windows build or physical phone test.

## Local model credentials

- [x] Ignore only `/.keebcode/config/models.toml`, remove it from the index and track the sanitized `models.example.toml`. Document the one-time copy for new checkouts. The launcher still reads the local file.
- [x] Verified the local file stayed byte-for-byte intact, the staged example differs only on the masked API key line and the test fixture remains tracked. Neither of the two earlier profile revisions checked contained the current key. Git ignore and staged whitespace checks passed.

## Basalt LAN connectivity

- [x] Reproduced the two recorded Glimmer connection timeouts from the KeebCode Compose environment. Windows opened TCP to its own `192.168.4.63:8080` in 20 ms. Caddy published port 8080 and both Basalt containers were running. In KeebCode's container, curl and `--probe` timed out connecting to the LAN IP after 8 seconds.
- [x] A read-only GET to `http://host.docker.internal:8080/v1/models` returned HTTP 200 in 6 ms and listed `muse-glimmer` and `nemochonk`. KeebCode's `--probe` using temporary, key-free Glimmer settings passed twice in 9 and 12 ms. No chat generation, profile edits or network changes.
- [x] Resolved the overlap between `basalt-ada_ingress` (`192.168.0.0/20`) and the Windows LAN (`192.168.4.0/24`). Set the ingress subnet to `10.231.80.0/24` in `C:\Tools\Basalt-Ada\compose.yaml` and recreated only Caddy and its ingress network after confirming no running or queued requests. The model container ID, its isolated network, data volume and port mapping were preserved. KeebCode still uses `http://192.168.4.63:8080/v1`.
- [x] The unchanged KeebCode Docker configuration reached `/v1/models` over the LAN IP with HTTP 200 in 3.5 ms. Its `--probe` listed `muse-glimmer` and `nemochonk`. Windows received HTTP 200 from `/health`. Compose validated, reported both services running with no pending recreation, and confirmed Caddy publishes `0.0.0.0:8080`. The existing Windows `llm` rule permits inbound TCP 8080 on all profiles from any remote address. No firewall rules were changed. No second physical LAN client or inference request was tested.

## OrcaRouter profile

- [x] Add `orca` to the repository's models.toml with the supplied HTTPS endpoint, model ID, 1,000,000-token window and 128,000-token reply cap. Keep the masked key as a placeholder, leave reasoning effort on Auto and retain the existing startup selection.
- [x] Docker loaded the mounted configuration, kept `glimmer` selected at startup and showed `orca` in `/models` with the expected window and Thinking auto. A disposable copy with a loopback endpoint and dummy key passed exact checks for the bearer header, `/v1/chat/completions`, the request body including `max_tokens = 128000`, and streamed reasoning and answer text. No live OrcaRouter request was sent. A real API key is still required.

## Shell approval

- [x] Default to per-call review for the model shell at startup, on `/new` and when resuming another conversation. `/approve` toggles at any time and accepts explicit `on` or `off`. Keep the full command readable on both screens and leave user `!` commands and other tools alone.
- [x] The user approved `ERROR Shell command denied by user.` with an optional newline, `Reason: ` and their verbatim text as the matching tool result. A denial continues the batch. No additional prompt or schema fields. Preserve chat drafts, history and the existing cancellation path.
- [x] `docker compose --progress plain build keebcode` rebuilt `keebcode:dev` through the Dockerfile and `scripts/build-linux.sh`. Core, loopback, remote and HTTPS CTests passed, as did the packaged runtime and MCP checks. Tests cover UTF-8 boundaries, wrapped multiline commands, resizing, paste, draft restoration, timeout start, invalid calls, approval off, cancellation, exit, exact batch payloads with and without a reason, and resume without execution. The phone fixture checked partial command delivery and stale decisions. A separate JavaScript DOM simulation checked the buttons, reason field and draft preservation.
- Native Windows, physical phone interaction and live inference remain unverified. All model exchanges used offline fixtures.

## Container builds from Windows checkouts

- [x] Confirm the failed Docker build stopped at `set -euo pipefail` on line 2 of `scripts/build-linux.sh`. This checkout had `core.autocrlf=true` and CRLF in the working copy. Require LF for shell scripts in Git and strip trailing carriage returns from the Docker build copy for existing checkouts.
- [x] Remove the Rizin and rz-ghidra downloads, compilation, installation, runtime copies and shell fixture calls. Build KeebCode directly from the Ubuntu base. Keep Zword, GDB, Binutils and MinGW-w64.
- [x] With no local image and the original CRLF script, `keebcode.ps1 --container --version` built `keebcode:dev` and printed `KeebCode 0.1.0-dev`. All four offline CTests (core, loopback, remote and HTTPS) and both packaged runtime checks passed.
- [x] A fresh checkout of the script with `core.autocrlf=true` matched the LF source byte for byte. `docker compose --progress plain build keebcode` reran all four CTests successfully and reused the packaged checks for the identical image. `keebcode.ps1 --version` launched the installed image successfully.
- [x] A read-only, network-disabled image check found no Rizin or Ghidra commands, libraries, plugins or data directories. GDB, objdump, MinGW-w64, Zword 0.2.4 and its MCP server remain available. No live model requests were sent.

## Windows build rule

- [x] Replaced the root AGENTS.md build and test rules at the user's request: native Windows builds and host fixtures require a user-requested Windows task, and builds must use `scripts/build-windows.ps1`. On failure, retry that script with elevated access or ask the user to run it. No alternate compiler, generator or build entry point. Updated overview.md to match. This documentation change needs no build test.

## Native PowerShell output

- [x] Reproduce the reported `Write-Host` CLIXML using redirected `powershell.exe -EncodedCommand`. `-OutputFormat Text` alone did not remove it. Launching the same base64-encoded script through `-Command` kept host messages, warnings, a literal `<Objs>` result and `Write-Host -NoNewline` visible, returned exit 1 for a thrown error and preserved a native exit code of 7 in direct offline probes. Keep the original command wrapper and result path.
- [x] The required `scripts/build-windows.ps1` configured and rebuilt the native executable with MSVC and Ninja after an elevated retry. It compiled `Process.cpp`, linked `bin/keebcode.exe`, and `--version` returned `KeebCode 0.1.0-dev`. Two managed-shell runs reached Ninja but stayed idle; they were stopped. The elevated run completed with exit code 0. No native model request or tool call was sent.
- [x] Direct offline PowerShell 5.1 probes of the encoded script under `-Command` showed plain `Write-Host` and warning text, preserved `Write-Host -NoNewline` and literal `<Objs>` XML, showed a thrown error as ordinary text with exit 1, and retained native exit code 7. This uses the same wrapper and launch expression as the adapter, with no machine-specific filtering.
- [ ] The new `WindowsHostTests.cpp` assertions for model result text, literal XML, no-newline and error output remain unrun through the required build script, which configures CTest off for routine launches. A live native tool round remains for the user to test.

## Queued messages, interrupted reasoning and loop protection

- [x] Replace live steering with a FIFO of user submissions. Deliver the queued text as one user message after the current model turn reaches a final answer. Preserve cancellation and completed tool exchanges.
- [x] Replay verbatim exposed reasoning from an interrupted generation in its assistant `reasoning_content` field before the next user message. Keep incomplete answer and tool-call fragments display-only, and check context space without truncation.
- [x] Detect repeated reasoning within a stream and across requests, plus repeated no-progress read, MCP and failed tool results. Leave successful shell, write and edit calls outside automatic tool-loop interruption. Latch a centered `Loop Detected` header warning until `/new`, including after history resume. On persistent repetition, retry once from the prior completed context without a new user message, then pause if it recurs.
- [x] Replace steering fixtures, help and docs; verify exact wire bodies, queue order, cancellation, loop retry, history inspection/resume, and offline Docker build. The user approved the exact queue and reasoning-only assistant message for manual interruptions. For automatic loop stops, the user later approved omitting only the interrupted generation's reasoning from model context while keeping its full stream in local history, retaining prior completed reasoning and tools, and retrying without a recovery user message. Compaction logic remains unchanged. Detection checks roughly 256-token text windows in finer streaming increments, and tests cover the provided short, long, shuffled and punctuation patterns before roughly 1,000 estimated tokens. No native model calls during development.
- The final `docker compose --progress plain build keebcode` used `scripts/build-linux.sh` through the Dockerfile and passed core, loopback, remote and HTTPS CTests plus packaged runtime and MCP fixtures. Synthetic loopback tests checked queue and manual cancellation wire payloads, automatic loop retry with and without completed tool exchanges, omission of the interrupted generation's reasoning, a second-loop pause, and history resume without inference. The core suite covered the user's four reasoning patterns across arbitrary stream boundaries and a single large provider delta. Native Windows and live model behavior remain unverified; this was a shared harness change, not a Windows-specific task.

## Tool checkpoint after loop retry

- [x] Reproduce the lost continuation: several tool calls in one assistant batch form one `Round`, but the planner only retained rounds when there were at least two. A loop retry can also leave a wire-empty continuation turn after the completed batch, while the resume check inspected only the last turn.
- [x] Retain the latest complete batch and all its matching results, even if it exceeds the preferred recent share, subject to the actual context and reply-space checks. Look past wire-empty continuation turns for the retained result. Before an automatic tool checkpoint, pause with a specific recovery message when the plan cannot retain any completed result; do not generate a summary that cannot resume the tool task.
- [x] `docker compose --progress plain build keebcode` used `scripts/build-linux.sh` and passed core, loopback, remote, HTTPS, packaged runtime and MCP checks. A core case covers two calls in one batch followed by an empty retry turn and verifies the summary excludes the batch while the continuation includes both results. The loopback case covers the automatic checkpoint and exact post-summary request with the same two results and no added user message. The existing four-round checkpoint and history-resume fixtures also pass. Native Windows and live model runs were not performed for this shared fix.

## Clarifying question tool

- [x] The user approved the exact `ask_user` tool definition and result format, then specified a taller input area with the colored question at the top and the editable answer below. One call per batch, available in Execute and Plan, with no new system prompt.
- [x] The final `docker compose --progress plain build keebcode` passed core, loopback, remote and HTTPS CTests and both packaged runtime fixtures. The new loopback case checked the exact approved schema and answer result on the wire, a colored multiline question above a four-line answer, no request while waiting, mixed-batch rejection without shell execution, Esc cancellation without an incomplete call in the next request, and history resume without inference until the saved question was answered. Existing compaction and summary-request fixtures passed; summary requests still omit tools.
- [ ] Native Windows verification remains open. `scripts/build-windows.ps1` produced no output or compiler activity in the managed shell and was stopped; no native model request or tool call was sent.

## Shared Windows and container configuration and skills

- [x] Make the repository's `.keebcode/config/models.toml`, `settings.toml` and `skills/` the source of truth. The Windows launcher replaces home config and matching skill files on every `--windows` launch and removes native skill files absent from the repository. Keep missing-only seeding for history.
- [x] Update the overview and README to direct lasting config and skill edits to the repository copies.
- [x] Parse `keebcode.ps1` with the PowerShell parser; no syntax errors. Confirm the native config path uses `USERPROFILE`, matching the Windows host adapter.
- [x] Run the launcher against an isolated temporary user profile and a stub build that exits before starting KeebCode. Existing config and skill files were replaced, a nested skill was copied, stale root and nested skills were removed, and an existing history record stayed unchanged. The temporary fixture was removed. The repository and current native skill folders both contain only `.gitkeep`, so no skill text enters model context from this change.
- [ ] Verify a real native launch with the user's home directory. The isolated fixture checks the copy behavior; it does not compile or start KeebCode.

## Zword 0.2.2 launch compatibility

- [x] Confirm from the user's installed 0.2.2 documentation that `--import-root` and `--tools compact` are supported and that `--allow-path-open` and `--max-output-bytes` are absent. The Docker image's 0.2.4 help supports all four flags.
- [x] With explicit approval, replace the newer flags with `--import-root <workspace>` while keeping the analysis store at `<workspace>/.zword`. Keep the model shell omitted while Zword is connected.
- [x] Verify the packaged Linux runtime opens a workspace binary by absolute path through Zword, and run the offline Docker build checks. `docker compose --progress plain build keebcode` passed all four CTests and both packaged runtime fixtures, including an MCP `read_symbols` call on a binary under the workspace with a `binary_id` in the result. No live model request or model tool call was sent. Native Windows execution with the user's 0.2.2 binary remains unverified here, per the container-only test scope.

## Zword tool focus and absolute paths

- [x] Snapshot model tools with `shell` removed while Zword is connected. Reject unexpected model shell calls through the same snapshot; restore the configured shell when `/zword` disables the connection. Keep local `!` independent.
- [x] Return absolute paths from list, find and search in every mode. Keep entry ordering, status, offsets and result byte limits.
- [x] Verify exact request schemas, shell rejection, absolute path results, paging, resume and the packaged Zword server in the offline container build.

## NemoChonk on NInfer-all

- [x] Add a selectable `nemochonk` profile for the loaded `mistral-nemochonk` alias and its advertised 1,048,576-token window. Default to max effort and send Mistral's recommended temperature 1.0, top_p 1.0 and min_p 0.005.
- [x] Add per-profile `preserve_thinking` and send it only for NemoChonk so the server retains completed reasoning in its Mistral v15 template. Keep all existing root instructions, skills, tool definitions and tool call/result groups on their current path.
- [x] Verify the exact ordinary and tool request fields offline, the live template rendering without generation, and the container build and probe.
- [ ] Have the user try a live NemoChonk chat and tool round in KeebCode. Development sent no native model generation or tool call. Native Windows is outside this request's verification scope.

## Current milestone: reasoning replay and natural continuation

- [x] Check the configured threshold after each completed tool batch, including work within one user turn. Check preflight and measured exhaustion before another continuation.
- [x] Checkpoint completed call/result exchanges, summarize older exchanges inside an interrupted long turn, and keep the newest complete exchanges within the 30% recent allowance. Keep the task, workspace instructions, skills and pins verbatim.
- [x] Set automatic preview off by default. Continue after interrupted tool work without rerunning tools.
- [x] Replay completed reasoning in its original assistant `reasoning_content` field for normal and compaction requests. Resume automatically after compaction from the latest retained tool result, with no invented user turn. Pause if no tool result remains.
- [x] Verify exact summary and continuation requests, repeated compaction, history reopening and F2 request reconstruction. The 2026-12-22 Docker build passed all four CTests and packaged runtime checks. Two non-generating `/apply-template` probes on the live Glimmer server rendered older reasoning as `assistant to=self`; a request ending with a tool result ended at the assistant opener with no user message.
- [ ] Recheck the native Windows build when the managed Ninja shell is responsive. `scripts/build-windows.ps1` configured successfully but its Ninja child produced no output and stayed idle until stopped, so this change has no new native Windows verification.
- [ ] Watch a live long Zword task for summary accuracy and repeated compactions; review the saved request in F2 and history if behavior differs from the fixture.

## Current milestone: native Windows and build entry points

- [x] Implement Windows host adapters for WinHTTP, PowerShell processes, console input, file publication, history locks, configuration paths and the Winsock remote listener.
- [x] Add `scripts/build-windows.ps1` for native MSVC/CMake/Ninja under this repository's `.build/windows`; make `keebcode.ps1 --windows` copy only missing home configuration and launch from the caller's workspace.
- [x] Add `scripts/build-linux.sh` and call it from the Dockerfile. Keep Docker as the preferred development build; reserve MinGW in the container for cross compiling projects.
- [x] Publish the Linux executable directly to flat `bin/` in the build stage and `/opt/keebcode/bin/keebcode` in the image. The Docker build, four tests and a direct image run passed; Docker writes no Linux binary into the Windows checkout.
- [x] Verify the native Windows Ninja relink directly to this repository's `bin/keebcode.exe`. The user's PowerShell run linked that target and returned version 0.1.0-dev. The old executable under `.build/windows` was removed.
- [x] Compile and run Windows core, host and local HTTP fixture tests with MSVC using the Visual Studio generator as a verification exception. Check the native TUI, local PowerShell command and `/remote` response without model requests.
- [x] Verify the preferred Windows Ninja build through the user's native `keebcode.ps1 --windows --version` run. MSVC compiled and linked the binary; the launcher returned `KeebCode 0.1.0-dev`.
- [ ] Have the user test native model interaction and tool calling. Add macOS adapters and `scripts/build-macos.sh` later.

## Container Zword CLI

- [x] Add the Zword 0.2.4 Linux CLI release to the Ubuntu runtime image with fixed SHA-256 checks for x86-64 and ARM64. Keep Rust and Zword prompts out of the runtime and model context.
- [x] Rebuild `keebcode:dev`. The Docker build passed the existing packaged runtime checks. In the finished image, `zword --version` returned 0.2.4, and `zword inspect /bin/true` plus `zword decompile /bin/true --entry --text` both succeeded. The model's choice and use of Zword in a live task remain to be evaluated.

## On-demand Zword MCP

- [x] Add a shared stdio MCP client and OS-specific long-lived child process adapters. Package Zword's checksum-pinned MCP server beside its CLI in the Ubuntu image; leave the Windows host untouched.
- [x] Make `/zword` toggle Zword's compact 22-tool catalog in Execute, keep shell available, show activation and failures, save activation state and reconnect on history resume. Do not add server instructions or tools to summary requests.
- [x] Pass Linux Docker tests for the real packaged MCP server, direct and discovered tool calls, disable, resume and a missing executable.
- [ ] Verify the native Windows adapter with `scripts/build-windows.ps1` and a user-provided `zword-mcp.exe` on PATH. The managed build shell stalls after Ninja configuration, so that path is unverified here.
- [ ] Compare a compact-catalog puzzle run with the recorded full-catalog run, then decide whether to change tool access.

## Completed milestone: shared host interfaces and Ubuntu

- [x] Move public HTTP, process, console, file, configuration-path and remote-listener contracts into `src/host/`, with Linux implementations under `src/platform/linux/`. Keep the remote request protocol shared.
- [x] Replace the Linux-only custom HTTP socket transport with libcurl for HTTP and HTTPS. Allow optional per-profile bearer keys in `models.toml` without changing model context.
- [x] Replace the Alpine toolchain and scratch runtime with one Ubuntu 26.04 Dockerfile and the existing Compose file. Keep the model workspace and `.keebcode` as the only two host mounts.
- [x] Pass the offline core, loopback, remote, HTTPS and packaged runtime tests in the Ubuntu image. Verify the PowerShell launcher syntax and Compose configuration.
- [x] Probe and stream a short request to the live `muse-glimmer` model from the finished Ubuntu image. Native Windows and macOS adapters follow the tested Linux target.

The prior checklist and verification records below document earlier implementations. Their references to Alpine, a separate toolchain, static linkage and the custom HTTP stack are historical.

## Earlier milestones

- [x] Record project scope, context policy and Docker-first workflow.
- [x] Write Docker build, Compose runtime, CMake/CTest targets and PowerShell launcher.
- [x] Write two-file TOML loader and Qwen profile.
- [x] Review the [Qwen4-35B-A3B card](https://huggingface.co/Qwen/Qwen4-35B-A3B). Native context 1,048,576. Efforts off, low, high (default), xhigh. The bundled client now selects xhigh.
- [x] Draft request builder, HTTP streaming, reasoning separation, transcript, cancellation and offline budget planner.
- [x] Draft fullscreen chat, latest request inspection, model switching, reload, Tab cycling and input handling.
- [x] Write CTest cases for exact requests, SSE fragmentation, history, inline reasoning, compaction selection and a loopback HTTP fixture.
- [x] Remove external application dependencies. Own the JSON, TOML subset, HTTP/1.1 streaming and terminal source. Separate toolchain provisioning from offline application builds.
- [x] Provision the toolchain, compile and run both CTest targets. Verify the scratch runtime and Compose probe. Correct the configured model ID.
- [x] Run --smoke inside Docker, verify usage and reasoning fields, test the effort mapping and check for tokenizer endpoints. Launch the real fullscreen TUI. Test key sequences through a Linux pseudo-terminal against the offline fixture.
- [x] Add filtered slash commands, mouse and keyboard scrolling, cached completed transcript rows, F2 inspection and cumulative token accounting. Document the single-user replacement policy in AGENTS.md.
- [x] Review the chat and compaction paths, unify preflight and usage estimates, and prevent oversized input from ending a session.
- [x] Phase 2 manual compaction, approved prompt, pins, preview, review, cancellation, repeat compaction and live 32k verification.
- [x] Enable automatic summary generation with manual review. Check the configured threshold after replies, reserve space before sending, and handle length stops without replaying incomplete work.
- [x] Phase 3 local ! commands and the six approved agent tools. Test recovery, paging, file diffs and tool history through compaction.
- [x] Add Shift+Tab mode switching, enforce read-only model tools in Plan and enable bounded directory listings in both modes. Keep local ! commands available.
- [x] Remove the web search experiment and restore the single-executable runtime and workspace tool set.
- [x] Phase 4A. Record versioned per-project JSONL sessions, full unredacted transcripts, tool results, diffs, timings, counts and compaction decisions. Exclude ! activity.
- [x] Phase 4B. Use saved request options and ordered transcript events for exact historical request inspection without repeating the full context in each record.
- [x] Phase 4C. Add /history in the TUI for selection, transcript viewing, scrolling and F2 request inspection.
- [x] Phase 4D. Resume the conversation in the original file with profile, mode, thinking and totals restored. Never rerun actions.
- [x] Phase 4E. Add local /mark annotations and verify that they stay out of requests.
- [x] Provide Python, pytest, CMake, GCC, GNU utilities and MinGW-w64 through the existing shell. Verify a Windows cross-build on Windows.
- [x] Fix new file publication on Docker Desktop Windows bind mounts, enable disposable container directories, retain config and history protections and explain failed file operations to the model.
- [x] Simplify compaction to three budget controls and use the selected model's max_tokens for reply space.
- [x] Preserve the complete workspace-root AGENTS.md as the first system message across turns, tool requests, compaction and resume.
- [x] Remove the per-turn tool round cap. Add drag selection that scrolls with the text, Ctrl+C and right-click copy, and terminal-driven Ctrl+V paste.
- [x] Group tool calls and results into full-width colored blocks and show file summaries with numbered diffs in chat and history.
- [x] Animate the busy mode, distinguish tool preparation from execution, track context across tool rounds and provision strace.
- [x] Provision GDB and Rizin with rz-ghidra. Test debugging and binary inspection through the existing shell.
- [x] Add Flash Next, isolate model choices and token budgets in models.toml and provide an interactive /models picker.
- [x] Make Enter steer the active turn during generation and after a running tool batch.
- [x] Preserve interrupted turns in active context, recover older sessions on resume and save torn final records before continuing.
- [x] Support background Bash jobs across shell calls and show elapsed time, configured timeout and background activity in the TUI.
- [x] Phase 1. Retire memory-search experiments, retain project history and add explicit, verbatim Markdown skills with a picker, staged preview, compaction and resume.
- [x] Complete the language-server and deterministic warning trials. Remove the tracking and warning features after review. Preserve the original tool results, partial-output handling and session history. See the [warning evaluation](evals/warnings-20261218/report.md).

- [x] Add opt-in phone control with a shared TUI session and incremental browser updates.
- [x] Remove the subscription integration and TLS experiment. Keep the application dependency-free.
- [x] Make glimer the default profile for the hosted Muse Glimmer 1.5 30B. Retain the two selectable Qwen profiles.
- [x] Disable colour in shell environments and filter ANSI CSI formatting across pipe reads before display, recording and tool result sizing.
- [x] Reduce flicker and scrolling work with synchronized screen updates, transcript-only scrolling and incremental layout for text, tool previews and F2 inspection.
- [x] Add a proportional right-margin scrollbar with click-to-jump and dragging in chat, history transcripts and the inspector.
- [x] Consolidate compaction into /compact and one review screen with accept, retry, steering and close controls. Configure 95% trigger, 30% recent history and optional automatic preview in settings.toml. Remove per-model compaction budgets.
- [x] Remove Landlock and its shell write policy. Let Docker and filesystem permissions govern writes while retaining direct file safety checks and atomic publication.
- [x] Consolidate Docker data under this repository's `.keebcode/{config,skills,history}`. Mount it and the workspace read/write, use `/projects/<normalized-folder-name>` as the workspace path and prefix flat history filenames with that name. Simplify `--remote` to publish `0.0.0.0:8081`.

## Next

- [x] Adopt the tested B handoff prompt from the [Glimmer compaction comparison](evals/compaction-20261221/report.md). Remove the five-heading configuration and parser while retaining nonempty and budget checks.
- [ ] Confirm the LAN URL and mobile keyboard from a physical phone on a remote-enabled launch.

- [x] Remove read prerequisites and shell snapshots. Stream tool preparation and support explicit Bash timeouts with output and cancellation.
- [x] Compare direct file tools and shell behavior in fresh Qwen trials with the December 18 author log. A separate real-project comparison is still needed.
- [x] Compare fresh disposable coding sessions, direct file actions and historical signals. Archive the retrieval trial executables and source recipes separately from the saved transcripts. No active retrieval code.
- [ ] Validate Windows Terminal through Docker, paste, selection, scroll, resize, Markdown and large transcripts.
- [ ] Evaluate larger workspaces, changes to binary and large files, concurrent writers and multi-turn accuracy at 200k and 1M. Keep additional OS commands independent of the model registry.
- [ ] Measure startup, binary size, idle CPU, memory and sustained streaming. Verify isolation and packaging.

## Deferred

### Compaction and session recall

Keep semantic compaction unchanged for now. Accurate task continuation takes priority over speed and token savings. [VCC](https://github.com/lllyasviel/VCC) and [pi-vcc](https://github.com/sting8k/pi-vcc) suggest two ideas worth revisiting separately. The [paper](https://arxiv.org/html/2603.29678v3) evaluated learning from past sessions. How well an agent continues coding after repeated compactions remains an open question.

- **Recall alongside existing summaries.** A visible, read-only `recall` tool could search the current session by keyword, exact phrase or regex, with role filters such as user messages only. Return short excerpts with stable IDs for expanding original entries or nearby exchanges. Keep results paginated, pair tool calls with outcomes and exclude local `!` activity, display-only content and previous recall results.
- **Compaction alternatives.** Compare the current summary with a ranked transcript of original excerpts and a hybrid that preserves selected evidence alongside a summary. A key risk is that the agent may never think to search for an omitted constraint.
- **Evaluation.** Revisit [compaction accuracy](overview.md#compaction-accuracy-over-time) across repeated compactions at 32k, 200k and 1M. Check whether the agent follows corrections, distinguishes failed attempts from completed work and knows when later edits invalidate earlier tests. See the [Qwen comparison](tests/Compaction.md).

Coordinate additional tools, modes, and native releases with the user. No approval for extra model context is implied by this backlog.

## Verification log

### 2026-12-23

- Changed the approved Zword behavior: a connected MCP removes `shell` from the Execute request's tool array and from the matching dispatch permission snapshot. An unadvertised model shell call returns `Tool unavailable` without running. `/zword` off restores shell if enabled in settings. Local `!` remains independent. List, find and search now return container absolute paths in Execute and Plan, whether Zword is connected or not. Updated the three model-facing descriptions, README and overview; no new prompt or tool parameters.
- The first offline Docker build found a fixture assertion that expected `find` output to start at the filename, while its existing `OK` status line comes first. Corrected that assertion. The final `docker compose build keebcode` passed core, loopback, remote and HTTPS CTests plus packaged runtime and Zword MCP checks. The tests covered the exact tool list and descriptions, absolute find/search/list results, list pagination, a model shell call rejected under Zword, shell restoration on disable, local `!` while Zword is active, and shell exclusion after history resume. No live model requests or tool calls were sent.
- After preserving directory-first ordering for names containing line breaks, one intermediate loopback run failed; the captured build output did not include its assertion. Repeating the same source passed all four CTests and packaged checks, and a direct run of the packaged loopback fixture passed again. No known failing test remains.
- `/v1/models` on the configured server reported loaded `mistral-nemochonk` with `context_window = 1048576`; `/props` reported the uncensored NInfer v4 artifact. Non-generating `/apply-template` probes showed the template's default high effort, accepted low, high and max, showed separate system and tool messages, and retained completed assistant reasoning only when `preserve_thinking = true`. A sample completed reply used 29 prompt tokens without preservation and 35 with it. A max-effort probe rendered seven function definitions, two calls and two results; the advertised model args omitted `--structured-output`. No strict flag or response format was added. No generation request reached the server.
- Corrected the strict-tool note after checking iamwavecut's NInfer-all documentation; an earlier note relied on a different fork. In this NInfer-all, `function.strict = true` constrains tool arguments to their JSON schemas when the server starts with `--structured-output`; without the startup flag it is advisory. Final-response `response_format` is a separate feature. Neither was added to KeebCode's wire payload in this change.
- Added the model profile, per-profile preserve option and exact request test. The final payload sends top-level `reasoning_effort = "max"`, `preserve_thinking = true`, `temperature = 1.0`, `top_p = 1.0`, `min_p = 0.005` and streamed usage; it omits `max_tokens`, `top_k`, `tool_choice` and `response_format`. The native home `models.toml` already exists without this profile, and the launcher copies only missing files; the container mounts the updated repository config directly.
- `docker compose build keebcode` passed core, loopback, remote and HTTPS CTests plus both packaged runtime checks. A direct two-mount Compose `--probe` reported `muse-glimmer` and `mistral-nemochonk`. The server's non-generating `/apply-template` accepted the complete final request options, including the three sampling fields. No live chat or tool generation was performed. A native Windows build attempt configured, then Ninja stayed idle without compiler or linker activity and was stopped; the user requested container-only verification thereafter.

### 2026-12-22

- Switched `/zword` from `--tools all` to `--tools compact` for the next puzzle comparison. The active full-catalog puzzle history used 50 common direct Zword calls and 45 specialist calls; compact exposes 22 definitions, with specialist calls reached through discovery and invocation. `docker compose build keebcode` passed all four CTests and the packaged runtime checks for the exact compact catalog, a direct tool, specialist discovery, indirect invocation, disable, resume and missing executable. The running full-catalog container was left untouched; new launches use the rebuilt image. No live model request was sent for this change.
- Added the generic stdio MCP client, Linux and Windows long-lived process adapters, session-scoped `/zword` toggle, full 171-tool Execute catalog, visible activation/failure, and history reconnection. The final Ubuntu image packages `zword-mcp` from the same checksum-pinned 0.2.4 release as the CLI. `docker compose build keebcode` passed all four CTests and packaged runtime checks for a real MCP call, disable, resume and missing executable. No live model request was sent. Native Windows compile and MCP use remain unverified because Ninja stalled in this managed shell after configuration; the host was not given Zword.
- Removed the shared `cmake/windows-x64.cmake` toolchain file and its empty directory, Docker copy, test reference and README instructions. The packaged runtime fixture now invokes MinGW directly for its own test program. The Docker rebuild passed all four CTest cases and the packaged runtime check; a direct image check found no shared toolchain file and confirmed the MinGW compiler remains available. Project-specific cross-build instructions now belong to each project.
- Routed TUI frame writes through the host console interface. Windows converts rendered UTF-8 to UTF-16 and writes it with `WriteConsoleW`, so Braille spinner and box-drawing scrollbar glyphs do not pass through a narrow console code page. Linux retains UTF-8 stream output. The Docker rebuild passed core, loopback, remote, HTTPS and packaged runtime checks. The user rebuilt and visually confirmed that both glyphs render normally in Windows Terminal; the rebuilt `bin/keebcode.exe` returned version 0.1.0-dev.
- Set CMake's executable output to flat `bin/`, updated both build scripts and the launcher, and moved the Linux image entry point to `/opt/keebcode/bin/keebcode`. The Docker build passed core, loopback, remote, HTTPS and packaged runtime checks. A direct image run showed only `keebcode` in `/opt/keebcode/bin` and returned version 0.1.0-dev. The user's native PowerShell run linked `C:\Tools\KeebCode\bin\keebcode.exe` and returned version 0.1.0-dev. The old executable under `.build/windows` was removed. No Linux binary is exported to the Windows checkout.
- The user's native Ninja build completed all 58 steps and returned `KeebCode 0.1.0-dev`. CMake found Python because `include(CTest)` defaulted `BUILD_TESTING` to ON for the launcher. Changed `scripts/build-windows.ps1` to configure `BUILD_TESTING=OFF` and build only the `keebcode` target. Re-ran the launcher: no Python discovery, `ninja: no work to do`, and the version returned successfully. The cache confirms `BUILD_TESTING:BOOL=OFF`. Python remains solely in the separately enabled offline test fixtures.
- Added the Windows host backend and native launcher. MSVC linked the complete executable with the static C runtime. Core, Windows host and local HTTP fixture tests passed. A native TUI showed local `!pwd` output and exited cleanly with `/quit`; the Windows remote page returned HTTP 200 without a keypress after the console input fix. No native model request was sent. The preferred Ninja build could not initially be exercised in this managed shell: even a one-command Ninja fixture wrote its output file and then waited indefinitely for the child process despite its exit. A one-time Visual Studio generator build verified the same MSVC source; the user's later Ninja build succeeded.
- Moved the Linux CMake build and CTest steps into `scripts/build-linux.sh`, called by Docker. The Ubuntu image rebuilt offline after provisioning and passed core, loopback, remote, HTTPS and packaged runtime checks. The macOS script waits for its platform adapters.
- Moved OS-facing public contracts to `src/host/` and Linux implementations to `src/platform/linux/`, including configuration directory lookup. Shared the inbound remote HTTP parser separately from its Linux socket listener. Replaced the custom outbound HTTP socket code with distro libcurl, preserving streamed SSE and cancellation while adding HTTPS and optional per-profile bearer keys. The offline core, loopback, remote and new HTTPS certificate/header/error tests passed. The HTTPS test rejects an untrusted certificate and a hostname mismatch, then accepts a trusted certificate and verifies streamed reasoning, answer, usage and `Authorization` headers.
- Replaced Alpine and the separate toolchain recipe with one pinned Ubuntu 26.04 Dockerfile and the existing Compose service. The final image includes Python, pytest, pwntools, MinGW-w64, GDB, strace, Rizin and rz-ghidra. Packaged runtime checks passed with network disabled; a direct image run confirmed libcurl and OpenSSL linkage, `KeebCode 0.1.0-dev` and pwntools 4.15.0. PowerShell syntax and `docker compose config --quiet` passed. Direct Compose `--version`, `--probe` and `--smoke` runs passed; invoking the launcher itself in this managed shell was blocked from the Docker named pipe, as before. Final image ID `sha256:81995fd69e0d080942f853a8b6b54dd464f1efe60a964201612b263c8f38bec4`, size 431,940,962 bytes. The default live `/v1/models` probe returned `muse-glimmer`; the final `/v1/chat/completions` smoke streamed exposed thinking, `OK` and server usage of 156 input and 110 output tokens. Native Windows and macOS implementations remain future work.
- Moved the active TOML files and skills into the repository's `.keebcode` and created its history directory. Copied all 20 prior JSONL sessions from the old home history folders into flat project-prefixed names and verified every source/destination SHA-256 pair; originals remain in place. Compose now has one static read/write mount; the launcher adds the selected workspace as the second at `/projects/<normalized-folder-name>`. Removed personal-config fallback, per-project history mounts and IPv4 address selection. Startup and `/reload` read `.keebcode/config`; the history viewer filters flat project-prefixed JSONL files. Docker ignores history and skills in its build context and includes only the TOML fixtures. Updated README, overview and the approved AGENTS.md rules. The offline Docker build passed core, loopback, remote and packaged runtime checks. A direct Compose run confirmed `/projects/keebcode` as the working directory. The live model probe loaded config but timed out connecting to the configured server, which the user confirmed is down. The launcher itself could not be exercised in this sandbox because Docker API access from the PowerShell script was denied; direct Docker commands succeeded.
- Removed the Linux Landlock ruleset and its startup dependency. Shell and direct file tools can now write the mounted history directory; the TOML mounts remain read-only. Kept regular-file, symlink and atomic-publication checks for direct file tools. Added an `EBUSY` failure hint for attempts to replace a mounted file. Updated the history and runtime fixtures and the Docker runtime test to mount both TOML files read-only. The offline Docker build passed all three CTest targets and the packaged runtime fixture. A second runtime run passed with the source checkout on Windows host bind mounts for `/workspace` and `/history`. No live model request was made.

### 2026-12-21

- Replaced the production compaction prompt with the approved B instruction. Removed the mandatory-heading setting, parser and validation path. Updated core and loopback fixtures to accept free-structure summaries while retaining empty and budget checks. Updated README and overview. Source inspection found no remaining production references to `required_headings`; the launcher uses bundled config because neither user TOML file exists on this machine. Docker build and CTest remain unverified because sandbox access to the Docker named pipe was denied and automatic approval review rejected escalation.
- Compared four compaction prompts on only the puzzle-creation and binary-solve JSONL logs, with five successive summaries per task and isolated Docker continuations. The exact logged puzzle binary was rebuilt from the creation log and SHA-256 matched. The Codex-style checklist retained key results with no observed prompt leakage and the smallest final solve handoff. The former heading prompt leaked its own instructions in all five creation summaries. The detailed free-structure prompt left the final solve report pending after it had been delivered. Production compaction was unchanged at the time of this evaluation. See [results and limitations](evals/compaction-20261221/report.md).

- Rebuilt keebcode:dev offline. Core, loopback, remote and final runtime tests passed. Checked exact summary and retry requests, invalid responses, cancellation, held drafts, accepted summaries and resumed history. An isolated TUI simulation with Glimmer's profile and 118,680 reported tokens in one turn compacted successfully with a shell exchange, pin and root instructions. A second simulation triggered at 332,698 of 350,208 tokens, accepted in the background, then resumed from /history with the summary and recent turn intact. These checks used synthetic SSE and usage data. Live model summary accuracy and the physical phone UI remain unverified.
- Rebuilt keebcode:dev offline and passed core, loopback, remote and runtime tests. Checked scrolling, selection, dragging beyond the track, resize, remaining anchored during a reply and returning to follow. A 160 × 48 Docker pseudo-terminal showing 3,000 lines sent 65,888 bytes for 80 wheel events with the scrollbar, down from 544,689. Full-row clears fell from 3,280 to zero. For a large F2 request the median wheel response fell from 6.94 ms before inspector caching to 0.40 ms. A synthetic SSE stream adding 60 lines at 24 ms intervals produced 60 synchronized shifts with no repeated old lines, median 8.96 ms and p95 16.64 ms to PTY output. These measure terminal data delivery. Verify visual smoothness in the user's Windows Terminal separately.
- Rebuilt keebcode:dev offline with Docker Compose. Core, loopback, remote and final runtime checks passed, including split sequences, forced colour, stderr, ! commands and background output. Repeated the puzzle session's Rizin inspection through the TUI against an offline fixture. The 284-line listing fit in one 20,837-byte tool result at the original 43,776-byte budget. Its body matched Rizin's explicit colour-off output after CSI removal. Forced-colour output matched the original bytes after independent CSI removal. The rz-bin batch returned 20,231 bytes. No escapes reached the captured result messages or journal output. No live inference or historical edits.
- Verified the loaded checkpoint via /props and the exact muse-glimmer alias and 350,208-token context via /v1/models. Matched [Meta's Glimmer 1.5 defaults](https://dev.meta.ai/docs/muse-glimmer/settings). The isolated live smoke request returned OK with streaming reasoning and usage (156 input, 112 output). Only the smoke check uses a 512-token test cap.
- Rebuilt keebcode:dev offline. Core, loopback, remote and runtime checks passed. A separate offline TUI check confirmed all three profiles, startup on glimer, the four reasoning levels, correct sampling fields and five ordinary requests with no max_tokens field. The rebuilt client matched the live server via --probe. The 90% threshold starts at 315,188 tokens. Recent and summary budgets are 87,552 and 43,776.

### 2026-12-19

- Removed the subscription request mapping, stream decoder, account channel and credential code. Retained local Chat Completions and phone control. No login flow was used or account credentials saved.
- Removed the vendored Mbed TLS tree, C++ TLS transport, DNS support and associated build targets. Defer HTTPS until it is needed.
- Rebuilt keebcode:dev offline after both removals. The core, loopback and remote suites passed, along with the runtime checks.

### Phone control and provider request mapping, December 18

- Rebuilt keebcode:dev offline. All three CTest targets and the runtime checks passed. Repeated the remote fixture separately under the disposable runtime with capabilities dropped. Tested opt-in startup, disabled listener, origin and host rejection, stale actions, menus, tool preview deltas, UTF-8 pagination, cancellation, two-way ! visibility, history exclusion, resume and shutdown. Exact request tests cover local Chat Completions and offline Responses mapping. No cloud login or provider traffic.
- Exercised the embedded page in Chromium and Firefox at 390 by 844 against an isolated TUI and local test server inside Docker. Both passed skill selection, chat, a tool turn, inspection, local shell, history, resume and disconnect. No public ports. Checked launcher parsing, private address validation and Compose configuration. Docker API access for the separate Compose port publishing smoke test was denied by the execution sandbox. Actual LAN access and the physical phone keyboard remain unverified.

### 2026-12-18

**Close the warning trial**

- Removed the remaining local tracker, settings, inspector totals and diagnostic history events. No experimental shell result format was adopted. Retained evaluation reports and transcripts. No saved user project history contained diagnostic records.
- Rebuilt keebcode:dev offline. Core, loopback and packaged runtime tests passed. A separate PTY check verified four identical exit-7 failures were visible, recorded and sent verbatim, without extra notices.

**Language server removal and deterministic warnings**

- Returned normal builds and the launcher to local toolchain 4. Removed the experimental toolchain 5 image, build recipe, language servers, related settings, extra worker, file tracking and shell environment change. The runtime is 1.33 GB on this Docker host. The offline application build, CTest, packaged runtime and a separate Docker PTY test passed. Repeated failures require matching inputs and result fingerprints. Configuration resets, inactive tracking and window expiry are covered.
- Ran 70 isolated Qwen next-action probes. The normal next-action screen passed 24/30 with standard results and 21/30 with factual notes. The remaining ten used a different truncation format. Checked false alarms with 26 controls and frequency over 2,130 stored results from 171 sessions. No saved command was executed. No model-facing warning was adopted.
- All 24 disposable TUI runs passed. Normal, reminder and head-and-tail groups used 40, 35 and 31 calls. The 2 KiB trial budget and small sample limit generalization. Removed the experimental binary volume. [Full report, data and logs](evals/warnings-20261218/report.md).

**Skills and passive diagnostic evaluation**

- Added /skill, read-only ~/.keebcode/skills, F2 preview and verbatim system snapshots. Tested exact ordering and absence of UI labels through tool calls, compaction and history resume after source changes. Retired 27 old test scripts, settings and build recipes to a verified local archive under evals. No retrieval implementation in production. Preserved reports and unredacted logs. LocalLLM unchanged.
- Built localhost/keebcode-toolchain:5 separately and rebuilt keebcode:dev offline. CTest, runtime and PTY language-server tests passed. Confirmed Compose read-only skills, file creation on a Windows bind mount, independent language diagnostics and local command exclusion. The TUI and JSONL receive observations. The model receives no diagnostic messages. Personal settings unchanged.
- 13 Qwen4 sessions on nine tasks. Independent checks passed on 8/9 first attempts and 12/13 sessions overall. One ledger implementation hung. An isolated clang-tidy check caught the loop. The ordinary language servers missed it. CMake, MinGW and header reruns cleared configuration noise. The real incremental build task showed that direct invocation tracking misses scripted dependencies.
- Historical tracker replay on 612 results revealed 65 timeouts and 20 successful shell results with compiler/linker error text. Offline clangd line matches rose from 10/28 to 16/28 with header directories. This does not establish model improvement. See the [report](evals/diagnostics-20261218/report.md) for limits, raw evidence and review options.

**Library and temperature comparison**

- Ran 60 paired-condition Qwen4 sessions in disposable Linux Docker containers and 10 follow-ups. The local report, CSV, independent driver checks, fixtures and JSONL are under `evals/library-20261218/`. Verified task text, options, temperature, retrieval counts and report links against all logs. Removed the four test images and temporary library volume. Production prompts, settings and code are unchanged.
- With relevant project notes, all 18 runs found the target and 17 delivered it. With only general documentation, all six project-specific runs hit a trial budget. Project-only and mixed each met 11/12 core targets. Split met 7/12. Four runs directly consulted the mounted cache. Four additional no-tool runs without that mount still timed out. Investigate repeated weak matches and filesystem exploration.
- At 0.7 versus 1.0, core outcomes were 18/30 versus 19/30. The 0.7 profile followed explicit sentence counts more often among finished replies. The 42-second or 16-action watchdog interrupted 18 main sessions. One run per combination does not establish a temperature winner. Keep production changes subject to user review.

**Memory tool wording experiment**

- Ran 48 additional local Qwen sessions in disposable Docker workspaces. Verified the six task prompts, four descriptions, matching request options and lookup counts against the JSONL. The report, CSV, fixtures, driver output and transcripts are local under `evals/memory-wording-20261218/`. Removed the four trial image tags. No change to production tools, prompts or settings.
- Across ten knowledge runs per description, original, short, verbose and focused scored 8, 7, 8 and 8. All eight arithmetic controls passed. All eight two-step runs searched for the newly discovered convention and passed. All eight recall runs found the decision, but only four finished within budget. Five sessions overall hit the trial limits.
- Verbose generated 20 further lookups after the target result, compared with six each for original and focused. One focused run spent 303,969 reported input tokens after a broad container listing and a read of its own history. Compare original and focused on longer tasks and assess unrelated evidence before deciding on a production design.

**Retrieval experiments**

- Ran 39 local Qwen sessions in disposable containers. The local report, CSV, independent checks and unredacted JSONL are under `evals/retrieval-20261218/` outside version control. Four pilots exposed a duplicate fixture and were excluded. One standalone file smoke test and 34 scored trials remain. Independent checks passed in 29 scored trials. One produced an invented format, two reached the time budget and two reached the trial action budget.
- All 25 edit and 10 write calls in the scored trials succeeded at the file-tool level. Without extra instructions, the folder delivered a relevant note in 12 of 12 trials. The model used the optional tool in 11 of 13, obtaining the relevant note via the tool in nine. Overlapping trials included both methods. Search reduced broad reading but did not reduce aggregate input traffic in the four matched 12-note tasks.
- All four per-input instruction trials reused the correct measurement and reran only the stale input. No knowledge or memory changes shipped. Discuss validity checks, retrieval, prompts and a longer real-project comparison with the user before adoption.

**Background jobs and live shell status**

- Built keebcode:dev offline. Core and loopback passed, followed by the packaged runtime check and two more packaged loopback runs. Repeated the job test with a disposable Windows bind mount. No changes to the shell schema, tool result format or prompts.
- Tested ordinary Bash backgrounding with inherited stdout, nohup with disown, setsid, timer updates, a timeout in another process tree, foreground cancellation, late output and nonzero completion, history exclusion of local commands, and shutdown cleanup. A background job in the packaged image was denied writes to /history.
- The December 18 author session ended with request 599 retained. The old container repeatedly launched detached tests at requests 570, 573, 579, 582, 588 and 592. Treat that as a shell lifecycle issue when analysing retries.

**Conversation snapshots**

- The old recorder dropped the first turn on cancellation. Server counts went from 273,387 prompt tokens on request 518 to 697 on request 519. Offline replay of a read-only copy matched all 1,045 messages from request 518 in order, recovered 525 call/result pairs including the cancellation, three steering messages and the later continuation. F2 still showed request 519 as originally sent. No live inference or changes to the session file.
- Rebuilt keebcode:dev offline. Core and loopback tests passed, the packaged runtime check passed and two further loopback runs passed. Tested interrupted batches, crashes, API errors, length stops, repeated resume, pins, accepted summaries, historical requests and absence of tool reruns.
- Repeated the history suite on a Windows bind mount. Confirmed the writer lock, byte-for-byte fragment backups across two simulated crashes, preservation of a valid last record without a newline and unchanged logs during viewing. The first standalone test invocation lacked a fixture event. The corrected invocation passed.

**Debugger access in the disposable container**

- Reproduced the address randomization warning in Docker and two additional procfs permission warnings through the KeebCode shell. Breakpoints, a variable inspection and backtraces worked in both cases. Request 82 in the author session traced the application crash to BuildLatinGrid.
- Let Docker govern shell writes under /proc, /sys and /dev. Keep direct text tools scoped to ordinary files, the protected history mount, both read-only settings mounts and existing Docker isolation. Configure GDB to preserve address randomization at startup.
- Rebuilt keebcode:dev offline. Both Docker CTest targets and the image runtime suite passed. Repeated the runtime suite with networking off, all capabilities dropped and no-new-privileges. Verified GDB breakpoint, backtrace and normal exit with no permission warnings, /dev/zero output from both shell paths and denied history writes.

**File tools, streamed previews and shell execution**

- Reviewed the author session through request 237. Nine write failures, ten edit failures and twelve shell timeouts led to retries and shell workarounds. The user approved removing prior-read checks, naming the read cursor byte_offset, Bash with pipefail, opt-in per-call timeout_seconds and the corresponding tool descriptions. Retained unique exact matches and atomic file publication. Removed file read tracking and the global shell timeout setting.
- Preview indexed argument fragments in the TUI until execution, cancellation or steering. Keep the final calls in history and requests. Only write and edit generate diffs. Both shell paths skip snapshots, stream combined output and show exit status. Timeout results keep captured output. The Linux runner also reaps adopted descendants in separate process groups. GDB permissions are unchanged.
- Offline Docker CTest and runtime checks passed. A synthetic Windows bind-mount run showed a 15,409-byte write before creation, two consecutive edits without prior reads and exactly three diff records. With 155 generated files, five head commands took 70 ms each and an untimed 61-second shell command returned successfully in 61,033 ms. The live model and the ongoing author session were left alone.

### 2026-12-17

**Enter to steer**

- A plain message interrupts an active chat stream or redirects the next request after the current batch finishes. Each correction is a separate user message at the original position in its turn. Discard interrupted answer text from model context. Keep exposed thinking, corrections and partial answers visible in history. Esc cancels any pending restart.
- The offline Docker build passed core, loopback and runtime tests. The packaged executable also passed the Windows input simulation and runtime checks with all capabilities dropped. Synthetic streams tested disconnects during thinking, text and argument generation. A two-command batch completed in order exactly once before two corrections. Esc during a later batch cancelled its pending correction. Verified F2 reconstruction, resume, compaction and token accounting. No live model steering test was run.

**Model profiles and empty replies**

- The default is qwen. The qwenfn profile uses the model ID and 262,144-token window reported by Strata. It reserves 64,000 output tokens, retains 65,536 recent tokens and caps summaries at 32,768. Tab uses medium in place of high for Flash Next. The 1M budgets and the shared compaction policy are unchanged.
- Verified the Flash Next alias with --probe in a disposable copy of the configuration. A live --smoke sent only the standard test message at xhigh and received OK (56 input, 21 output). The other effort levels were checked against upstream Strata code only. Both model names reached the same loaded backend during this check. No automatic mismatch handling was added.
- The offline PTY checks covered changing selection and budgets in models.toml alone, local picker navigation, cancellation and retention of completed turns. The packaged binary also passed the Windows input simulation.
- Reproduced a continuation with reasoning, an empty answer and a stop finish after a successful synthetic tool call. Verified the new diagnostic, the follow-up warning, unchanged committed turns and no replay. The exact server-side cause of the original stop is unknown. Core, loopback and runtime tests passed in Docker. Repeated runtime and Windows input tests with the packaged executable offline.

**Container debugging tools**

- Built localhost/keebcode-toolchain:4 with GDB 15.2-r0, Rizin 0.9.1 and rz-ghidra 0.9.0. Image ID sha256:2c816c2f9e180ee13e5b7f013d979c70a4b4ea5172430789dfef143c1153c8a4. Docker reports 296 MB of content, up from 265 MB. Source archives are checksum pinned. The final image contains the inspection commands, libraries, plugin and processor data. The KeebCode binary and model tool registry are unchanged.
- Rebuilt keebcode:dev offline. Both CTest targets and the runtime suite passed. Repeated the suite with all capabilities dropped, no new privileges and external networking off. Through the shell, GDB stopped at main and continued to normal exit, rz-ghidra produced a C-like main with a return statement, and rz-bin identified the MinGW-w64 build as PE32+. These tests used a synthetic model endpoint and the project's own C++ fixture. No Windows executable was run.

**Tool activity and token accounting**

- The footer animates during quiet periods. The header identifies incoming tool calls before execution. The live count includes streamed arguments and keeps the pending turn between requests. The result budget and the footer now use the same estimate. A cancelled turn keeps request traffic and restores the prior context.
- The offline Docker build passed core, loopback and runtime tests. The PTY fixture paused a partially streamed tool call, checked animation and the transition to execution, then verified the context stayed above the prior count. It also checked final usage and cancellation. The stripped executable passed the Windows input simulation. No live model call was needed.
- Provisioned strace 6.13-r0 in localhost/keebcode-toolchain:3, image ID sha256:777b91c72f4e65fe33ae553a090e37d55a93752624a0710c13848762ddb6dd12. Verified tracing a child process through the shell tool with all capabilities dropped, no new privileges and the existing history protection.

**Tool visibility and file changes**

- Tool output stays with the action and status in a full-width block. The renderer recolors cached rows when a result arrives. File changes have a compact heading, counts, line numbers and separate red and green rows. Live and replayed sessions use the same renderer. The history format and provider payloads stay unchanged.
- The offline Docker build passed core, loopback and runtime checks. Repeated the PTY suite with the stripped executable in Windows input mode. Tests covered streaming, success and failure colors, blank and wrapped lines, copying, multiple hunks, file creation, deletion, binary notices and replay from the unmodified unified diff. Visual contrast on the user's display is still unverified.

**Draft selection and Windows input**

- Ctrl+A selects the whole prompt, including hidden lines. Backspace and Delete clear it. Typing and pasting replace it. Esc deselects. Ctrl+C and right-click copy the whole draft.
- The Windows Terminal launcher now requests Win32 input records for interactive sessions. No global settings changed. Verified launcher argument selection with a Docker stub. Docker core, loopback and runtime checks passed with simulated Win32 records for Shift+Enter, plain Enter, Shift+Tab, Ctrl+A, Unicode and key releases. The user subsequently confirmed Shift+Enter works in Windows Terminal.
- Repeated the PTY suite with the stripped executable in both input modes. The mid-line test pasted two words, moved left six cells and inserted a newline with Shift+Enter. Verified both halves and the cursor location before plain Enter sent the exact two-line text.

**Prompt navigation**

- Up and Down now move through the draft using the same wrapping and cell widths as the renderer. They preserve the preferred column through short or blank lines and stop at the first and last rows. The input viewport scrolls only as needed. Suggestion menus, history and inspection retain their own navigation.
- Offline Docker build, core, loopback and runtime checks passed. The PTY test edited a four-line paste while the transcript was scrolled, verified the prompt cursor position and checked the exact submitted text. Core cases cover wrapped lines, tabs, wide glyphs and boundary movement.

**Tool rounds and selection**

- Removed the round setting and execution check. A synthetic 20-round directory listing turn completed and the next chat retained all 20 results. Context checks, command timeouts and cancellation remain in place.
- Added TUI drag selection and terminal clipboard writes. Ctrl+C and right-click only copy a selection. Paste stays with the terminal's Ctrl+V action. No extra mounts, host clipboard reader or model context.
- The offline Docker build passed core, loopback and runtime tests. The stripped executable passed the terminal suite again. PTY tests confirmed highlights move with the transcript, scrolling during a drag extends it, offscreen text still copies, and the clipboard payload preserves real line breaks while joining visual wraps. Tested Unicode, both copy inputs, empty selections and bracketed paste. Windows Terminal and the desktop clipboard still need an interactive check.

**Workspace instructions and compaction budgets**

- Snapshot the full root AGENTS.md at TUI startup and /new. F2 shows the text before the first request. Save the snapshot once in the session header. Replay and resume restore it independently of disk changes.
- Removed the separate reply reserve and post-compaction percentage target. The model output limit sets reply space. Keep the recent floor, summary ceiling and automatic trigger configurable.
- Offline Docker build, both CTest targets, runtime checks and a repeat run of the terminal suite against the stripped executable passed. Checked exact request order, tool continuations, pin order, acceptance, replay after file deletion, invalid UTF-8, an oversized first request and an empty file. Verified the Windows workspace bind against a container-local HTTP fixture, including all 6,058 bytes of the root file and the 1,519-token estimate.
- The first large-file test exposed lost first-turn usage when the instruction cost was estimated. Fixed the baseline and repeated the 1M profile test with and without a 130,000-byte file. At 943,719 simulated tokens, the protected recent turns totaled 303,718 tokens and the summary request allowed all 131,072 output tokens. No live model was contacted.

**Qwen full window**

- Set the bundled profile to 1,048,576 context, 131,072 maximum output, xhigh thinking and temperature 0.7. Keep 262,144 recent tokens and allow up to 131,072 summary tokens. The model output cap leaves 131,072 tokens for replies. Preflight can intervene at 87.5% input before the 90% post-reply check.
- Verified two chats and automatic compaction against an offline Docker loopback fixture using synthetic token counts. The actual TUI sent the configured temperature and cap with xhigh for chat and off for summarization. No live 128K generation was attempted.

**Container file writes and failure reporting**

- Reproduced EINVAL with renameat2(RENAME_NOREPLACE) on the Windows bind. Publishing a fully written temporary file with linkat avoids the unsupported flag and refuses to clobber a competing file. Replacements retain the original read, version and permission guards.
- Removed the read-only root, workspace TMPDIR and pytest capture override. Shell writes beneath ordinary container directories now work. The recorder keeps sole write access to /history. Landlock grants per directory leave the root directory itself and kernel trees protected. Direct file tools accept absolute container paths and keep their validation rules. Shell diffs cover workspace files.
- Added the approved failure-only explanations with filesystem operation, error code, cause and recovery hints. A failed shell command with no output gets a hint. Tool definitions, system context and generation limits are unchanged.
- Offline CTest and the packaged runtime fixture passed. A synthetic model created, read and edited test.txt on the Windows bind, failed to overwrite before reading, got a parent-directory error and a silent-command failure, wrote in /tmp and /var/tmp, and was denied config and history writes. Native and Windows-targeted CMake builds and default pytest capture passed on that bind. In a separate TUI test both configuration mounts rejected writes and retained their SHA-256 hashes. The TUI appended a mark, and ! writes to /tmp, /opt, /root and the workspace succeeded while /history rejected the write.

**Development tools in the runtime**

- Provisioned localhost/keebcode-toolchain:2 once, using the existing local compiler base. Image ID sha256:588730c0804800254cde0444df83be459d56affadf9ceb903a305e4bfbbd9b6b. The application build remains offline. The runtime shares the toolchain layers, with no project checkout or test fixtures. Docker reports 1.19 GB for keebcode:dev including shared layers. The stripped static executable remains about 2.5 MiB.
- Both CTest targets passed. The final image also runs tests/runtime.py via a temporary mount during the offline build. A synthetic chat server requests shell calls for Python unittest and pytest, Linux C++20 compilation with Ninja and CTest, GNU flags, Bash, ripgrep, jq and CMake Windows cross-compilation. Checked the other command paths via !. No new model definitions or prompt changes.
- The Docker Desktop Windows bind test exposed a pytest error when truncating unlinked capture files. Set PYTEST_ADDOPTS=--capture=sys and reran the full runtime fixture successfully with the Windows bind, read-only root, all capabilities dropped and networking disabled. Compiler temporary files remain inside /workspace.
- A separate disposable CMake C/C++ project built a multithreaded x64 console test with /opt/keebcode/windows-x64.cmake. Verified PE32+ and system DLL imports using MinGW objdump, then ran that test directly on Windows with exit code 0. Removed the test directory. No Wine, host execution bridge or changes to the Linux-only KeebCode platform adapters.

**Phase 4 history**

- Rebuilt keebcode:dev offline and passed both CTest targets. Ran the full loopback PTY suite again against the stripped 2,599,448-byte release executable with network disabled, capabilities dropped, no privilege escalation and a read-only root. Compared six historical F2 bodies byte for byte with captured HTTP requests after changing the configured tools. Verified no model requests during browsing or resume.
- Tested new sessions, unredacted data, pins, local marks, tool output and diffs, hidden local command activity, compaction, usage, Plan and effort restoration, stale read protection, disabled history, a killed process while streaming, a second writer and a torn final line. The only tests used synthetic sessions. No live provider was needed for this phase.
- Confirmed Compose mount layout and exercised the launcher with a Docker stub for both local build and offline launch, bundled and personal configuration and a workspace with spaces. The scratch TUI launched with the two read-only TOML mounts. Interactive input from the automation host was blocked, so a Linux PTY drove the stripped release executable in Docker. Two processes shared a disposable Windows bind at /history, resumed a single log and wrote marks. Shell workspace writes succeeded and history writes failed. Temporary test files, containers and the test image tag were removed.
- Large-session navigation still needs measurement. The list reads file headers and tails. Opening a transcript replays that file, and inspecting a historical request replays up to the selected request. A hard stop can lose unflushed chunks. Incomplete trailing records prevent appending.

#### Web search redesign

- Retired the web search experiment. In the earlier five-query trial, no requested documentation page appeared among the first five usable links. A second approach found the first target but hit its free request limit on the next query. Reuse these test cases when comparing future designs.
- Removed the service, launcher hooks, provider settings and tool definition. The first incremental build reused stale objects after restoring earlier source files. Rebuilding with `docker build --no-cache --network none --tag keebcode:dev .` recompiled the affected sources and passed both CTest targets. A normal cached build then succeeded. The configuration test now checks the exact seven Execute and four Plan tool names on the wire.
- Verified the 5.8 MB runtime offline with a read-only filesystem and all capabilities dropped. The static executable is 2,329,112 bytes. Removed the dedicated search image and checked the Compose file. Checked both PowerShell launch branches using a Docker stub.

#### Plan mode and folder listings

- Execute starts with the configured tools. Plan permits only enabled read-only tools. Shift+Tab preserves history and injects no prompt. A single tool selection per turn governs every request and dispatch. The list tool pages sorted immediate entries with a total count. Local ! commands remain independent.
- Rebuilt keebcode:dev in Docker. Both offline CTest targets and three extra release loopback runs passed. The static executable is 2,329,112 bytes. The terminal tests check the exact list definition, pagination, path rejection, history, reload, no enabled read-only tools, mid-turn switching, manual commands and rejection of shell, write and edit even after an acknowledged read. Windows Terminal key delivery remains unverified.
- A live Docker terminal session with a synthetic workspace on Strata confirmed Qwen listed the root, listed a subdirectory, read its file and returned the exact value. With thinking off, fresh conversations and the same short message, Execute used 681 input tokens and Plan used 444. These counts include the provider template.

#### Phase 3 tools and local commands

- The user approved six exact definitions, assistant/tool message groups, immediate model shell execution and the fixed toolchain's OS shell and utilities. Added the registry and limits under [tools] in settings.toml. The static application is 2,288,152 bytes. The runtime includes BusyBox and the musl loader. Git and build tools are absent.
- The controller separates generation, execution and compaction. Results stay with the complete turn. The UI shows purple actions, green or red status, shell output and workspace diffs. Local ! commands share the runner but never enter model traffic. File guards track acknowledged ranges on an unchanged target. Compaction invalidates read coverage. See [operating limits](README.md#tools-and-commands).
- Rebuilt keebcode:dev and passed both Docker CTest targets. Three additional offline release runs passed. The TUI fixture covers streamed tool fragments, ordered batches, no same-batch authorization, unread/partial/stale/ambiguous targets, links and traversal, paging across a UTF-8 boundary at 128 KiB, disabled functions, shell failures and cancellation, diffs, exact replay and compaction. The final runtime passed a local shell create, list, count and cleanup check in a disposable workspace with networking off.
- Live Docker tests on Strata used synthetic files with no host workspace mounted. Qwen used all six tools. It created a new file with one write but omitted a requested final newline, visible in the diff and byte report. It recovered from an unread edit by reading and retrying. It found and searched files, ran wc and removed the test file. With low thinking it followed next_offset=3926 to retrieve the last value in a 5,349-byte file. With thinking off, the same short prompt reported 27 input tokens without tools and 608 with all six. That 581-token difference depends on the server template.
- Immediate shell actions can bypass the read guards. Diffs compare regular files before and after a command with bounded snapshots. Transient changes may be missed. Windows Terminal and live 1M inference still need validation.

#### Automatic compaction

- Enabled automatic generation at 90% in the bundled settings. Kept the approved five-section request and /accept or /discard. The trigger uses active history at a completed turn. The preflight check separately protects output space and keeps blocked drafts local. A length stop with usage at the context limit can trigger recovery using completed history. The question returns to an empty editor for explicit retry. No inference from local commands or automatic resubmission.
- Kept the 32,768 development window. The intended regular profiles are 200,000 to 1,048,576 tokens. Thresholds scale by percentage. Recent history and the summary cap are independently configurable absolute counts. The inspector shares the serialized request buffer with the worker.
- Both Docker CTest targets passed. Five further loopback runs passed with the release executable. Coverage includes a paused thinking stream, threshold reload, draft preservation, preflight, a length stop at the generation cap versus context exhaustion, review, discard and invalid results. Offline tests constructed multi-megabyte synthetic histories and verified trigger boundaries at 180,000 and 943,719 tokens. Live testing of summary quality at those sizes is still outstanding.
- Live Qwen Docker TUI with low thinking completed a chat at 30,244 of 32,768 tokens, then automatically generated the proposed summary. After /accept the next exchange reported 15,293 tokens and correctly recalled the pinned delimiter and review blocker. Rebuilt keebcode:dev.

#### Phase 2 review and semantic compaction

- Inspected the installed Pi 1.1.0 package in pi-sandbox offline. Its OpenAI adapter requests usage with the stream. The session uses the latest valid usage plus estimates for later text. [Strata's counting endpoint](https://github.com/Niko1221/Strata/blob/4f07a6b1821ddb9f367ed113d68341d7761b1ceb/terminal/serve/server.py#L9244-L9251) uses Anthropic message conversion. The user chose no second counting request. KeebCode excludes replayed thinking, uses deltas from successive usable counts for whole turns and marks estimated values. A model switch resets measurements.
- Reviewed the send check, input handling and summary budget. Unified the send check with the footer, made a rejected paste leave the draft intact and checked both summary generation and the proposed replacement against the client window. Session owns active turns, pins and the full display transcript. Core owns budgeting and validation. The controller manages manual review and shares one request builder and streaming worker between chat and compaction.
- Compared 11 prompts across 120 synthetic Qwen generations. See [method, results and actual outputs](tests/Compaction.md). The user approved G with manual review. The experiment used the original task, separate user pins, assistant summary, complete recent turns and new user text. The initial manual flow used /compact followed by /compact run. No tool or system messages.
- Both offline CTest targets passed in Docker. The tests cover exact replay, retention and budget boundaries, invalid headings, cancellation, length stops, discarded and accepted results, token accounting, a rejected oversized paste and local ! reservation. Rebuilt keebcode:dev.
- Live Docker TUI with synthetic data and a temporary one-token recent floor completed two successive compactions and retained the corrected delimiter and release condition. A run with the shipped 8,192-token floor stayed quiet at 79.2%. A second run reached 27,025 of 32,768 and showed the 80% suggestion. Manual compaction estimated 13,639 remaining. The follow-up including the new question and reply reported 13,716 and correctly identified both constraints. This used a Linux pseudo-terminal. Native Windows Terminal behavior remains to be checked.

#### Header, footer and quit command

- Moved the model name to the top right. The footer shows the mode on the left, token usage in the center and thinking effort on the right. Added /quit to the same exit path as /exit.
- Rebuilt keebcode:dev. Both Docker tests passed. The terminal fixture checked alignment at 52, 80 and 121 columns, effort changes, both quit commands and completion of /q before exit.

#### Dark palette

- Switched to true black with distinct rose user accents and lavender assistant headings. Rebuilt keebcode:dev and passed both Docker test targets. Text colours measure at least 7.9 to 1 against black. Decorative separators are intentionally dimmer.

#### Terminal and usage update

- Rebuilt keebcode:dev with Docker. Both core and loopback CTest targets passed. The Linux pseudo-terminal test covers slash filtering and selection, model suggestions, F2, two-turn totals, active context, scrolling via wheel and arrows, and reset with /new. The core suite checks missing reasoning counts, estimated totals, incomplete replies and profile changes. No live inference was needed for the UI changes.

#### Successful retry

- Standalone Docker commands reached Desktop. The toolchain image localhost/keebcode-toolchain:1 has ID sha256:7d07c12f22d5aa13562ee642c9ba6e5eaf92dac2fa640b2f1185a390ca11919e. GCC 14.2 compiled the static executable. Both CTest targets passed, including a loopback terminal check for Tab, bracketed paste, Shift+Enter, rendering and exit. The scratch image also ran with a read-only filesystem and all capabilities dropped.
- Docker exec --probe exposed the alias mismatch. Updated the profile to sc117-qwen4-35b-a3b-abliterated-ud-q8_k_xl. The corrected probe passed standalone and via Compose. The client smoke test streamed reasoning separately, answered “OK.” and reported 26 prompt and 17 completion tokens. The server confirms 1,048,576 context.
- Separate Docker API checks using the same single user message confirmed chat_template_kwargs.reasoning_effort accepted off, low, high and xhigh. Off returned no reasoning events. The enabled levels returned reasoning. Both /tokenize and /v1/tokenize returned HTTP 404. Keep estimated preflight until an accurate counting route is available.
- The live fullscreen client launched in Docker. Session policy blocked driving its interactive stdin, so key sequences were tested offline in a Linux pseudo-terminal. The test container and temporary Compose network were removed.

#### Earlier attempts

- Docker Compose config validation and PowerShell parser checks passed. Static inspection confirmed TOML, loopback Python syntax, JSON fixtures and project source/include references. No host C++ build.
- The Docker API pipe denied access. Sandbox policy rejected a request for elevated Docker access. The Compose build stopped before compilation at the Docker Buildx lock under the user profile. Neither the C++ code nor CTest nor the TUI has run. The revised build targets a static executable in a scratch runtime. Verify it and record the toolchain image ID.
- The sandbox proxy refused the GET to the configured /v1/models URL. No live model response, inference, or tokenizer result. The configured alias is user-provided. The local server may require a different effort mapping.
- Initial development preset used an 80% trigger, 40% target, 8,192 recent tokens, 4,096 reserved and 2,048 summary maximum. The general 32k recent floor alone would exhaust the development window.
