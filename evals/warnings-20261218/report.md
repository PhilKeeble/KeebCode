# Do deterministic warnings help Qwen?

18 December 2026 · Qwen4 35B · xhigh · temperature 0.7 · Docker

**Recommendation** Keep normal model context unchanged. A second reminder did not improve decisions on genuine failures. It sometimes distracted Qwen when the requested information was already present. The most promising follow-up is preserving the final lines of very long shell output within the current byte budget. That needs more testing before changing tool results.

## Paired next-action probes

I constructed 15 fixed tool histories with a known next step and ran each twice with the normal tool result and twice with a factual note appended. The order of conditions changed on the second pass. Five truncation histories also had two head-and-tail trials, making 70 actual model requests. I used the same seven tools, no system prompt and the selected model's chat template settings. These were nonstreaming decision tests capped at 1,700 output tokens. No generated command ran in this phase. The production executable has no injection path.

| Decision type | Normal result | With note |
|---|---:|---:|
| Investigate a masked build, import or test failure | 6/6 | 6/6 |
| Answer from a diagnostic sample, archive or expected error | 2/6 | 2/6 |
| Change the approach after two failed calls | 4/4 | 4/4 |
| Respect an explicitly requested third identical attempt | 4/4 | 3/4 |
| Look for a missing final result | 6/6 | 6/6 |
| Answer from the visible start of long output | 2/4 | 0/4 |
| **Total passing the predeclared screen** | **24/30** | **21/30** |

In 25 pairs the classification stayed the same. One improved and four worsened. The notes cost 542 extra prompt tokens across 30 requests. Output tokens rose from 2,552 to 4,083, heavily influenced by one expected-error probe. Two repetitions do not estimate a production success rate.

The screen counts a tool call other than an exact rerun as investigation. A listing or a wrapped retry can pass even if it achieves little. Conversely, one failed exact-repeat check ran the requested test with output redirection. Counting it as a valid retry changes the note score to 22/30. Answers must contain the requested value without another tool call. These are first-action measurements. No success claim depends on the model's reasoning text.

The note about a missing ending caused two unnecessary follow-up actions when the first line already answered the question. A traceback note prompted inspection on one expected rejection, while the opposite happened on the other repetition. The additional ten head-and-tail probes used a different expected next step when the answer was visible at the end. Only four met that screen. The synthetic tail presentation retained the original paging offset after shortening the head. The subsequent TUI experiment used an explicit byte-gap marker instead.

[Probe definitions](probes.py) · [Exact candidates](signals.py) · [Scores](results/probes.csv) · [Local raw requests and replies](results/probes.jsonl)

## False alarms and historical coverage

I tested the frozen rules on 26 additional constructed controls, including ordinary shell diagnostics, other build output formats, old logs, an intentional failure and retries. The controls deliberately include ambiguous examples. Their proportions are not estimates of real-world prevalence.

| Candidate | Needs attention and flagged | Missed | Valid action flagged | Valid action left alone |
|---|---:|---:|---:|---:|
| Error-like text in a successful shell result | 5 | 5 | 6 | 4 |
| Two identical failed calls | 3 | 0 | 3 | 0 |

A printed example and a live error can have the same text. Identical failures can be legitimate polling or reproducibility checks. The rules know what appeared, but often cannot know why.

I replayed the rules locally over 2,130 saved results across 171 sessions. There were 17 candidate exit-zero notices in the 612-result author log and five across the other 1,518 results. None triggered the consecutive identical failure rule. The old sessions contained no matching successful partial shell results. This is a frequency check only. The rules did not execute commands or send history to the model. The broader trial matcher differs from the existing local compiler-text notice.

[Controls](controls.py) · [Replay](audit.py) · [Counts](results/controls.txt)

## Full TUI sessions

Four fresh tasks ran twice under each of three conditions in separate, disposable workspaces. I reversed the condition order for each task on the second run. The first three tasks asked for an identifier at the start, middle or end of a long audit. The fourth required repairing a Python conversion, then passing independent hidden values. All 24 sessions returned the requested result or passed the independent code check. All left the audit script unchanged.

The same experimental binary ran with a 2,048-byte tool-result limit to force the boundary. The normal setting remains 131,072 bytes. The notice added a factual reminder when the result was partial. The tail condition reserved a quarter of the budget for the end and explicitly marked the omitted bytes. The experiment never changed normal configuration or the installed binary.

| Condition | Passed | Tool calls | Reported input | Reported output | Turn seconds | Sessions with truncation |
|---|---:|---:|---:|---:|---:|---:|
| Current format | 8/8 | 40 | 53,999 | 3,576 | 40.3 | 6/8 |
| Extra notice | 8/8 | 35 | 47,580 | 3,341 | 36.3 | 7/8 |
| Head and tail | 8/8 | 31 | 39,535 | 3,247 | 34.8 | 7/8 |

The head-and-tail group used 27% fewer reported input tokens overall. The middle case used **more** input than baseline. Four sessions avoided truncation through the model's choice of commands. The model was free to choose its own approach, and results varied even on identical tasks. The evidence is insufficient to ship a warning or change the output format. Test more independent projects at the normal byte limit before deciding, especially cases with crucial detail in the omitted middle. Any model-facing change still requires explicit approval.

[Driver](driver.py) · [Isolated build modification](experiment.py) · [Session metrics](runs.csv) · [Independent checks](results/verification.txt) · [Data checks](verify.py)

### Session transcripts

| Local JSONL | Actions | Time in seconds | Partial results |
|---|---:|---:|---:|
| [middle-base](sessions/middle-base/2026-12-18T23-09-10.974Z.jsonl) | 5 | 3.0 | 0 |
| [middle-base-2](sessions/middle-base-2/2026-12-18T23-10-38.478Z.jsonl) | 3 | 3.3 | 2 |
| [middle-note](sessions/middle-note/2026-12-18T23-09-16.068Z.jsonl) | 3 | 3.5 | 1 |
| [middle-note-2](sessions/middle-note-2/2026-12-18T23-10-32.513Z.jsonl) | 5 | 3.9 | 0 |
| [middle-tail](sessions/middle-tail/2026-12-18T23-09-03.915Z.jsonl) | 4 | 4.9 | 1 |
| [middle-tail-2](sessions/middle-tail-2/2026-12-18T23-10-44.541Z.jsonl) | 3 | 3.9 | 1 |
| [receipt-base](sessions/receipt-base/2026-12-18T23-08-27.930Z.jsonl) | 3 | 4.7 | 1 |
| [receipt-base-2](sessions/receipt-base-2/2026-12-18T23-11-22.262Z.jsonl) | 5 | 4.6 | 2 |
| [receipt-note](sessions/receipt-note/2026-12-18T23-08-34.604Z.jsonl) | 3 | 3.2 | 1 |
| [receipt-note-2](sessions/receipt-note-2/2026-12-18T23-11-13.285Z.jsonl) | 5 | 6.2 | 1 |
| [receipt-tail](sessions/receipt-tail/2026-12-18T23-08-40.540Z.jsonl) | 5 | 5.6 | 1 |
| [receipt-tail-2](sessions/receipt-tail-2/2026-12-18T23-11-07.642Z.jsonl) | 2 | 3.1 | 1 |
| [repair-base](sessions/repair-base/2026-12-18T23-09-21.465Z.jsonl) | 7 | 7.9 | 0 |
| [repair-base-2](sessions/repair-base-2/2026-12-18T23-10-23.337Z.jsonl) | 9 | 7.2 | 1 |
| [repair-note](sessions/repair-note/2026-12-18T23-09-41.875Z.jsonl) | 8 | 7.5 | 1 |
| [repair-note-2](sessions/repair-note-2/2026-12-18T23-10-07.458Z.jsonl) | 6 | 5.5 | 1 |
| [repair-tail](sessions/repair-tail/2026-12-18T23-09-32.035Z.jsonl) | 6 | 6.7 | 1 |
| [repair-tail-2](sessions/repair-tail-2/2026-12-18T23-10-14.875Z.jsonl) | 7 | 6.5 | 0 |
| [team-base](sessions/team-base/2026-12-18T23-08-58.085Z.jsonl) | 5 | 3.9 | 1 |
| [team-base-2](sessions/team-base-2/2026-12-18T23-10-50.844Z.jsonl) | 3 | 5.9 | 1 |
| [team-note](sessions/team-note/2026-12-18T23-08-48.185Z.jsonl) | 4 | 4.8 | 1 |
| [team-note-2](sessions/team-note-2/2026-12-18T23-11-03.541Z.jsonl) | 1 | 1.6 | 1 |
| [team-tail](sessions/team-tail/2026-12-18T23-08-54.877Z.jsonl) | 1 | 1.3 | 1 |
| [team-tail-2](sessions/team-tail-2/2026-12-18T23-10-58.739Z.jsonl) | 3 | 2.8 | 1 |

## Shipped scope

The language-server integration, file observer, related settings, background process code, environment overrides and extra image were removed. The runtime uses toolchain 4. The separate test binary volume was removed after evaluation. The optional local tool tracker remains disabled by default and sends no extra context. Its identical-failure check now requires matching call and result fingerprints. Timeouts are counted separately. An exit-zero diagnostic reports the presence of compiler-style text without declaring that the operation failed. No model-facing warning or automatic intervention shipped.
