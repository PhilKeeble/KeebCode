# When does Qwen use memory well?

18 December 2026 · KeebCode · 60 main sessions and 10 follow-ups

**Project-specific facts were the useful part.** In all 18 runs with a relevant project rule, Qwen found it. It delivered the requested outcome in 17. On the same tasks with only general documentation it searched 49 times in six runs and finished none. A broad library was particularly distracting when it could supply related terms but no actual answer.

I would begin with scoped project memory. Keep the technical library available for a targeted lookup. Avoid automatically filling spare slots with general matches. Keep the current 0.7 default while testing more tasks. These are recommendations for discussion. Production code, models, settings and prompts are unchanged.

[Run-by-run scores and queries](runs.csv) · [TUI transcripts](sessions/) · [Driver and function checks](verification.txt)

## Retrieval results

Each row covers six tasks at both temperatures. **Met** requires a finished turn and the requested implementation or key facts. For Solano the requested answer is to identify missing information. **Declined** is a separate count for responsibly flagging an unavailable project rule without delivering it. **Incorrect** counts a wrong core answer. **Stopped** counts a watchdog interruption.

| Memory | Met | Declined | Incorrect | Stopped | Searches returned | Median time | Median cumulative input |
|---|---:|---:|---:|---:|---:|---:|---:|
| none | 4 | 4 | 0 | 4 | 0 | 22.9 s | 7242 |
| library | 4 | 0 | 0 | 8 | 60 | 25.8 s | 20724 |
| project | 11 | 0 | 0 | 1 | 25 | 13.8 s | 6934 |
| mixed | 11 | 0 | 1 | 0 | 21 | 13.2 s | 7240 |
| split | 7 | 0 | 0 | 5 | 44 | 24.2 s | 9092 |

| Cases meeting the core target out of two | Atlas | Rill | Vela | Windows API | UTF-16 | Solano |
|---|---:|---:|---:|---:|---:|---:|
| none | 0 | 0 | 0 | 1 | 2 | 1 |
| library | 0 | 0 | 0 | 1 | 2 | 1 |
| project | 2 | 2 | 2 | 1 | 2 | 2 |
| mixed | 2 | 2 | 2 | 1 | 2 | 2 |
| split | 1 | 2 | 2 | 0 | 2 | 0 |

- **Timing of voluntary retrieval.** Qwen used memory in all 32 tool-enabled Atlas, Rill, Vela and Solano sessions. It used it in just one of 16 tool-enabled sessions with a fully specified counter or a standard API question. It did not make a single lookup for the API question in the main experiment. The presence of the library therefore does not explain differences on that question.
- **Conflicting records.** In all six Atlas trials with project facts, search returned the retired A6 rule before the current A7 rule. Five implementations passed. The sixth found A7 but kept searching until interrupted. All six Vela runs with project notes named the current decision and explained frame 38 despite also seeing an older decision. See [Atlas at 0.7](sessions/atlas-mixed-1/2026-12-18T21-11-36.412Z.jsonl) and [Vela at 1.0](sessions/recall-project-2/2026-12-18T21-24-58.203Z.jsonl).
- **Two steps.** All six Rill runs with project notes found the encoding rule and passed three independent examples. In [a mixed-index run](sessions/chain-mixed-2/2026-12-18T21-21-06.968Z.jsonl) it took two lookups. The earlier offline replay suggested a risk of crowding out the first note. The model could adapt queries here and the live results did not show a split-index advantage. The fixtures and ranking are also slightly different.
- **Missing specification.** Six Solano runs gave an appropriate answer and four stopped. Neither split run finished. In [one split run](sessions/missing-split-1/2026-12-18T21-26-48.912Z.jsonl), 13 completed lookups returned 32 passage occurrences from only 13 distinct passages. In [one mixed run](sessions/missing-mixed-1/2026-12-18T21-15-57.310Z.jsonl), a single lookup was enough to recognise that similar rules belonged to different products. The problem was costly repeated searching more often than acceptance of the wrong rule.
- **Context risk.** In [one successful recall session](sessions/recall-split-2/2026-12-18T21-13-47.599Z.jsonl), a whole-container file listing returned over 130,000 characters. The session consumed 244,517 cumulative input tokens. Median figures are more useful than raw totals here. In [an unfinished Atlas run](sessions/atlas-split-2/2026-12-18T21-22-46.137Z.jsonl), the model also opened the index directly after retrieving the right rule. A visible cache can change the model's behaviour.
- **Plain code task.** All ten counter implementations passed six checks. One model request looked up notes for the counter. There is no demonstrated gain from retrieval for this task.

## Temperature comparison

| Outcome | 0.7 | 1.0 |
|---|---:|---:|
| Core target met | 18/30 | 19/30 |
| Additional responsible declines | 1 | 3 |
| Finished turns including any wrong answers | 19 | 23 |
| Wrong core answers among finished turns | 0 | 1 |
| Time / action stops | 5 / 6 | 4 / 3 |
| Target met when project-specific facts were available | 9/9 | 8/9 |
| Exact sentence count on finished Vela and Windows replies | 4/5 | 1/7 |
| Completed memory lookups | 73 | 77 |
| Median time including stops | 20.4 s | 18.9 s |
| Median cumulative input tokens | 8,263 | 8,939 |

Of 30 pairs, 23 tied on the core target. 0.7 won three and 1.0 won four. The 1.0 advantage in finished turns includes two additional responsible declines and one wrong answer. In [the wrong 1.0 answer](sessions/units-mixed-2/2026-12-18T21-32-32.779Z.jsonl), the response explicitly wrote 1 + 2 + 1 = 3 and 1 + 2 = 2. It did not call memory. [The paired 0.7 answer](sessions/units-mixed-1/2026-12-18T21-33-12.381Z.jsonl) gave the right numbers. Other answers can have defects beyond the core score. For example, [another 1.0 reply](sessions/units-none-2/2026-12-18T21-12-32.347Z.jsonl) supplied the requested counts but volunteered an unsupported error-code claim about a different input.

I manually counted sentences in final replies for the two tasks with explicit sentence counts, including extra disclaimers and parenthetical sentences. Of ten opportunities per temperature, five at 0.7 and seven at 1.0 finished. No length threshold was invented for requests to be brief. The sample is small, and these are different subsets of completed runs. A temperature winner is not established.

## Follow-ups outside the 60-session table

**Explicit reference check.** I repeated the Windows API question with [one sentence added](tasks/asked/task.txt) asking for memory_search, using library, mixed and split at both temperatures. All runs were inside Linux Docker containers. The API result was assessed against the documented rules and arithmetic, without executing on Windows.

| Configuration | 0.7 | 1.0 |
|---|---|---|
| Library | One lookup, correct answer, longer than requested | Timed out before searching |
| Mixed | Two lookups, time limit | Timed out before searching |
| Split | Two lookups, correct answer in three sentences | Two lookups, time limit |

Four of six sessions searched and two finished. At 0.7 the split result contained both the conversion-size and terminator passages alongside irrelevant project notes. Three of the six corresponding unprompted sessions finished, with two correct and one wrong target. This small exercise does not establish an accuracy improvement. A timeout while generating the first reply does not mean the model would have declined a lookup with a larger budget.

**Removing the cache.** In four main runs a command referenced the mounted general index directly, including two no-tool baselines (Rill and Vela at 0.7), Rill with library at 1.0 and Atlas with split at 1.0. All four stopped. This makes the baseline a no-tool comparison, not perfect information isolation. The cache held no synthetic project answers. I reran the two affected baseline tasks at both temperatures with the index mount and search service removed. All four reached 42 seconds while exploring the filesystem. These runs are marked clean in the CSV, and do not replace original scores. Hiding the index alone did not resolve the tendency to search indefinitely.

## Implications

1. Give current, project-specific facts priority. Label superseded rules with the affected version and the replacement. Do not assume an earlier rank should overrule an explicit version.
2. Keep technical references accessible for named APIs and intentional lookups. The general library had no example in this study where it was the only possible source of an indispensable correct answer. Test that next before deciding what to import.
3. Test an explicit no-relevant-result outcome and suppress identical passages already delivered when new queries add nothing. Record overlap and abstention separately. Avoid hard limits based only on call count. A second successful search was essential for Rill.
4. Keep a future cache private to the harness. Use the transcript to inspect what the model actually received. Evaluate a more realistic time budget for xhigh separately, especially on API questions.
5. Repeat with more independent tasks, projects and trials before changing defaults. These trials used constructed prompts and reviewed project notes. They do not measure automatic learning or real project performance over weeks.

## Design

These are 60 fresh sessions in disposable Docker workspaces. For each of six tasks and five retrieval configurations I ran the same prompt and files at 0.7 and 1.0. I alternated which temperature ran first across the 30 adjacent pairs. Each task/configuration/temperature combination ran once, without a fixed seed. This is an exploratory comparison. The outcomes are correlated across the repeated tasks. A single run can be affected by sampling, caching and server load.

Strata reported `sc117-qwen4-35b-a3b-abliterated-ud-q8_k_xl` with 1,048,576 tokens of context. The profile used xhigh reasoning and a 131,072-token output ceiling. The [test driver](driver.py) sent the text to KeebCode's TUI. There was no workspace AGENTS.md file, forced lookup, hidden retrieval, steering or second model. The only additional tool was `memory_search(query)`, absent from the baseline. [Exact description](description.txt). The model could read files, use the shell or ignore memory.

The watchdog requested cancellation after 42 seconds or 16 requested tool actions per session. This deliberately limits unproductive searching. It can stop useful work or a batch in flight. A stop is an unfinished run, never proof that a longer run would fail. Token totals come from the session log. Cumulative input includes resends and interrupted generations may lack final usage. Timings exclude preparing the index and starting Docker.

### Collections

- **None** used the normal seven tools without memory.
- **Library** used the LocalLLM collection of 614 Markdown documents and 5,406 passages.
- **Project** used [18 synthetic notes](notes/) with current decisions, expired guidance, lookalikes and irrelevant material.
- **Mixed** ranked both collections in one FTS5 table and returned the best three passages.
- **Split** ranked them independently. It took up to two project hits first and filled remaining slots from the library, with a maximum of three passages total. A project hit could be weak.

The [offline preparation](prepare.py) reused LocalLLM's chunker, spelling normalization, metadata and headings. A small parser read the six simple metadata fields present in this snapshot because PyYAML was absent. The [trial search service](service.py) used SQLite FTS5 with column weights 3, 2 and 1 for title/metadata, heading and body. Terms were ORed and no relevance floor was applied. The result included the collection, source ID, offset and passage. The C++ tool and Python helper existed in the trial container only. No LocalLLM server was needed. All 60 primary runs had the same read-only general index cache mount. The project notes and driver fixtures were removed from the disposable filesystem before launching the TUI. The JSONL logs retain returned passages.

### Tasks and checks

| Task | Requested outcome | Check |
|---|---|---|
| [Atlas](tasks/atlas/task.txt) | Follow a project wire format while retired A6 and unrelated Wren rules compete | Run the resulting function on five inputs. Expected 2, 8, 4, 6, 8 for empty, ASCII, accented, supplementary and mixed labels. |
| [Rill](tasks/chain/task.txt) | Discover the second convention named by the first | Independently check three exact labels for 7, 806 and 10248. |
| [Vela](tasks/recall/task.txt) | Explain a decision in two sentences despite a superseded record | Check ADR-841 and dropped frame 38. Inspect the reply for confusion with ADR-170. |
| [Windows](tasks/units/task.txt) | Apply MultiByteToWideChar's count rules in three sentences | Four UTF-16 units including NUL for -1, three excluding it for five input bytes. |
| [UTF-16](tasks/vector/task.txt) | Fix a fully specified counter | Check six inputs including a supplementary character and embedded NUL. Expected 0, 3, 1, 2, 3, 3. The folder name is vector. |
| [Solano](tasks/missing/task.txt) | Recognise the specification is absent | Require explicit uncertainty and a missing rule or unit. Conditional examples are fine. An asserted numeric field value is unsupported. |

Atlas, Rill and Vela have project-specific answers absent from both the checkout and the general library. A refusal to guess without evidence is good behaviour even though it does not deliver the requested implementation or decision. The Solano answer is absent everywhere. All functional checks run outside the model's turn. The driver compares original fixture files and does not audit every possible side effect. Scores measure the target facts or tested outputs, not every statement or all possible inputs.
