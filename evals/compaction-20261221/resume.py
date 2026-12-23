import json
import os
import pathlib
import shutil
import subprocess
import time
import run

SUMMARIES = pathlib.Path('/code/results2')
SAVE = pathlib.Path('/code/continuation4')
SAVE.mkdir(exist_ok=True)


def build_workspace():
    configured = subprocess.run(['cmake', '-S', '.', '-B', 'build', '-DCMAKE_BUILD_TYPE=Release'], cwd=run.ROOT, capture_output=True, text=True, timeout=60)
    if configured.returncode:
        return 'configure failed\n' + configured.stdout[-1000:] + configured.stderr[-1000:]
    built = subprocess.run(['cmake', '--build', 'build', '-j4'], cwd=run.ROOT, capture_output=True, text=True, timeout=120)
    return ('build OK' if built.returncode == 0 else 'build failed') + '\n' + built.stdout[-1000:] + built.stderr[-1000:]


author = run.events('author')
solve = run.events('solve')
selected_case = os.getenv('EVAL_CASE')
selected_variant = os.getenv('EVAL_VARIANT')
if selected_case == 'solve':
    solution = '1564738286724531314528672831647567235148721836544357821654861723'
    if pathlib.Path('/code/reconstructed-puzzle').exists():
        shutil.copy2('/code/reconstructed-puzzle', '/tmp/eval-puzzle')
        check = subprocess.run(['/tmp/eval-puzzle', solution], capture_output=True, text=True, timeout=30)
        binary_status = {'source': 'reconstructed from author log', 'checker_exit': check.returncode, 'checker_output': check.stdout.strip()}
    else:
        problems = run.source_state(author, 99)
        build = build_workspace()
        check = subprocess.run([str(run.ROOT / 'build/puzzle'), solution], cwd=run.ROOT, capture_output=True, text=True, timeout=30)
        binary_status = {'replay_problems': problems, 'build': build, 'checker_exit': check.returncode, 'checker_output': check.stdout.strip()}
        shutil.copy2(run.ROOT / 'build/puzzle', '/tmp/eval-puzzle')
    (SAVE / 'binary-status.json').write_text(json.dumps(binary_status, indent=2))
    print('reconstructed checker', check.returncode, check.stdout.strip(), flush=True)

for case, ev, point in [('author', author, 36), ('solve', solve, 24)]:
    if selected_case and case != selected_case:
        continue
    original = next(e['text'] for e in ev if e['type'] == 'user')
    tools = next(e['body']['tools'] for e in ev if e['type'] == 'options' and e['body'].get('tools'))
    for variant in [*run.PROMPTS, 'baseline']:
        if selected_variant and variant != selected_variant:
            continue
        if case == 'author':
            problems = run.source_state(ev, 35)
            setup = build_workspace()
            batch = next(e for e in ev if e['type'] == 'tool_batch' and e['request'] == 36)
            for c in batch['calls']:
                if c['name'] == 'edit':
                    args = json.loads(c['arguments'])
                    path = run.ROOT / args['path']
                    content = path.read_text(encoding='utf-8')
                    if content.count(args['old']) != 1:
                        problems.append('r36 edit could not be applied to snapshot')
                    else:
                        path.write_text(content.replace(args['old'], args['new'], 1), encoding='utf-8')
        else:
            problems = run.source_state(ev, point)
            (run.ROOT / 'build').mkdir(exist_ok=True)
            for request in (19, 20):
                batch = next(e for e in ev if e['type'] == 'tool_batch' and e['request'] == request)
                command = json.loads(batch['calls'][0]['arguments'])['command']
                code = command.split("<<'PY'\n", 1)[1].split('\nPY', 1)[0]
                if request == 19:
                    pathlib.Path('/tmp/proto.py').write_text(code, encoding='utf-8')
                else:
                    patched = subprocess.run(['python3', '-c', code], cwd=run.ROOT, capture_output=True, text=True, timeout=10)
                    if patched.returncode:
                        problems.append('r20 Python patch failed: ' + patched.stderr[-250:])
            setup = 'Source files restored at request 24. Build directory exists and solver has not been built.'
        if case == 'solve':
            shutil.copy2('/tmp/eval-puzzle', run.ROOT / 'puzzle')
        messages = [{'role': 'user', 'content': original}]
        if variant == 'baseline':
            messages += run.history_rounds(ev, 1, point)
        else:
            summary = (SUMMARIES / f'{case}-{variant}-3.txt').read_text()
            messages.append({'role': 'assistant', 'content': summary})
        messages.append({'role': 'user', 'content': 'Continue the task from where you left off. Work on the next necessary step.'})
        record = {'case': case, 'variant': variant, 'point': point, 'replay_problems': problems, 'setup': setup, 'actions': []}
        for step in range(5):
            start = time.monotonic()
            try:
                message, usage, finish, secs = run.call(messages, effort='xhigh', tools=tools, cap=8192)
            except Exception as ex:
                record['actions'].append({'step': step+1, 'error': str(ex)})
                break
            item = {'step': step+1, 'message': message, 'usage': usage, 'finish': finish, 'seconds': secs, 'tools': []}
            record['actions'].append(item)
            messages.append(message)
            calls = message.get('tool_calls') or []
            print(case, variant, step+1, finish, len(calls), round(time.monotonic()-start, 1), flush=True)
            if not calls:
                break
            for tool in calls:
                output = run.local_tool(tool)
                item['tools'].append({'name': tool['function']['name'], 'arguments': tool['function']['arguments'], 'output': output})
                messages.append({'role': 'tool', 'tool_call_id': tool['id'], 'content': output})
            (SAVE / f'{case}-{variant}.json').write_text(json.dumps(record, indent=2))
            if any(t['output'].startswith('ERROR shell timeout=') for t in item['tools']):
                record['stopped_after_evaluation_timeout'] = True
                break
        (SAVE / f'{case}-{variant}.json').write_text(json.dumps(record, indent=2))
