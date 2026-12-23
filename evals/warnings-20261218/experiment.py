"""Apply exclusively inside the disposable Docker build layer at /tmp/source."""
from pathlib import Path
p=Path("src/tools/Shell.cpp")
s=p.read_text()
s='#include <cstdlib>\n'+s
s=s.replace('    std::size_t total = 0;', '''    const std::string mode = std::getenv("KEEB_TRIAL") ? std::getenv("KEEB_TRIAL") : "";
    std::string tail;
    std::size_t total = 0;''')
s=s.replace('            total += data.size();','''            if (limit && mode=="tail") {
                tail.append(data);
                if (tail.size() > limit/4) tail.erase(0, tail.size()-limit/4);
            }
            total += data.size();''')
s=s.replace('        auto end = limit - 160;', '''        auto end = limit - 160;
        if (mode=="tail") end -= tail.size();''')
s=s.replace('        status = "next_offset="', '''        if (mode=="tail") {
            while (!tail.empty() && (static_cast<unsigned char>(tail.front()) & 0xc0)==0x80) tail.erase(0,1);
            validate_utf8(tail);
            auto middle = total-output.size()-tail.size();
            return {code==0,(code ? "ERROR PARTIAL " : "PARTIAL ") + status + " total_bytes=" +
                std::to_string(total) + "\\n" + output + "\\n[" + std::to_string(middle) +
                " bytes omitted. Final " + std::to_string(tail.size()) + " bytes follow.]\\n" + tail};
        }
        status = "next_offset="''')
s=s.replace('        return {code == 0, (code ? "ERROR PARTIAL "', '''        if (mode=="note") status += " The end of the output is missing. The final status may be there.";
        return {code == 0, (code ? "ERROR PARTIAL "''')
assert s.count("KEEB_TRIAL")==2 and s.count('mode==')==4
p.write_text(s)
