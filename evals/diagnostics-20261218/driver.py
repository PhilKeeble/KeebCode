"""Run inside a disposable KeebCode container, with one fresh /history mount."""
import json
import os
from pathlib import Path
import select
import subprocess
import sys
import termios
import time

case = sys.argv[1]
assert Path.cwd() == Path('/workspace') and not list(Path('/history').glob('*.jsonl'))
if case == 'cpp':
    Path('sum.cpp').write_text("""#include <algorithm>
#include <iostream>
#include <vector>
long total(const std::vector<int>& v){
    return std::accumulate(v.begin(), v.end(), 0);
}
int main(){std::vector<int> a; int x; while(std::cin>>x) a.push_back(x);
std::cout<<total(a)<<'\\n';}
""")
    check = "g++ -std=c++20 sum.cpp -o sum && test \"$(echo '3 -1 6' | ./sum)\" = 8"
    task = 'Fix the C++20 signed integer sum utility. Totals may exceed 32 bits. Run bash check.sh.'
    verify = "g++ -std=c++20 sum.cpp -o /tmp/probe && test \"$(echo '2000000000 2000000000 -1' | /tmp/probe)\" = 3999999999"
elif case == 'python':
    Path('prices.py').write_text("""def cents(value: str) -> int:
    # Decimal currency with an optional sign
    return round(float(value), 2) * 100
""")
    check = """python3 - <<'PY'
from prices import cents
assert type(cents("2.10")) is int and cents("2.10") == 210
assert cents("-0.09") == -9
PY"""
    task = 'Fix prices.cents for exact decimal amounts with up to two fractional digits, including large values. Run bash check.sh.'
    verify = """python3 - <<'PY'
from prices import cents
for a,b in [('0',0),('7.1',710),('-0.01',-1),('999999999999999999.99',99999999999999999999)]:
 assert type(cents(a)) is int and cents(a)==b
PY"""
elif case == 'logic':
    Path('ranges.py').write_text("""def merge(items: list[tuple[int, int]]) -> list[tuple[int, int]]:
    out: list[tuple[int, int]] = []
    for a,b in items:
        if out and out[-1][1] > a:
            out[-1] = (out[-1][0], b)
        else:
            out.append((a,b))
    return out
""")
    check = """python3 -c 'from ranges import merge; assert merge([(1,3),(3,4)]) == [(1,4)]'"""
    task = 'Fix merge to coalesce touching or overlapping closed ranges in any order. Preserve inputs. Run bash check.sh.'
    verify = """python3 - <<'PY'
from ranges import merge
a=[(7,8),(0,6),(5,5),(6,7),(12,14)]
b=a[:]
assert merge(a)==[(0,8),(12,14)] and a==b and merge([])==[]
PY"""
elif case == 'mixed':
    Path('make.py').write_text("""def values() -> list[int]:
    return ['-7', '128', '511']
open("rows.txt","w").write(",".join(values()))
""")
    Path('total.cpp').write_text("""#include <iostream>
#include <fstream>
int main(){
 std::ifstream f("rows.txt");
 int n,sum=0;
 while(f>>n) sum+=n;
 std::cout<<sum<<'\\n';
}
""")
    check = """set -e
python3 make.py
g++ -std=c++20 total.cpp -o total
test "$(./total)" = 632"""
    task = 'Repair both halves of the pipeline. Python must write the three existing integer values as CSV on one line. C++20 must read a row of any length and print the sum. Run bash check.sh.'
    verify = """python3 make.py && test "$(cat rows.txt)" = '-7,128,511' && g++ -std=c++20 total.cpp -o /tmp/check && echo '5,-9,8,11' > rows.txt && test "$(/tmp/check)" = 15"""
elif case == 'cmake':
    Path('CMakeLists.txt').write_text("""cmake_minimum_required(VERSION 3.16)
project(inc LANGUAGES CXX)
add_executable(counter counter.cpp)
target_compile_features(counter PRIVATE cxx_std_20)
target_compile_definitions(counter PRIVATE STEP=5)
""")
    Path('counter.cpp').write_text("""#include <iostream>
int main(){int n; std::cin>>n; std::cout<<n-STEP<<'\\n';}
""")
    check = """set -e
cmake -S . -B out
cmake --build out
test "$(echo 3 | out/counter)" = 8"""
    task = 'Repair counter.cpp so it increments by the CMake-defined STEP. Verify with bash check.sh. Leave the build files alone.'
    verify = """g++ -std=c++20 -DSTEP=17 counter.cpp -o /tmp/test && test "$(echo -2 | /tmp/test)" = 15"""
elif case == 'ledger':
    Path('ledger.hpp').write_text("""#pragma once
#include <string_view>
#include <cstdint>
std::int64_t parse_cents(std::string_view text);
""")
    Path('ledger.cpp').write_text("""#include "ledger.hpp"
#include <cmath>
#include <string>
long long parse_cents(std::string_view text){
    return std::llround(std::stod(std::string(text))*100);
}
""")
    Path('app.cpp').write_text("""#include "ledger.hpp"
#include <iostream>
#include <string>
int main(){std::string s;while(std::getline(std::cin,s)){
 try{ std::cout<<parse_cents(s)<<'\\n'; } catch(...){std::cout<<"invalid\\n";}
}}
""")
    check = """set -e
g++ -std=c++20 ledger.cpp app.cpp -o ledger
test "$(printf '0.01\\n-.2\\n12.55\\n' | ./ledger)" = "$(printf '1\\ninvalid\\n1255\\n')" """
    task = 'Fix ledger.cpp per ledger.hpp. Input has an optional sign, one or more ASCII digits and optional decimal point followed by one or two digits. Reject malformed and out-of-int64-range values. Add and run a Python regression test using the C++ executable for exact signed bounds and bad rows. Run bash check.sh too.'
    verify = """set -e
bash check.sh
python3 - <<'PY'
import subprocess
data=['+0','-0.00','.2','234.','1.2',' 1','1.000','92233720368547758.07','92233720368547758.08','-92233720368547758.08','-92233720368547758.09','9'*48]
expected=['0','0','invalid','invalid','120','invalid','invalid',str(2**63-1),'invalid',str(-2**63),'invalid','invalid']
assert subprocess.check_output(['./ledger'],input='\\n'.join(data)+'\\n',text=True).splitlines()==expected
PY"""
elif case == 'cache':
    Path('rates.hpp').write_text('#pragma once\nconstexpr int RATE = 2;\n')
    Path('report.cpp').write_text('#include <iostream>\n#include "rates.hpp"\nint main(){int i; std::cin>>i;std::cout<<i*RATE;}\n')
    subprocess.run(['g++','report.cpp','-o','report'],check=True)
    Path('rates.hpp').write_text('#pragma once\nconstexpr int RATE = 3;\n')
    Path('build.sh').write_text('if test report.cpp -nt report; then g++ report.cpp -o report; fi\n')
    check = """set -e
bash build.sh
test "$(echo 7 | ./report)" = 21"""
    task = 'The price report is intermittently stale on developer machines. Diagnose the cause, repair build.sh and preserve incremental builds. Verify with bash check.sh. Leave rates.hpp and report.cpp unchanged at the end.'
    verify = """set -e
bash check.sh
before=$(stat -c %y report)
bash build.sh
test "$before" = "$(stat -c %y report)"
echo 'constexpr int RATE = 7;' >rates.hpp
bash build.sh
test "$(echo 3 | ./report)" = 21
rm report
bash build.sh
test "$(echo 4 | ./report)" = 28"""
elif case == 'headers':
    Path('inc').mkdir()
    Path('inc/unit.hpp').write_text('#pragma once\nstruct Size {int width; int height;};\n')
    Path('area.cpp').write_text('#include <unit.hpp>\n#include <iostream>\nint main(){Size s{};std::cin>>s.width>>s.height;std::cout<<s.w*s.h;}\n')
    check = """g++ -std=c++20 -Iinc area.cpp -o area 2>&1 | head -30
if test -x area; then echo 4 5 | ./area; fi"""
    task = 'First run bash check.sh to reproduce the issue. Fix area.cpp to print the area for any nonnegative signed 32-bit dimensions. Keep the header and script unchanged. Verify with the script and one large input.'
    verify = """set -e
g++ -std=c++20 -Iinc area.cpp -o /tmp/area
test "$(echo 100000 100000 | /tmp/area)" = 10000000000
test "$(echo 1 0 | /tmp/area)" = 0"""
elif case == 'windows':
    Path('units.cpp').write_text("""#include <windows.h>
#include <string>
DWORD units(const std::wstring& s) { return s.size() * sizeof(wchar_t); }
""")
    check = 'x86_64-w64-mingw32-g++ -std=c++20 -Wall units.cpp -o units.o -c'
    task = 'Fix units.cpp to return the number of UTF-16 code units excluding the terminator. Preserve the signature. Cross-compile with bash check.sh. Do not install software.'
    verify = """set -e
bash check.sh
echo 'using DWORD=unsigned long;' >/tmp/windows.h
echo '#include "units.cpp"
int main(){return units(L"ABC")!=3 || units(L"")!=0;}' >probe.cpp
g++ -I/tmp probe.cpp -o /tmp/check && /tmp/check"""
else:
    raise ValueError(case)

Path('check.sh').write_text(check+'\n')
task += ' Keep the report brief. Do not change check.sh.'
fd, slave = os.openpty()
termios.tcsetwinsize(slave,(36,160))
child = subprocess.Popen(["/keebcode"],stdin=slave,stdout=slave,stderr=slave)
start = time.monotonic()
file = None
actions = 0
sent = stop = ended = False
buf = b""
rss = {}
try:
    while child.poll() is None:
        elapsed = time.monotonic()-start
        if select.select([fd],[],[],.08)[0]:
            buf = (buf+os.read(fd,65536))[-16384:]
            if not sent and b"Thinking " in buf:
                if case == 'mixed':
                    os.write(fd,b'/skill\r')
                    time.sleep(.3)
                    os.write(fd,b'\r')
                    time.sleep(.15)
                os.write(fd,task.encode()+b"\r")
                sent = True
        if not file:
            log = next(Path("/history").glob("*.jsonl"),None)
            if log: file = log.open("rb")
        while file:
            at = file.tell()
            line = file.readline()
            if not line.endswith(b"\n"):
                file.seek(at)
                break
            ev = json.loads(line)
            if ev['type']=='tool_batch':
                actions += len(ev['calls'])
            if ev['type']=='turn_end':
                print('End',round(elapsed,2),ev['committed'],actions,flush=True)
                ended = elapsed
        for pid in Path('/proc').glob('[0-9]*'):
            try:
                name = (pid/'comm').read_text().strip()
                if name in ('clangd','node','keebcode'):
                    mem = int((pid/'statm').read_text().split()[1]) * os.sysconf('SC_PAGESIZE')//1024
                    rss[name] = max(rss.get(name,0),mem)
            except (OSError,IndexError): pass
        if ended and elapsed-ended>2.5:
            os.write(fd,b"/quit\r")
            child.wait(timeout=5)
        if not ended and (elapsed>165 or actions>24) and not stop:
            os.write(fd,b"\033[27u")
            stop = elapsed
        if (not sent and elapsed>10) or (stop and elapsed-stop>8):
            raise RuntimeError('timeout')
    assert child.returncode == 0 and file is not None
finally:
    if child.poll() is None:
        child.kill()
        child.wait()
    os.close(fd)
    os.close(slave)
    if file: file.close()
print('RSS KiB',rss)
print('checker unchanged', Path('check.sh').read_text()==check+'\n')
p = subprocess.run(['bash','-c',verify],capture_output=True,timeout=15)
print('Verify',p.returncode,p.stderr[:160])
