import json
import run

ev = run.events('solve')
user = next(e['text'] for e in ev if e['type'] == 'user')
previous = (run.OUT / 'solve-D-4.txt').read_text(encoding='utf-8')
messages = [{'role': 'user', 'content': user}, {'role': 'assistant', 'content': previous}]
messages += run.history_rounds(ev, 32, 32)
messages.append({'role': 'user', 'content': run.PROMPTS['D']})
message, usage, finish, secs = run.call(messages)
text = message.get('content') or ''
(run.OUT / 'solve-D-5-retry.txt').write_text(text, encoding='utf-8')
(run.OUT / 'solve-D-5-retry.json').write_text(json.dumps({'usage': usage, 'finish': finish, 'seconds': secs, 'chars': len(text), 'identical': text == previous}, indent=2), encoding='utf-8')
print(finish, usage, len(text), 'identical', text == previous, secs, flush=True)
