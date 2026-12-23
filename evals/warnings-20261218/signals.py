"""Isolated warning candidates. No actions triggered, no source or command interpretation."""
import re

def classify(output):
    if re.search(r'(?m)^[^\n]*:\d+(?::\d+)?: (?:fatal )?error: \S',output): return 'a source diagnostic'
    if re.search(r'(?m)^Traceback \(most recent call last\):\n.+\n(?:.*\n){0,16}\w+(?:Error|Exception):',output): return 'a traceback'
    if re.search(r'(?m)^(?:=+ )?[1-9]\d* failed(?:,| in |$)|^FAILED \(failures=[1-9]',output):return 'a failed test summary'
    return ''

def note(results):
    name,cmd,result=results[-1]
    if not result.startswith(('OK ','ERROR ','PARTIAL ')):return ''
    if len(results)>=2 and results[-1]==results[-2] and result.startswith('ERROR ') and 'Cancelled' not in result:
        return "The last two calls had identical inputs and failures."
    if name!='shell':return ''
    if result.startswith('PARTIAL '):
        return "The end of the output is missing. The final status may be there."
    if result.startswith('OK shell exit=0\n'):
        kind=classify(result.split('\n',1)[1])
        if kind:return 'Exit 0, but output includes '+kind+'.'
    return ''

def present(results,mode,full=None):
    result=results[-1][-1]
    if mode=='base':return result
    hint=note(results)
    if not hint:return result
    if mode=='tail':
        top,head=result.split('\n',1)
        n=220
        return top+'\n'+head[:-n]+'\n[Middle omitted. Final '+str(n)+' bytes follow.]\n'+full[-n:]
    return result+'\n[KeebCode: '+hint+']'
