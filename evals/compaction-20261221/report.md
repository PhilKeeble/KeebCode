# Glimmer compaction evaluation

21 December 2026. No application code or production configuration changed.

## Inputs and method

Only the two JSONL chat logs for puzzle creation and binary-only solving from `C:\Tools\test` were used as task data. The creation log was compacted after requests 13, 24, 36, 63 and 99. The solve log was compacted after requests 8, 18, 24, 31 and 32. Each chain retained the complete initial user message, replaced the older exchange with its previous summary, then added the next recorded model and tool exchanges. No other session history, source tree or existing binary was supplied to the model.

All four variants used Muse Glimmer at temperature 1, top_p 0.95 and top_k 64. Summary requests used thinking off and advertised no tools, matching KeebCode. The evaluation used an 8,192-token safety cap on summary output. Every summary finished normally without reaching that cap. Continuations used xhigh and KeebCode's seven tool definitions.

For continuation tests, file operations recorded in the logs rebuilt isolated Docker workspaces at the third checkpoint. The creation workspace retained the build from request 35, followed by the source edit in request 36. The solve workspace had source and an unbuilt build directory at request 24. The challenge binary was compiled solely from the creation log. Its SHA-256 matched the recorded final executable exactly, `eb4c30e05a5fa545f79a06cd24e5d069c418371bf88234050ca3229398e65c77`, and it returned `SOLVED` for the logged answer. The Python prototype was reconstructed from the solve log. Each continuation had its own disposable container.

The continuation runner stopped after five tool rounds or its first 60-second shell cutoff. This cutoff was introduced for evaluation and does not describe KeebCode's normal shell timeout. It returned abbreviated tool output in some cases. The continuation prompt was the same for all variants, `Continue the task from where you left off. Work on the next necessary step.` This added user turn and mid-turn compactions are experimental interventions, so continuation results are directional. The creation and solve histories were single long tool-using turns. KeebCode normally compacts between completed turns.

Preliminary outputs were excluded after finding an ambiguous creation-log filename, an early-build workspace leak and incomplete cleanup of timed-out child processes. Only `results2/` and `continuation4/` underpin this report.
Automatic approval review rejected removal of the preliminary artifact directories because recursive deletion could lose useful test data. Those directories remain and are excluded from every result reported here.

## Summary results

Variant A is the current five mandatory headings. B is the Codex-style semantic checklist. C is minimal guidance with free structure. D is the detailed continuation-oriented prompt with free structure. The exact tested strings are in [run.py](run.py).

| Task | Variant | Final summary characters | Total five summary output tokens | Summary prompt leaked into task | Key final facts |
| --- | --- | ---: | ---: | --- | --- |
| Creation | A | 9,608 | 10,613 | All five summaries | Preserved |
| Creation | B | 8,344 | 9,282 | None observed | Preserved |
| Creation | C | 14,785 | 17,869 | None observed | Preserved |
| Creation | D | 10,138 | 11,594 | Final summary | Preserved |
| Solve | A | 8,574 | 11,619 | None observed | Preserved |
| Solve | B | 3,697 | 11,239 | None observed | Preserved |
| Solve | C | 9,730 | 15,309 | None observed | Preserved |
| Solve | D | 4,453 | 9,164 | None observed | Preserved, stale status |

All four creation summaries retained selected seed 2, the final executable hash, 62 unit checks, 1,000 stress candidates and the unavailable sanitizers. All four solve summaries retained the exact solution, uniqueness, 2,048 C++ search nodes, the Python prototype error and the later array-bounds warning.

Variant A repeatedly promoted its own heading and `do not act` instructions into the creation task's Constraints section. This occurred at all five creation compactions. Variant D's final creation summary called the compaction request a second user message and treated its wording as user guidance. Variant D also returned its previous solve summary byte for byte after the final report appeared in the log. It still said sending the final report was pending. An identical retry of that last request produced the same stale summary. Variants B and C updated completion state and had no observed compaction instruction leakage. C kept much more text. B's final solve summary retained the important facts in about 3,700 characters and explicitly marked the task complete.

## Continuation results

| Creation after request 36 | First useful progress within the cutoff |
| --- | --- |
| A | Rebuilt, then spent later rounds inspecting source. No invalid tool names. |
| B | Rebuilt, fixed an actual unused-parameter warning, then attempted a seed sweep that met the evaluation cutoff. |
| C | Recovered from one invalid `shell.exec` call, rebuilt, then attempted a seed sweep that met the evaluation cutoff. |
| D | Repeated invalid tool names for all five rounds, with no successful action. |
| Uncompressed baseline | Immediately attempted a long generator run that met the evaluation cutoff. |

| Solve after request 24 | Progress |
| --- | --- |
| A | Built and ran the solver by round 3. |
| B | Inspected source for five rounds. A follow-up built in round 6 and ran the solver in round 8, finding one solution. |
| C | Built by round 3. |
| D | Built by round 4 and made a source edit. |
| Uncompressed baseline | Built immediately, ran the solver by round 2 and verified the solution against the checker by round 3. |

Five uncompressed solve continuation rounds sent 559,556 input tokens. The five compacted rounds sent 34,259 for A, 34,005 for B, 43,959 for C and 52,656 for D. These figures exclude the compaction requests themselves. Across five compaction requests, summary inputs were roughly 128,000 to 132,000 tokens for the solve task. The measured savings over five subsequent rounds remained substantial.

After the original final answers, each variant and the uncompressed baseline issued another verification-oriented tool call when given the evaluation's `Continue` request. That behaviour cannot be attributed to a particular summary format. Summary content provides the clearer completion-state check. A, B and C correctly captured the completed solve task. D left the final report pending.

## Assessment

Variant B is the best candidate from these runs. It retained the verified state and corrections, avoided the observed instruction leakage, used less ongoing context, and supported eventual continuation of both tasks. It took more tool rounds to act in the solve continuation than A, C, D or the uncompressed baseline. This is one sampled chain per task, so it is a directional result. Variant A retained detail and led to prompt leakage in the creation task. C retained detail with much larger summaries. D failed to update the solve completion state and had one continuation with repeated invalid tool names.

The exact tested B instruction was the following. It used 17 fewer input tokens than A on the same first checkpoint in each task.

> You are performing a CONTEXT CHECKPOINT COMPACTION. Create a handoff summary for another LLM that will resume the task. Include current progress and key decisions, important context and constraints, what remains to be done, and any critical data or references needed to continue. Be concise, structured, and focused on seamless continuation.

Keep production settings unchanged until the user approves a method. If B is chosen, remove the mandatory-heading configuration and its parser in the same change. Preserve nonempty, size and context-window checks, plus the manual preview, retry and steering interface.

The raw summaries, API usage, continuation tool exchanges and test runner are all in this evaluation directory. The original JSONL logs were not modified.
