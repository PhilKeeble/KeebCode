import json
import run

for case, checkpoint in [('author', 99), ('solve', 32)]:
    ev = run.events(case)
    user = next(e['text'] for e in ev if e['type'] == 'user')
    tools = next(e['body']['tools'] for e in ev if e['type'] == 'options' and e['body'].get('tools'))
    messages = [{'role': 'user', 'content': user}]
    messages += run.history_rounds(ev, 1, checkpoint)
    messages.append({'role': 'user', 'content': 'Continue the task from where you left off. Work on the next necessary step.'})
    message, usage, finish, secs = run.call(messages, effort='xhigh', tools=tools, cap=6144)
    result = {'case': case, 'variant': 'baseline', 'checkpoint': checkpoint,
              'message': message, 'usage': usage, 'finish': finish, 'seconds': secs}
    (run.OUT / f'{case}-baseline-final-continuation.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    print(case, finish, usage, len(message.get('tool_calls') or []), secs, flush=True)
