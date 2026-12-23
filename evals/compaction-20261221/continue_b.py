import json
import pathlib
import shutil
import subprocess
import run

case = 'solve'
ev = run.events(case)
original = next(e['text'] for e in ev if e['type'] == 'user')
tools = next(e['body']['tools'] for e in ev if e['type'] == 'options' and e['body'].get('tools'))
run.source_state(ev, 24)
(run.ROOT / 'build').mkdir(exist_ok=True)
shutil.copy2('/code/reconstructed-puzzle', run.ROOT / 'puzzle')
for request in (19, 20):
    batch = next(e for e in ev if e['type'] == 'tool_batch' and e['request'] == request)
    command = json.loads(batch['calls'][0]['arguments'])['command']
    code = command.split("<<'PY'\n", 1)[1].split('\nPY', 1)[0]
    if request == 19:
        pathlib.Path('/tmp/proto.py').write_text(code, encoding='utf-8')
    else:
        subprocess.run(['python3', '-c', code], cwd=run.ROOT, check=True, timeout=10)
previous = json.loads(pathlib.Path('/code/continuation4/solve-B.json').read_text())
summary = pathlib.Path('/code/results2/solve-B-3.txt').read_text()
messages = [{'role': 'user', 'content': original}, {'role': 'assistant', 'content': summary},
            {'role': 'user', 'content': 'Continue the task from where you left off. Work on the next necessary step.'}]
for action in previous['actions']:
    messages.append(action['message'])
    for call, outcome in zip(action['message'].get('tool_calls') or [], action['tools']):
        messages.append({'role': 'tool', 'tool_call_id': call['id'], 'content': outcome['output']})
result = {'after_rounds': len(previous['actions']), 'actions': []}
for step in range(6, 9):
    message, usage, finish, secs = run.call(messages, effort='xhigh', tools=tools, cap=8192)
    item = {'step': step, 'message': message, 'usage': usage, 'finish': finish, 'seconds': secs, 'tools': []}
    result['actions'].append(item)
    messages.append(message)
    calls = message.get('tool_calls') or []
    print(step, finish, len(calls), secs, flush=True)
    if not calls:
        break
    for tool in calls:
        output = run.local_tool(tool)
        item['tools'].append({'name': tool['function']['name'], 'arguments': tool['function']['arguments'], 'output': output})
        messages.append({'role': 'tool', 'tool_call_id': tool['id'], 'content': output})
    pathlib.Path('/code/continuation4/solve-B-extra.json').write_text(json.dumps(result, indent=2))
    if any(t['output'].startswith('ERROR shell timeout=') for t in item['tools']):
        break
pathlib.Path('/code/continuation4/solve-B-extra.json').write_text(json.dumps(result, indent=2))
