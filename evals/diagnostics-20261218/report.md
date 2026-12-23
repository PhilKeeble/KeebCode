# KeebCode skills and diagnostic trials

18 December 2026 · Qwen4 35B · xhigh · temperature 0.7 · Linux containers on Docker Desktop

**Decision for review** — Keep the explicit skill picker and the local checks for compiler errors and repeated timeouts. Keep both language servers opt-in. Test targeted diagnostics against silent controls before introducing any model feedback. The most valuable evidence from the difficult runs came from checking program behavior and looking at the output of apparently successful commands.

## What the evidence supports

Nine distinct tasks, 13 fresh sessions, 12 independent passes. Eight of nine first attempts passed. Four repeats covered CMake, MinGW, include paths and the ledger hang. There were 99 tool actions, 81 requests, 128,343 reported input tokens and 43,043 reported output tokens. The 10 writes and 9 edits all succeeded as file operations. The three failed actions were shells in the ledger runs. All 13 supplied scripts remained unchanged.

The monitor was passive. KeebCode showed observations to the operator and recorded them locally. It never sent a diagnostic message or tool to Qwen, retried a step or blocked an action. Passing tests measure what Qwen did on its own. The runs establish warning coverage, timing and overhead. They cannot establish time saved or improved success rates. There is no phase 4 feedback.

## The earlier long session

The retained December 18 author session beginning at 14:01:48.835 UTC spans about 4 hours 15 minutes, 599 requests and 612 completed tool results. I used a read-only history mount. No recorded commands or binaries ran. Timings below sum the recorded durations of individual calls.

- **Timeouts dominated.** Of 435 shell results, 113 failed and 65 explicitly timed out. Those timeouts consumed 5,777.895 seconds, about 96 minutes or 38% of the session. Sixty used the previous timeout wording. Five used an explicit duration. The third timeout came at request 96, roughly 22 minutes in. Grouping by cause would have flagged that pattern even though the commands varied. A warning cannot interrupt a single command that never returns.
- **Exit status missed compiler problems.** Sixteen successful shell results included source-located C++ errors and four more included a linker failure. Two other linker failures did return errors. The new passive check flagged all 20 successful results in [tracker replay](old-tracker.txt). A command can deliberately print an error, so this is evidence to inspect. A shell result still keeps its real exit status.
- **Exact repeats were weak.** The original tracker flagged one duplicate result, 292 bytes out of 257,780. No repeated command reached the three-call threshold within 128 actions. No single tool result crossed 32 KiB. This misses near-duplicates, status polling with changed arguments, reasoning and the cost of resending context. The 113 whole-file writes contained 113 distinct contents across their respective paths. Rewrites can be expensive without being identical.
- All 13 failed writes and 10 failed edits used the old prior-read or missing-target rules. Those rules had already been removed. One failed shell included a Python ValueError. The saved log did not contain a comparable set of directly written Python snapshots. No historical Pyright recovery rate can be inferred.

### Would clangd have seen those C++ errors?

Of 32 compiler error locations in 16 successful shell results, 28 in 13 results could be associated with earlier saved file snapshots. I reconstructed only directly recorded text writes and unambiguous edits under an isolated directory. I matched by basename and exact line number. I ran fresh clangd instances on those snapshots with networking disabled. I did not rebuild the historical project. Commands can change files without a saved snapshot. The original compiler flags, generated sources, historical working directory and precise file revisions are not all recoverable. A line match is a proxy and can reflect a different error.

| Setup | Same-line matches | Results with a match | Total clangd errors | Missing-include errors |
|---|---:|---:|---:|---:|
| [C++20 fallback](clangd-default.txt) | 10/28 | 6/13 | 154 | 8 |
| [Workspace and observed header directories](clangd-headers.txt) | 16/28 | 7/13 | 26 | 0 |

The biggest improvement was removing cascades caused by missing includes. The comparison used all previously saved header folders and the workspace. The interactive observer uses bounded hints, can miss files and can receive updates later. Treat those results as an offline comparison. Neither method catches every overload, link or logic problem. See [source reconstruction](historical_lsp.py), [event analysis](historical.py) and [C++ tracker replay](replay.cpp).

## Fresh coding cases

- **C++ sum.** clangd found the missing numeric header symptom and an unused include 1.49 seconds before the model wrote its fix. A separate 64-bit sum check passed. Type analysis alone would not establish overflow safety.
- **Python currency.** Pyright found a float return where an integer was declared. The replacement passed the independent tests. Pyright also raised a new warning about comparing the exponent of a non-finite Decimal to an integer. This is outside the tested finite currency inputs. Surfacing every remaining warning could divert the task.
- **Mixed pipeline.** This session used the picker to attach [Check](skills/Check.md). Pyright reported three related issues with the list element types and join, then cleared them. clangd saw no error in the C++ code that stopped reading at a comma. A second row with different values verified the fix. This run tested skill delivery, without a paired measure of skill effectiveness.
- **Range merge.** Both Python revisions were clean to Pyright despite a real ordering, adjacency and containment bug in the original. An independent test included unsorted inputs and verified the input was preserved.
- **CMake and Windows.** Fallback C++ initially reported an undefined STEP macro and missing Windows headers in valid builds. The repeats resolved these by waiting for the compilation database and using MinGW settings respectively. In the CMake repeat, the result arrived after the check had run. Windows verification included MinGW compilation and a separate native length test with a stub type. No Windows executable ran.
- **Ledger.** clangd flagged the initial return type mismatch in both sessions. In the first, it flagged an oversized integer literal in the new code, shortly before GCC warned about it. Qwen also tried a nonexistent working directory. After recovery the test hung. The harness trial watchdog cancelled at 110 seconds and independent verification timed out after 15 seconds. The generated loop on line 44 never updated its counter. A [separate clang-tidy experiment](tidy.txt) with only `bugprone-infinite-loop` identified that exact loop. It fired on one of ten generated C++ revisions. Median runtime was 1.07 seconds, range 0.79–2.41 seconds. That check is available in the container and is not run automatically. A fresh attempt with a 165-second ceiling completed in 91 seconds. The model corrected its own wrong expected value for 007 after a failed Python test. Pyright had reported clean code throughout that test revision. Independent signed-boundary and invalid-input cases passed.
- **Stale build.** The synthetic direct compile → source change → old executable case was detected. The real cache task used a prebuilt artifact, a changed header and a shell script. The observer missed it. Qwen diagnosed it through behavior and passed checks for no-op builds, header changes and deletion of the executable. Avoid broad claims about dependency correctness.
- **Masked failure.** Both header runs surfaced a successful shell command containing actual compiler errors. The first had misleading missing-include noise. The repeat used inferred include flags, found both incorrect member names and cleared them after editing. The repeat also read the header directly, so the model's path differed. A separate scripted test covers an unnamed header in inc/.

## Sessions

Each link opens the original local JSONL. Seconds are recorded turn duration. Sent and received are cumulative for the turn. RSS is sampled per process in MiB. Shared pages can be counted in multiple processes. A dash means that process was not sampled. The TUI itself peaked around 3 MiB. RSS is not the total incremental cost to Docker.

| Session | Check | Seconds | Actions | Failed | Sent | Received | clangd | Pyright |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| [cache](sessions/cache/2026-12-18T22-48-31.891Z.jsonl) | pass | 56.1 | 12 | 0 | 17,142 | 7,631 | 248 | – |
| [cmake](sessions/cmake/2026-12-18T22-42-23.536Z.jsonl) | pass | 6.0 | 6 | 0 | 5,660 | 328 | 234 | – |
| [cmake-b](sessions/cmake-b/2026-12-18T22-45-56.630Z.jsonl) | pass | 4.9 | 6 | 0 | 5,672 | 314 | 198 | – |
| [cpp](sessions/cpp/2026-12-18T22-41-16.819Z.jsonl) | pass | 9.4 | 5 | 0 | 5,488 | 810 | 259 | – |
| [headers](sessions/headers/2026-12-18T22-53-47.258Z.jsonl) | pass | 12.3 | 8 | 0 | 9,431 | 1,133 | 238 | – |
| [headers-b](sessions/headers-b/2026-12-18T22-55-19.276Z.jsonl) | pass | 9.5 | 8 | 0 | 6,792 | 964 | 236 | – |
| [ledger](sessions/ledger/2026-12-18T22-46-06.340Z.jsonl) | timeout | 110.2 | 9 | 2 | 10,579 | 10,936 | 271 | 137 |
| [ledger-b](sessions/ledger-b/2026-12-18T22-49-33.776Z.jsonl) | pass | 91.3 | 15 | 1 | 37,572 | 15,726 | 271 | 150 |
| [logic](sessions/logic/2026-12-18T22-42-09.330Z.jsonl) | pass | 10.1 | 6 | 0 | 5,626 | 1,125 | – | 126 |
| [mixed](sessions/mixed/2026-12-18T22-41-49.487Z.jsonl) | pass | 15.1 | 8 | 0 | 8,770 | 1,461 | 235 | 132 |
| [python](sessions/python/2026-12-18T22-41-31.195Z.jsonl) | pass | 12.6 | 6 | 0 | 5,239 | 1,508 | – | 127 |
| [windows](sessions/windows/2026-12-18T22-42-34.781Z.jsonl) | pass | 7.8 | 5 | 0 | 5,203 | 490 | 225 | – |
| [windows-b](sessions/windows-b/2026-12-18T22-45-42.181Z.jsonl) | pass | 7.7 | 5 | 0 | 5,169 | 617 | 314 | – |

[CSV](runs.csv) · [Independent checks](verification.txt) · [Tasks and driver](driver.py) · [Trial settings](settings.toml) · [Focused checker](tidy.py)

The driver launched the actual TUI on a PTY, with one ephemeral workspace and an isolated history directory per case. The tasks were synthetic. The driver contained independent checks, so this was a development trial rather than a blind benchmark. The model had no need to access the driver. The first ledger run used the earlier 110-second watchdog. Later cases used 165 seconds. Those are external evaluation limits. They do not change the default shell behavior.

## Proposed decisions

1. Keep skills and history. No memory search. Keep local compiler-output alerts, timeout counts and byte totals. Move tiny exact-repeat notices to the inspector if the trial proves distracting.
2. Keep language servers off by default. Start only requested languages for coding sessions. Prefer real build settings and label inferred ones. Leave CMake results pending when no trustworthy flags are available. Avoid adding broad project scans.
3. Test the single loop check on more generated code, especially after a hang. Include a control with no feedback, a condition with high-confidence compiler or timeout evidence and a condition adding only relevant new diagnostics. Compare time to first passing independent check, regressions, tool calls, context traffic, memory and distractions. Agree the exact model-facing payload and timing first.
