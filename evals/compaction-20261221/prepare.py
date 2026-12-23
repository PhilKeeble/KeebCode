import pathlib
import shutil
import subprocess
import run

ev = run.events('author')
problems = run.source_state(ev, 99)
print('replay problems', len(problems), problems[:10], flush=True)
print('files', [str(p.relative_to(run.ROOT)) for p in run.ROOT.rglob('*') if p.is_file()][:30], flush=True)
result = subprocess.run(['cmake', '-S', '.', '-B', 'build', '-DCMAKE_BUILD_TYPE=Release'], cwd=run.ROOT, capture_output=True, text=True)
print('cmake configure', result.returncode, result.stdout[-1500:], result.stderr[-1500:], flush=True)
if result.returncode == 0:
    result = subprocess.run(['cmake', '--build', 'build', '-j4'], cwd=run.ROOT, capture_output=True, text=True)
    print('cmake build', result.returncode, result.stdout[-1500:], result.stderr[-1500:], flush=True)
    if result.returncode == 0:
        correct = '1564738286724531314528672831647567235148721836544357821654861723'
        tested = subprocess.run([str(run.ROOT / 'build/puzzle'), correct], cwd=run.ROOT, capture_output=True, text=True)
        print('solution check', tested.returncode, tested.stdout.strip(), flush=True)
        if tested.returncode == 0 and tested.stdout.strip() == 'SOLVED' and pathlib.Path('/code').exists():
            shutil.copy2(run.ROOT / 'build/puzzle', '/code/reconstructed-puzzle')
