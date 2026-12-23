import sys,tempfile,pathlib,os,json,time
sys.path.insert(0,'/checks')
sys.argv=['test','/keebcode']
from loopback import chat_server,terminal
P=pathlib.Path
with tempfile.TemporaryDirectory() as home,chat_server() as s:
 cfg=P(home)/'.keebcode'
 cfg.mkdir()
 assert not list(P('/workspace').iterdir())
 (cfg/'settings.toml').write_text('[diagnostics]\nenabled=true\n[history]\nenabled=true\nflush_interval_ms=25\n[tools]\nenabled=["write","shell","edit"]\n')
 (cfg/'models.toml').write_text('[general]\nmodel="test"\n[test]\nendpoint="http://127.0.0.1:'+str(s.server_port)+'/v1/"\nmodel="test"\nname="Trial"\ncontext=32768\nmax_tokens=128\nkeep_recent_tokens=1\nsummary_max_tokens=4096\n')
 s.script=[([("write",{"path":"example.cpp","content":"int main(){return absent;}\n"}),("write",{"path":"f.py","content":"def f()->int:\n return 'oops'\n"}),('shell',{'command':'test -z "$CMAKE_EXPORT_COMPILE_COMMANDS" || echo active'})],300,10,2,'stop'),('done',500,10,2,'stop')]
 with terminal(home,160,work=P('/workspace')) as (fd,child,wait,_):
  os.write(fd,b'test\r')
  wait(b'done',6)
  for i in range(120):
   time.sleep(.05)
   log=next(P('/history').glob('*.jsonl')).read_text()
   if 'Pyright' in log and 'clangd' in log:break
  assert 'Pyright' in log and 'clangd' in log
  assert s.requests[-1]['messages'][-1]['content'].strip().endswith('active')
  os.write(fd,b'!echo local_sentinel\r')
  wait(b'LOCAL',3)
  time.sleep(.5)
  os.write(fd,b'/quit\r')
  assert child.wait(timeout=5)==0
 log=next(P('/history').glob('*.jsonl')).read_text()
 assert 'local_sentinel' not in log
 print("Windows bind OK", [e['category'] for e in map(json.loads,log.splitlines()) if e['type']=='diagnostic'])
