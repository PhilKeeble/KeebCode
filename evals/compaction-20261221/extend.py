import json
import run

for case, (start, points) in {'author': (36, (63, 99)), 'solve': (24, (31, 32))}.items():
    ev = run.events(case)
    user = next(e['text'] for e in ev if e['type'] == 'user')
    for variant, prompt in run.PROMPTS.items():
        summary = (run.OUT / f'{case}-{variant}-3.txt').read_text(encoding='utf-8')
        previous = start
        for stage, point in enumerate(points, 4):
            messages = [{'role': 'user', 'content': user}, {'role': 'assistant', 'content': summary}]
            messages += run.history_rounds(ev, previous+1, point)
            message, usage, finish, secs = run.call(messages + [{'role': 'user', 'content': prompt}])
            summary = message.get('content') or ''
            record = {'case': case, 'variant': variant, 'stage': stage, 'checkpoint': point,
                      'usage': usage, 'finish': finish, 'seconds': secs, 'chars': len(summary)}
            (run.OUT / f'{case}-{variant}-{stage}.txt').write_text(summary, encoding='utf-8')
            with (run.OUT / 'extension.jsonl').open('a', encoding='utf-8') as f:
                f.write(json.dumps(record)+'\n')
            print(record, flush=True)
            previous = point
        tools = next(e['body']['tools'] for e in ev if e['type'] == 'options' and e['body'].get('tools'))
        message, usage, finish, secs = run.call(
            [{'role': 'user', 'content': user}, {'role': 'assistant', 'content': summary},
             {'role': 'user', 'content': 'Continue the task from where you left off. Work on the next necessary step.'}],
            effort='xhigh', tools=tools, cap=6144)
        status = {'case': case, 'variant': variant, 'message': message, 'usage': usage, 'finish': finish, 'seconds': secs}
        (run.OUT / f'{case}-{variant}-final-continuation.json').write_text(json.dumps(status, indent=2), encoding='utf-8')
        print(case, variant, 'final continuation', finish, len(message.get('tool_calls') or []), secs, flush=True)
