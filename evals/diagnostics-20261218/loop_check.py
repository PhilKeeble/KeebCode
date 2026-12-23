import subprocess as s, json,pathlib,time
P=pathlib.Path
P('ledger.hpp').write_text('#pragma once\n#include <string_view>\n#include <cstdint>\nstd::int64_t parse_cents(std::string_view text);\n')
for e in map(json.loads,next(P('/trial').glob('*.jsonl')).open()):
 if e['type']=='tool_batch':
  for c in e['calls']:
   if c['name']=='write':
    a=json.loads(c['arguments'])
    if a['path'].endswith('ledger.cpp'): P('ledger.cpp').write_text(a['content'])
t=time.monotonic()
p=s.run(['clang-tidy','-checks=-*,bugprone-infinite-loop','ledger.cpp','--','-std=c++20'],capture_output=True,text=True,timeout=12)
print(p.returncode,round(time.monotonic()-t,3),p.stdout[:520],p.stderr[:120])
