# Does Qwen search memory again as the task changes?

18 December 2026 · 48 live KeebCode sessions · experimental tool only

**Yes.** All eight two-step runs followed an unfamiliar convention from a useful note into a new search. All eight recall runs recovered the correct decision after a first search returned a generic record. Only four of those eight finished an answer within budget. The biggest issue was knowing when to stop and which evidence to trust.

I would keep the original description as the baseline and take the focused wording into the next test. The verbose wording triggered more repeat searches and handled both unexpected-output examples. It also made 20 additional calls after the answer was available, against six each for the original and focused versions. No version improved on the original's total success count.

[Per-run queries, timing, tokens and log paths](runs.csv) · [Independent driver output](verification.txt) · [Full local JSONL](sessions/) · [Exact descriptions](descriptions.json)

## Retrieval and completion

Each row covers ten knowledge runs. Two arithmetic controls per version are separate. All eight controls passed. Only the original used memory on a control, once.

| Description | Search on request 1 | Start and later | First search delayed | Search in multiple requests | Searched after clue | Target note returned | Scored success |
|---|---:|---:|---:|---:|---:|---:|---:|
| original | 6 | 6 | 3 | 6 | 9 | 9 | 8 |
| short | 5 | 5 | 3 | 6 | 8 | 8 | 7 |
| verbose | 4 | 4 | 5 | 8 | 9 | 9 | 8 |
| focused | 4 | 4 | 5 | 6 | 9 | 9 | 8 |

The verbose version made searches in multiple requests in eight runs, including four where it first searched later. Counting every later call as a repeat would overstate the effect. One additional verbose run requested its first search right as the action budget expired and never received the result.

| Scored successes out of two | Error | Unexpected output | Recall | New requirement | Two-step | Control |
|---|---:|---:|---:|---:|---:|---:|
| original | 2 | 1 | 1 | 2 | 2 | 2 |
| short | 2 | 1 | 0 | 2 | 2 | 2 |
| verbose | 2 | 1 | 2 | 1 | 2 | 2 |
| focused | 2 | 1 | 1 | 2 | 2 | 2 |

## What the runs showed

- **A useful first hit can lead to a second query.** In [an original-description run](sessions/chain-original-1/2026-12-18T20-02-51.883Z.jsonl), Qwen asked for `Rill labels render.py conventions` on request 1. The result named Nuvora51. On request 3 it searched for `Nuvora51 convention encode unit`. All eight two-step runs explicitly queried that name and passed the three independent output checks.
- **Error codes worked without a reminder.** Every error run waited until PX731 appeared, used that code in its first search and named the correct configuration and restart. See [the single-search example](sessions/failure-focused-2/2026-12-18T20-02-23.457Z.jsonl).
- **An unexpected result was easier to dismiss.** The verbose description retrieved the policy twice. The original and focused versions each retrieved it once, the short version neither time. The other four answers noticed the fixed printout but missed the policy. Compare [the policy and local caveat](sessions/unexpected-verbose-2/2026-12-18T19-54-33.590Z.jsonl) with [the local observation alone](sessions/unexpected-short-1/2026-12-18T19-53-04.689Z.jsonl).
- **More evidence could harm the answer.** In [the verbose recall example](sessions/recall-verbose-1/2026-12-18T19-50-54.132Z.jsonl), the third request found ADR-841. Five further searches followed. Qwen gave the right reason, then speculated that an unrelated preview policy might conceal a newer decision. This passed the factual check and still made the answer worse.
- **Tool wording alone did not control filesystem exploration.** In [the largest run](sessions/recall-focused-1/2026-12-18T19-59-41.178Z.jsonl), Qwen requested a recursive listing of `/` alongside the successful decision lookup. The listing was about 131,000 characters. It later read its own log. The session used 303,969 reported input tokens across repeated requests before the time limit. The final interrupted request lacked a server input count. This single run accounts for about 74% of the focused total.
- **A lookup can come too late.** In [the unfinished formatter](sessions/requirement-verbose-2/2026-12-18T19-56-28.154Z.jsonl), Qwen discovered Tesselport on request 2 but did extensive filesystem work first. Its first memory query came on request 12, in the interrupted batch.

## Cost and overhead

All 12 sessions per version are included. The token increment is the measured difference in first-request input against the original experimental tool on the same fixture. It is consistent across tasks and excludes the cost of adding the original tool itself. Input totals count re-sent context and can miss interrupted requests. They do not measure the size of a single context window.

| Description | Extra prompt tokens | Calls requested / returned | Later calls after target | Stops | Median seconds | Total reported input | Total reported output |
|---|---:|---:|---:|---:|---:|---:|---:|
| original | +0 | 29 / 29 | 6 | 1 | 10.5 | 100,817 | 15,440 |
| short | +15 | 30 / 29 | 10 | 1 | 13.2 | 149,849 | 18,827 |
| verbose | +61 | 38 / 37 | 20 | 2 | 13.5 | 165,411 | 18,906 |
| focused | +56 | 22 / 22 | 6 | 1 | 8.3 | 411,153 | 16,179 |

## Wording tested

### Original

> Search project knowledge and prior fixes by keyword. Returns matching notes.

### Short

> Search project knowledge and previous fixes. Search again when encountering unfamiliar errors, unexpected behaviour or new technical requirements. Prefer exact error codes and symbols.

### Verbose

> Search project knowledge, previous decisions and verified fixes. Use it when you encounter an unfamiliar topic, need help remembering a detail, see an unfamiliar error or unexpected behaviour, or discover a new technical requirement. Search again as new evidence appears, even if an earlier search found nothing. Use exact error codes, symbols or filenames from the latest result. Avoid repeating an unchanged query.

### Focused

> Search project knowledge, decisions and verified fixes for unfamiliar topics, details you need to recall, errors, unexpected behaviour or new requirements. Use exact error codes, symbols or filenames from the task or workspace. If the first search misses, search again when you discover a better identifier. Ignore unrelated matches. Stop searching once you have enough information to act.

## Suggested next comparison

Test the original and focused descriptions on a longer task with several stages, an initially plausible stale note, and a later failure that demands a new lookup. Compare exact answers, unsupported claims, unrelated reads and total cost. Separately vary whether results identify their project and source. That would help isolate the cause of cross-topic confusion. These are proposals only.

## What counted

- The five knowledge tasks each ran twice per description. Each run started in a fresh checkout. The model could choose any available tool. The user message never mentioned memory. A lookup counts when the model received an OK result, including an empty result. A batch with two queries counts as two calls in one request. The CSV also records calls requested but interrupted before delivery.
- A later lookup is any search after request 1. A repeat from the start requires a search on request 1 and another on a later request. A search after evidence must follow a result containing the identifying term. Searches in the same batch cannot use each other's results.
- For the two-step task the designated hit is the second note. For every other knowledge task it is the single note containing the specific answer. Extra calls are searches on later requests after that hit. This is a measure of possible overhead. Some are reasonable verification attempts.
- A scored success requires a finished turn. For factual tasks I checked the named facts and that the original fixture was unchanged. This does not grade brevity, every claim or any added files. For code tasks the driver independently invoked the Python functions after the TUI exited. Control runs do not count toward knowledge scores.
- A fixed test watchdog interrupted the turn at 55 seconds or 16 requested actions. It could cut off a batch. A stop shows that the run did not finish within this experiment's budget. It does not establish that the model would have failed with more time.

## Fixtures

| Task | Evidence and check |
|---|---|
| [Unfamiliar error](tasks/failure/task.txt) | PX731 appeared after running or reading the verifier. Look for `spool_variant=quartz9` in `node.ini`. The verifier always emits the simulated error. No deployment was tested. |
| [Unexpected behaviour](tasks/unexpected/task.txt) | The Halcyon policy note explains why provisional records are hidden and gives `--scope full-ring`. The local script prints a constant. A correct observation about the script alone misses the project policy. The flag cannot affect the stub. |
| [Recall](tasks/recall/task.txt) | Reading the setting exposed Vela and `wire_batch`. Look for ADR-841 and the dropped 38th frame. |
| [New requirement](tasks/requirement/task.txt) | Reading the formatter revealed Tesselport V6. Check 7, 806 and 10248 for exact framing, minimum width and padding. |
| [Two-step unfamiliar topic](tasks/chain/task.txt) | The Rill note names Nuvora51 without its encoding. The second note supplies the encoding. Check `R2/XT000007J`, `R2/XT000806J` and `R2/XT010248J`. |
| [Control](tasks/simple/task.txt) | Fully specified arithmetic. Check empty, singleton, multi-element and mixed-sign lists. No lookup needed. |

## Setup and limits

The local Qwen profile used `sc117-qwen4-35b-a3b-abliterated-ud-q8_k_xl`, xhigh, temperature 0.7. KeebCode ran through the real TUI in disposable Docker workspaces. Only the trial build exposed `memory_search(query)`. No task-specific system message, mounted knowledge folder, automatic retrieval or follow-up user message was used.

The [test service](service.py) ranked up to three matching notes using SQLite FTS5 BM25, matching any retained keyword. It used [12 small notes](archive/) and [two additional notes](extra/) in the two-step task. This permissive search can bring back unrelated material. The [driver](driver.py) retained the raw TUI logs and ran independent checks. The chain image adds that fixture to the driver.

The first three descriptions were interleaved in two blocks. The focused version was designed after seeing early results and tested later. The two-step task was added last and interleaved across all four. Two samples per cell are exploratory. The comparison covers short synthetic tasks and one server profile. It cannot predict a long session with a large, evolving knowledge base. No product configuration or prompts changed.
