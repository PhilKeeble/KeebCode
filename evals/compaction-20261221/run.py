import json
import os
import pathlib
import shutil
import signal
import subprocess
import time
import urllib.request

ROOT = pathlib.Path(os.getenv('EVAL_ROOT', '/work'))
LOGS = pathlib.Path(os.getenv('EVAL_LOGS', '/logs'))
OUT = pathlib.Path(os.getenv('EVAL_OUT', '/out'))
ENDPOINT = 'http://192.168.4.63:8080/v1/chat/completions'
PROMPTS = {
    'A': 'Update the handoff. Use only stated facts. Write these headings in order, one per line, with terse bullets below (- if empty): Constraints, References, Current state, Failed attempts, Pending. Carry forward every constraint. List exact paths, symbols, test names and IDs under References. Latest evidence wins. Keep failure causes in past tense. Exclude untried ideas and build noise. Do not act.',
    'B': 'You are performing a CONTEXT CHECKPOINT COMPACTION. Create a handoff summary for another LLM that will resume the task. Include current progress and key decisions, important context and constraints, what remains to be done, and any critical data or references needed to continue. Be concise, structured, and focused on seamless continuation.',
    'C': 'Summarise this conversation for your own future continuation after context compaction. Preserve everything necessary to resume accurately and efficiently. Choose your own structure.',
    'D': 'Create a concise handoff for yourself so you can continue after context compaction. Preserve important decisions, discoveries, changes, successful approaches, mistakes and their causes, verified results, outstanding work and relevant user guidance. Retain technical details needed to continue accurately. Distinguish confirmed facts from assumptions and reflect the latest state of the work. The original task remains available in full. Organise the handoff however you find most useful. Exclude these summarisation instructions from the handoff.',
}
CASES = {'author': [13, 24, 36], 'solve': [8, 18, 24]}


def events(case):
    folder = 'test-ea4b1baf67a1' if case == 'author' else 'puzle-1d0ab85bf0a9'
    name = '2026-12-21T09-58-09.180Z.jsonl' if case == 'author' else '2026-12-21T11-30-51.089Z.jsonl'
    file = LOGS / folder / name
    return [json.loads(line) for line in file.read_text(encoding='utf-8').splitlines()]


def call(messages, effort='off', tools=None, cap=8192):
    body = {'model': 'muse-glimmer', 'messages': messages, 'stream': False,
            'temperature': 1, 'top_p': 0.95, 'top_k': 64,
            'reasoning_effort': effort, 'max_tokens': cap}
    if tools:
        body['tools'] = tools
    payload = json.dumps(body, ensure_ascii=False).encode('utf-8')
    req = urllib.request.Request(ENDPOINT, data=payload, headers={'Content-Type': 'application/json'})
    start = time.monotonic()
    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
    with opener.open(req, timeout=360) as response:
        data = json.load(response)
    choice = data['choices'][0]
    return choice['message'], data.get('usage', {}), choice['finish_reason'], round(time.monotonic()-start, 2)


def history_rounds(ev, lo, hi):
    out = []
    for number in range(lo, hi+1):
        group = [e for e in ev if e.get('request') == number]
        answers = ''.join(e.get('text', '') for e in group if e['type'] == 'answer')
        batch = next((e for e in group if e['type'] == 'tool_batch'), None)
        if batch:
            calls = [{'id': c['id'], 'type': 'function', 'function': {'name': c['name'], 'arguments': c['arguments']}} for c in batch['calls']]
            out.append({'role': 'assistant', 'content': answers, 'tool_calls': calls})
            results = [e for e in group if e['type'] == 'tool_result']
            for i, c in enumerate(batch['calls']):
                r = next((e for e in results if e['index'] == i), None)
                if r is not None:
                    out.append({'role': 'tool', 'tool_call_id': c['id'], 'content': r['text']})
        elif answers:
            out.append({'role': 'assistant', 'content': answers})
    return out


def source_state(ev, through):
    if ROOT.exists():
        allowed = pathlib.Path(__file__).resolve().parent
        if (not ROOT.resolve().is_relative_to(allowed) or ROOT.resolve() == allowed) and not (os.name == 'posix' and ROOT.resolve() in (pathlib.Path('/work'), pathlib.Path('/workspace'))):
            raise RuntimeError('Refusing to clear workspace outside the evaluation directory')
        shutil.rmtree(ROOT)
    ROOT.mkdir(exist_ok=True)
    problems = []
    batches = {}
    for e in ev:
        if e.get('request', 0) > through:
            break
        if e['type'] == 'tool_result' and e['text'].startswith('OK full file '):
            batch = batches.get(e['request'])
            if batch and e['index'] < len(batch):
                call = batch[e['index']]
                if call['name'] == 'read':
                    args = json.loads(call['arguments'])
                    path = (ROOT / args['path'].lstrip('/')).resolve()
                    if path.is_relative_to(ROOT):
                        path.parent.mkdir(parents=True, exist_ok=True)
                        path.write_text(e['text'].split('\n', 1)[1], encoding='utf-8')
            continue
        if e['type'] != 'tool_batch':
            continue
        batches[e['request']] = e['calls']
        for c in e['calls']:
            if c['name'] not in ('write', 'edit'):
                continue
            args = json.loads(c['arguments'])
            path = (ROOT / args['path'].lstrip('/')).resolve()
            if not path.is_relative_to(ROOT):
                continue
            path.parent.mkdir(parents=True, exist_ok=True)
            if c['name'] == 'write':
                path.write_text(args['content'], encoding='utf-8')
            else:
                if not path.exists():
                    problems.append(f'request {e["request"]} missing {path}')
                    continue
                old = args['old']
                text = path.read_text(encoding='utf-8')
                if text.count(old) != 1:
                    problems.append(f'request {e["request"]} edit match count={text.count(old)} {path}')
                    continue
                path.write_text(text.replace(old, args['new'], 1), encoding='utf-8')
    return problems


def local_tool(tool):
    name, args = tool['function']['name'], json.loads(tool['function']['arguments'])
    try:
        if name == 'list':
            path = (ROOT / args.get('path', '.')).resolve()
            return 'OK\n' + '\n'.join(sorted(p.name + ('/' if p.is_dir() else '') for p in path.iterdir()))
        if name == 'read':
            path = (ROOT / args['path']).resolve()
            data = path.read_text(encoding='utf-8')
            if 'byte_offset' in args:
                data = data.encode()[args['byte_offset']:].decode(errors='replace')
            else:
                lines = data.splitlines(keepends=True)
                data = ''.join(lines[max(0, args.get('start', 1)-1):][:args.get('lines', 200)])
            return 'OK\n' + data[:40000]
        if name == 'write':
            path = (ROOT / args['path']).resolve()
            if not path.is_relative_to(ROOT): return 'ERROR outside workspace'
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(args['content'], encoding='utf-8')
            return 'OK write ' + str(path)
        if name == 'edit':
            path = (ROOT / args['path']).resolve()
            if not path.is_relative_to(ROOT): return 'ERROR outside workspace'
            data = path.read_text(encoding='utf-8')
            if data.count(args['old']) != 1: return 'ERROR edit old string must match exactly once'
            path.write_text(data.replace(args['old'], args['new'], 1), encoding='utf-8')
            return 'OK edit ' + str(path)
        if name == 'shell':
            command = args['command']
            limit = min(args.get('timeout_seconds', 60), 60)
            proc = subprocess.Popen(['bash', '-o', 'pipefail', '-c', command], cwd=ROOT,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                    start_new_session=True, env={**os.environ, 'TERM': 'dumb', 'NO_COLOR': '1'})
            try:
                output, _ = proc.communicate(timeout=limit)
            except subprocess.TimeoutExpired:
                os.killpg(proc.pid, signal.SIGKILL)
                if pathlib.Path('/proc').exists():
                    for _ in range(3):
                        for child in pathlib.Path('/proc').iterdir():
                            if not child.name.isdecimal() or int(child.name) == os.getpid():
                                continue
                            try:
                                status = (child / 'status').read_text()
                                if f'PPid:\t{os.getpid()}\n' in status:
                                    os.kill(int(child.name), signal.SIGKILL)
                            except (OSError, ProcessLookupError):
                                pass
                        time.sleep(0.05)
                try:
                    output, _ = proc.communicate(timeout=2)
                except subprocess.TimeoutExpired:
                    proc.stdout.close()
                    proc.wait(timeout=2)
                    output = b''
                return f'ERROR shell timeout={limit}\n' + output.decode(errors='replace')[:20000]
            return ('OK' if proc.returncode == 0 else f'ERROR shell exit={proc.returncode}') + '\n' + output.decode(errors='replace')[:20000]
        if name == 'find':
            return 'OK\n' + '\n'.join(str(p.relative_to(ROOT)) for p in list(ROOT.rglob(args.get('glob', '*')))[:100])
        if name == 'search':
            term = args.get('pattern', args.get('query', ''))
            return 'OK\n' + '\n'.join(f'{p.relative_to(ROOT)}:{i}:{line}' for p in ROOT.rglob('*') if p.is_file() and p.stat().st_size < 100000 for i, line in enumerate(p.read_text(errors='replace').splitlines(), 1) if term in line)[:20000]
    except Exception as ex:
        return f'ERROR {name} {type(ex).__name__}: {ex}'
    return 'ERROR unknown tool'


def main():
    OUT.mkdir(exist_ok=True)
    results = []
    for case, points in CASES.items():
        ev = events(case)
        user = next(e['text'] for e in ev if e['type'] == 'user')
        tools = next(e['body']['tools'] for e in ev if e['type'] == 'options' and e['body'].get('tools'))
        for variant, prompt in PROMPTS.items():
            chain = [{'role': 'user', 'content': user}]
            previous = 0
            for stage, point in enumerate(points, 1):
                chain += history_rounds(ev, previous+1, point)
                message, usage, finish, secs = call(chain + [{'role': 'user', 'content': prompt}])
                summary = message.get('content') or ''
                (OUT / f'{case}-{variant}-{stage}.txt').write_text(summary, encoding='utf-8')
                record = {'case': case, 'variant': variant, 'stage': stage, 'checkpoint': point,
                          'usage': usage, 'finish': finish, 'seconds': secs, 'chars': len(summary), 'summary': summary}
                results.append(record)
                (OUT / 'results.json').write_text(json.dumps(results, indent=2), encoding='utf-8')
                print(case, variant, stage, point, finish, usage, len(summary), secs, flush=True)
                chain = [{'role': 'user', 'content': user}, {'role': 'assistant', 'content': summary}]
                previous = point
            problems = source_state(ev, points[-1])
            chat = chain + [{'role': 'user', 'content': 'Continue the task from where you left off. Work on the next necessary step.'}]
            actions = []
            for step in range(1 if os.getenv('EVAL_ACTION_ONLY') == '1' else 4):
                message, usage, finish, secs = call(chat, effort='xhigh', tools=tools, cap=6144)
                tool_calls = message.get('tool_calls') or []
                actions.append({'message': message, 'usage': usage, 'finish': finish, 'seconds': secs})
                chat.append(message)
                print(case, variant, 'continue', step+1, finish, len(tool_calls), secs, flush=True)
                if os.getenv('EVAL_ACTION_ONLY') == '1': break
                if not tool_calls: break
                for tool in tool_calls:
                    output = local_tool(tool)
                    actions.append({'tool': tool, 'output': output})
                    chat.append({'role': 'tool', 'tool_call_id': tool['id'], 'content': output})
            (OUT / f'{case}-{variant}-continue.json').write_text(json.dumps({'state_problems': problems, 'actions': actions}, indent=2), encoding='utf-8')


if __name__ == '__main__':
    main()
