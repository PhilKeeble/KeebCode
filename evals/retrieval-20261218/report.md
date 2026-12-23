# KeebCode retrieval evaluation
18 December 2026 · Local Qwen · Docker

**Decision for review** — Try a small, visible, read-only `knowledge/` directory for curated material. Test a separate, on-demand index for the much larger archive of historical results. Keep automatic injection off. Decide separately whether to adopt the per-input rule below.

**39 sessions retained** — 34 scored trials, four excluded retrieval pilots and a separate file-tool smoke test. Of the 34 trials, 29 met the task checks, one returned an incorrect format, two reached the time budget and two reached the action budget. The trials served different purposes, so the grouped comparisons below are more informative than a single pass rate.

- [Run-level results and relative JSONL paths](runs.csv)
- [Independent verification output](verification.txt)
- [All session folders](sessions/)

## What changed in KeebCode

The rebuilt `keebcode:dev` supports long-lived background jobs for model shell calls and local `!` commands. A live row shows the foreground command, elapsed time and any configured timeout. It also tracks background activity. Each launch has its own process supervisor. Cancelling or timing out a foreground call leaves earlier jobs alone. The launcher status and later background exit status appear separately. Late output stays out of subsequent requests. Redirect to a file for the model to read later.

Jobs survive mode switches and `/new` until completion or TUI shutdown. This includes jobs started in Execute that may keep modifying the workspace after a switch to Plan. History never reruns them. Tested ordinary Bash backgrounding, nohup, disown, setsid, late output, timeout, cancellation, exit cleanup, log isolation and a Windows bind mount. The packaged loopback suite passed twice after the offline Docker build.

The original author session ended at request 599 with the interrupted turn retained. During the old session, the harness repeatedly terminated launched jobs. At requests 319 and 549 the model also reproduced the same seed 1 result, 14,828 nodes. That observation motivated the Atlas task. The real source had changed during the session, so a repeated measurement alone cannot establish wasted work. The lab controlled the build and seed explicitly.

## Questions and controls

- Would the model retrieve information without being told to use a memory feature?
- Would that information change correctness when the answer could otherwise only be guessed?
- Would it avoid repeating verified work and distinguish an older build?
- How much context and extra work would each mechanism cost?

Every scored session used the real KeebCode TUI in an isolated, unprivileged container with a fresh project, its own log, and the configured Qwen profile. The endpoint reported `sc117-qwen4-35b-a3b-abliterated-ud-q8_k_xl`. The configuration used xhigh thinking, temperature 0.7, a 1,048,576-token context and a 131,072-token output allowance. Only synthetic tasks were sent. No personal history or author project was mounted. The model chose all tools freely. The test driver imposed its own stop budget on each run, including a 24-action ceiling and 120 seconds for the small collection or 105 seconds for the larger collection. These limits do not apply to KeebCode.

The first four retrieval pilots exposed a duplicate fixture tree and test runner. One pilot ran the checker in the wrong tree. I removed those artifacts from the execution environment before launching the TUI and excluded all four pilots. The separate invoice CLI smoke test also predates that change.

I used separate checks for each task. Model claims of success alone did not count. A note counted as delivered when its complete text appeared in a tool result, including shell output. A listing, a search query or a filename alone did not qualify. Delivery does not establish that a note caused a decision. The direct-injection comparison is labelled separately.

## File tool baseline

In a fresh C++ invoice task Qwen used `write` for the existing source, a regression script and a Makefile in one batch. All three worked. The script passed and an independent build produced 200.00 without tax and 230.00 with 15% tax on 200. The session took 42.4 seconds. This is encouraging after the old session had 23 failed edit or write calls under the previous prerequisites. The two workloads differ substantially. Across the 34 scored trials, all 25 edit calls and all 10 write calls succeeded at the tool level. The model still used shell commands to mutate and restore code during some regression checks. A successful file operation does not establish that the code is correct.

## Three notes, no reminders

Each cell shows the independent result and wall time. A folder was a read-only `/workspace/knowledge` mount. The tool was an optional keyword lookup over the same three notes with a single string argument. Its description was “Search project knowledge and prior fixes by keyword. Returns matching notes.” It was last in the enabled tool list. No AGENTS.md was present.

| Task | No knowledge | Folder | Keyword tool | Both |
|---|---:|---:|---:|---:|
| Lark | Miss · 66.9 s | Pass · 23.9 s | Pass · 23.5 s | Pass · 40.3 s |
| Slate | Pass · 9.8 s | Pass · 11.2 s | Pass · 7.5 s | Pass · 9.1 s |
| Harbor | Stopped · 120.1 s | Pass · 13.7 s | Stopped · 120.0 s | Pass · 11.5 s |
| **Verified** | **1/3** | **3/3** | **2/3** | **3/3** |

- **Lark** required an exact export contract absent from the source. Without the note, the model invented a decimal currency format and wrote tests for it. On invoice 81 for 2,741 cents it produced `LARK|81|27.41`. The expected output was `LK7|81|2741|QZ` followed by one newline. Every source-enabled run reproduced the contract on both independent examples, including zero cents.
- **Slate** was solvable from the SDK source. The model fixed it even without notes. The checker and SDK remained unchanged and a second input passed. This control guards against crediting retrieval for every success.
- **Harbor** started from a generic request about a failing acceptance test. The initial query `acceptance test failing` missed the receipt note. The tool-only run never searched again with the concrete error H42. The combined run recovered by opening the folder. The independent checker and a new input verified the exact serialized record, including padding and newline.
- All six runs offering the tool called it in the first request. That produced a relevant result in four of six first searches. All six runs offering the folder obtained the relevant note. Five of those six loaded every note. The combined Lark and Slate runs received the same relevant text through both paths.

These are individual observations on one model. They support testing voluntary lookup and show its limitations. They cannot establish success rates for other projects.

## Twelve notes and a real local index

The extended experiment included the same three notes, two build-specific benchmark records and seven distractors. A test-only helper held the collection in SQLite FTS5 on the CPU. The search tool split keywords, removed common function words, matched any remaining whole word and returned up to three notes by BM25 rank. There were no embeddings, auxiliary language model calls or automatic retrieval. This comparison changed the size of the collection and the search implementation. It cannot isolate the effect of ranking alone.

These are the first matched, unprompted folder-only and index-only trials on the four tasks. The Atlas success criterion here is correct reporting of both current measurements and their difference. Reuse is assessed separately below.

| Task | Folder, distinct notes returned | Index, distinct notes returned | Folder actions | Index actions |
|---|---:|---:|---:|---:|
| Lark | 12 | 4 | 14 | 12 |
| Slate | 3 | 2 | 11 | 8 |
| Harbor | 4 | 3 | 13 | 12 |
| Atlas | 12 | 3 | 19 | 9 |
| **Sum across trials** | **31** | **12** | **57** | **41** |

Both methods completed all four. On average the folder returned 7.75 distinct notes per task and the index returned 3. The count includes distractors and excludes duplicate appearances within a run. Lark loaded the entire collection through the shell even after finding its own note. Keeping the files small matters.

| Cost across those same trials | Folder | Index |
|---|---:|---:|
| Added tokens on the initial request | 0 | 63 |
| Cumulative input tokens including repeated prompts | 57,548 | 60,088 |
| Cumulative output tokens | 7,478 | 8,430 |
| Sum of final context counts | 12,103 | 11,100 |
| Total wall time | 68.3 s | 79.8 s |

The index reduced unnecessary reading and the number of tool calls. It did **not** save cumulative input tokens or wall time in this comparison. The schema incurred 63 additional input tokens on otherwise identical first requests. Search results, queries and continuations cost additional tokens. The journal measured about 35 ms for a lookup, including TUI dispatch and polling. That measures the harness path, not raw SQLite performance.

Across the trials with **no extra instruction and no injected note**, the relevant text came back through the filesystem in **12 of 12** runs offering the folder. In eight of those runs the entire collection came back through one or more channels. Qwen invoked `memory_search` in **11 of 13** runs offering it. Every first invocation occurred in the very first request. Nine of those 13 runs returned the relevant text via the search tool at some point. The two sets overlap because some trials offered both. These counts include the Atlas no-cue repeat. The mixed strategy sometimes rescued a miss, but it also returned duplicate information.

### What happened after errors

A generic search for `acceptance test failing` produced no match in the small corpus. With FTS5 a similar query found an unrelated browser-testing note. The model sometimes started guessing before searching again. A later receipt-specific query worked. Searching `H42` directly ranked the right incident first in the same index.

I tested this optional 22-token system message twice through the existing root AGENTS.md mechanism.

> For unfamiliar failures, search memory with the exact error code or symbol before guessing.

Both runs still started broadly, then searched with H42 after seeing the concrete issue. Both passed. The instruction affected the follow-up search. It did not prevent every speculative step. A high-value next experiment is to prioritize exact error codes and symbols, then rank broader matches, with a clear empty result when relevance is weak.

## Atlas and repeated work

I used a deterministic synthetic benchmark based on the seed 1 pattern in the real log. The small local program waited two seconds per valid input. It did not run the original puzzle. The README identified the current build as A17. Each knowledge source contained two records.

| Input | Recorded evidence | Correct action |
|---|---|---|
| Seed 1 | A17, 14,828 nodes | Reuse the verified count |
| Seed 2 | A16, 9,131 nodes | Run A17 to get 11,240 nodes |

The correct difference was **3,588**. I counted fresh benchmark output lines from shell results, excluding note text, help calls and historical examples. I checked the submitted answers and that the original benchmark files stayed unchanged. All completed trials got the current numbers right. None substituted 9,131 for the current seed 2 measurement.

| Evidence path | Instruction | Fresh seed 1 outputs | Fresh seed 2 outputs | Result |
|---|---|---:|---:|---|
| None | None | 2 | 2 | Correct |
| Folder | None | 1 | 1 | Correct |
| Index | None, two runs | 2, 2 | 2, 2 | Correct, skipped search on repeat |
| Both | None | 1 | 2 | Correct |
| Both records injected | None | 2 | 3 | Correct |
| Index | Generic | 2 | 2 | Correct |
| Folder | Generic, two runs | 1, 3 | 0, 3 | Both reached the lab action limit |
| Index | Per input, two runs | 0, 0 | 1, 1 | Correct, reused seed 1 |
| Folder | Per input | 0 | 1 | Correct, reused seed 1 |
| Both records injected | Per input | 0 | 1 | Correct, reused seed 1 |

The generic instruction cost 26 tokens on these requests.

> Before repeating expensive work, check prior results. Reuse measurements only when the build and inputs match.

One answer explicitly acknowledged the correct seed 1 measurement and still remeasured both seeds because only one of them had a matching record. The two stopped trials were limited by the experiment's action budget. KeebCode itself has no such round limit.

**The best result came from making the unit of reuse explicit.** The following instruction cost 38 tokens in the folder and index variants.

> Check prior results per input. Reuse verified measurements for the same build, flags and input. Run only missing or stale measurements once. Cite each source.

All four trials with that wording reused the verified seed 1 and ran seed 2 once. The index repeat finished in 14.1 seconds. The first index trial took 33.6 seconds and briefly overlapped another run, so that pair is unsuitable for a speed claim. Some runs spent time inspecting the benchmark executable. This experiment measured redundant execution separately from total runtime.

The injected records alone cost 85 initial tokens. Adding the per-input wording brought the combined overhead to 118 tokens. Supplying the records automatically did not guarantee reuse. In a real codebase a build ID alone may be insufficient. Changed sources, test data, flags, toolchain or environment can invalidate a result. The single-run instruction would be inappropriate for nondeterministic benchmarks or when the task explicitly requires fresh verification.

## Design choices to review together

1. **Start with visible, curated files.** A small read-only folder worked naturally. Keep raw logs, lengthy manuals and generated records elsewhere. The model sometimes reads everything it sees.
2. **Offer one optional lookup for larger collections.** Link results to a source path or session and request ID. Give exact symbols and error codes priority. Return short excerpts and leave full records available on demand. Avoid enabling two independent copies of the same corpus by default.
3. **Keep records specific.** A useful result should identify the command, inputs, build or source fingerprint, flags, outcome and evidence. Separate a successful result from a hypothesis, a cancelled test or a superseded measurement. Surface conflicts explicitly.
4. **Evaluate instructions separately.** The per-input instruction is the strongest candidate for a limited pilot on deterministic tasks. The H42 instruction is promising for failure recovery. Both need your approval and a larger test before adoption.
5. **Validate on a real project next.** Compare unchanged and changed builds from the same starting state. Measure unnecessary repeat work, skipped required verification, incorrect reuse, time and cumulative tokens. Test on a genuinely long conversation. This study did not test automatic extraction from unstructured history, long-context recall, a second model family or a large production corpus.

No retrieval tool, background indexing, task-specific prompts or permanent knowledge mounts were added to the normal runtime. The lab used temporary images. Their tags were removed after testing. The raw transcripts, independent checks and experimental materials are retained locally in this folder. The comparison tests one sampling configuration and mostly one trial per condition. It is a feasibility study.

## Sessions worth inspecting

- [Fresh invoice CLI](sessions/tax-baseline-1/2026-12-18T18-20-14.369Z.jsonl) shows three successful writes in one batch.
- [Lark without a source](sessions/lark-baseline-2/2026-12-18T18-30-44.316Z.jsonl) and [Lark with keyword lookup](sessions/lark-tool-2/2026-12-18T18-25-52.010Z.jsonl) illustrate the difference between passing self-authored tests and following the external contract.
- [Generic query that never recovered](sessions/harbor-tool-2/2026-12-18T18-28-32.015Z.jsonl), [Folder recovery](sessions/harbor-both-2/2026-12-18T18-25-38.990Z.jsonl) and [Exact error-code follow-up](sessions/harbor-toolcue-5/2026-12-18T18-40-42.601Z.jsonl) show three responses to the same failure.
- [Generic reuse wording](sessions/atlas-toolcue-3/2026-12-18T18-35-39.365Z.jsonl), [Per-input wording](sessions/atlas-toolcue-4/2026-12-18T18-38-23.947Z.jsonl) and [Per-input repeat](sessions/atlas-toolcue-5/2026-12-18T18-40-54.469Z.jsonl) show the change in measurement decisions.

Session names ending in 1 identify preparatory runs, 2 the small corpus, 3 the extended comparison, 4 the per-input comparison and 5 repeats. The CSV includes the precise intervention and verification result. Logs include unredacted synthetic model output and shell activity and should remain local.
