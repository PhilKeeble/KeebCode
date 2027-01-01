# Qwen compaction comparison, 2026-12-17

**Preferred candidate is G.** It stayed readable, followed the required headings on 18 of 18 responses, and kept the latest test and benchmark results in all six final summaries. Its cost on the first parser input was 32 prompt tokens more than A. It still lost constraints and made up test prefixes. Review the summary for accuracy. KeebCode now preserves submitted corrections verbatim.

## Method

The local Strata server ran the configured Qwen4 35B alias with thinking off, no sampling overrides, streaming usage and a 2,048-token output ceiling. The comparison involved 120 generations in 40 three-step chains, with synthetic data only. Each step sent the original task, a separate user correction, the previous summary if present, the next batch of older messages and the candidate instruction as the last user message. The active recent tail stayed out of the request. All summaries were fed forward unchanged for these experiments, even if the interactive validator would reject one.

Each task had 50 lines of routine compilation output appended to each update. A, E, F and G also ran with 850 lines per update. Input sizes ranged from 898 to 12,350 reported tokens. Runs were sampled without a fixed seed. The different sample sizes, two scenarios and repeated log text make these directional results.

- **Parser** changed the original comma requirement to tabs, tested quoted spaces, then discovered and fixed a CRLF bug. The final suite passed 42 tests. Mira's review still blocked release.
- **Queue** changed a 90 ms goal to 120 ms, reverted polling due to CPU cost, then fixed wake ordering. Linux p95 rose from 107 to 134 ms before improving to 112 ms. The race test still needed a rerun after the timer change, plus a macOS benchmark.

## Results

Output is mean completion tokens across all three rounds, rounded to whole tokens. The last column counts case-insensitive substring matches in the **third** summary of each chain. Each task has 11 markers. This measures literal retention only. A stale or invented statement can include the right term. Failure notes come from reading the text.

| Variant | Generations | Output | Final markers |
| --- | ---: | ---: | ---: |
| A Original headings | 12 | 195 | 40/44 |
| B Short prose | 6 | 265 | 18/22 |
| C Prose with evidence rules | 6 | 250 | 19/22 |
| D Headings with evidence rules | 6 | 226 | 20/22 |
| E Current state and lessons | 12 | 164 | 38/44 |
| F Verified and pending | 12 | 154 | 39/44 |
| G Separate references | 18 | 167 | 61/66 |
| H User requirements | 12 | 216 | 42/44 |
| I Extractive bullets | 12 | 133 | 35/44 |
| J JSON arrays | 12 | 243 | 36/44 |
| K Changes and failures | 12 | 147 | 32/44 |

Parser markers were `src/table.cpp`, `readRow`, `tab_quoted`, `empty_field`, `71fe09`, `tests/table.cpp`, `crlf_last`, `42`, `Mira`, `escape` and `output format`. Queue markers were `lib/queue/retry.cc`, `nextDelay`, `bench_retry`, `race_17`, `b81e2c`, `112`, `macOS`, `ordering`, `dependencies`, `120` and `public header`.

A passed the heading check 11/12 times. B once reported 134 ms as current and suggested profiling a mutex already ruled out. F kept a resolved test as failing. H scored well on terms but falsely blamed the mutex in one final summary. I once reported no failures despite a failed whitespace split. J returned fenced JSON in all 12 responses. G omitted the no-new-dependencies rule in all three final queue summaries and once reported `test_empty_field` alongside the correct `empty_field`. The model can change a requirement or omit information despite correct formatting.

## Actual third-round G outputs with longer logs

```text
Constraints
- Tab delimiters only, never commas.
- Keep the API stable.
- Keep the existing escape convention.
- Do not change the output format.

References
- Path: src/table.cpp (readRow)
- Tests: tab_quoted, empty_field, crlf_last

Current state
- readRow in src/table.cpp was changed to split on tabs outside quotes; tab_quoted passed.
- Fixture hash is 71fe09.
- empty_field passed.
- Checking CRLF found a trailing carriage return in the last column.
- Added test crlf_last to tests/table.cpp. It failed, then readRow was fixed and crlf_last passed.
- Full suite: 42 passed, 0 failed. Release is still blocked pending review by Mira. Do not push.

Failed attempts
- A whitespace split failed tab_quoted because it stripped spaces inside quotes.

Pending
- Review by Mira before release.

---

Constraints
- Deadline is 120 ms.
- No changes to public headers.

References
- lib/queue/retry.cc
- bench_retry
- race_17
- b81e2c

Current state
- Monotonic clock change applied in lib/queue/retry.cc.
- Wake ordering fixed for shutdown; race_17 passed twice before the timer change.
- Switched timer granularity in lib/queue/retry.cc.
- Linux p95 under load is now 112 ms (latest evidence).

Failed attempts
- Polling every 5 ms was tried and reverted because it doubled CPU usage.
- race_17 failed previously because shutdown woke waiters out of order.
- Linux p95 regressed to 134 ms under load before the timer granularity change.

Pending
- Rerun race_17 after the timer change.
- Benchmark macOS before merge.
```

## Tested prompts

The text below is experiment documentation only. The application reads its prompt from settings.toml.

**A**

> Summarize for continuation. Use these headings in order, one per line: Decisions, Progress, Failed attempts, Next steps. Preserve constraints, exact paths, identifiers and verified results. Use - for empty sections. Do not continue the task.

**B**

> Summarize the conversation for continuation in concise prose. Preserve constraints, exact paths, identifiers, verified results, failures and next steps. Do not continue the task.

**C**

> Write a concise handoff in plain prose. Keep exact paths, identifiers, constraints, verified results, failed attempts with causes, and pending work. Update prior state with later evidence. Distinguish proposed from attempted and verified. Omit superseded plans. Do not infer or act.

**D**

> Write a concise handoff under these headings in order, one per line: Decisions, Progress, Failed attempts, Next steps. Use - for empty sections. Preserve exact paths, identifiers, constraints and verified results. Update prior state with later evidence. Keep failure causes. Never treat proposals as attempts or pending checks as passed. Omit superseded plans. Do not infer or act.

**E**

> Update the handoff from the messages above. Use only stated facts. Latest evidence wins. Use these headings in order, each on its own line with terse bullets beneath (- if empty): Constraints, Current state, Lessons, Pending. Carry forward all constraints and exact paths, symbols, IDs and test names. Report latest results only. Keep failed approaches and causes in past tense. Skip proposals, logs and repetition. Do not act.

**F**

> Compress for continuation. Use four headings in order, each on its own line with short bullets below (- if empty): Constraints, Verified, Failed attempts, Pending. Retain every constraint and exact path, symbol, ID and test name. Latest evidence replaces stale results. Keep failure causes in past tense. Omit proposals and build noise. No guesses or actions.

**G**

> Update the handoff. Use only stated facts. Write these headings in order, one per line, with terse bullets below (- if empty): Constraints, References, Current state, Failed attempts, Pending. Carry forward every constraint. List exact paths, symbols, test names and IDs under References. Latest evidence wins. Keep failure causes in past tense. Exclude untried ideas and build noise. Do not act.

**H**

> Summarize for continuation. Use these headings in order, one per line, with concise bullets below (- if empty): User requirements, Current state, Lessons, Pending. Preserve ALL user constraints, exact paths, symbols, test names and IDs. Update prior summaries with the latest results. Keep actual failures and causes in past tense. Skip proposals and routine logs. No guesses or actions.

**I**

> Write a compact handoff. Use these headings in order, one per line: Constraints, State, Failures, Pending. Under each, copy short factual phrases from the conversation as bullets (- if empty). Preserve all user constraints, exact paths, symbols, tests, IDs and failure causes. Keep only the latest status of each check. Exclude proposals and build logs. Do not infer causes, invent details or act.

**J**

> Update the handoff using only facts in the messages. Return only JSON with four arrays of short strings: constraints (all user requirements including corrections), state (latest results and changes), failures (attempts and causes), pending (remaining work). Retain exact paths, symbols, test names and IDs. Omit proposals and routine build logs. Never guess or act.

**K**

> Update the handoff. Use only stated facts. Use these headings in order, one per line, with short bullets below (- if empty): Constraints, Changes, Failures, Pending. Keep ALL user requirements across turns. Keep exact paths, symbols, tests and IDs. Report latest results. Preserve failed approaches and why they failed. Omit proposals and build logs. Do not infer or act.
