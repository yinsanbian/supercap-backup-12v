"""Compile/run the actual portable C controller on the host; no MCU emulation.

Usage: python firmware/sil/run_sil.py --cc C:/path/to/clang.exe
For a multiword driver: --cc C:/path/to/zig.exe --cc-arg cc
"""
import argparse
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
PROJECT = ROOT.parent

def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def main():
    if hasattr(sys.stdout, 'reconfigure'):
        sys.stdout.reconfigure(encoding='utf-8')
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cc')
    parser.add_argument('--cc-arg', action='append', default=[])
    parser.add_argument('--output', type=Path, default=ROOT/'build/host')
    args = parser.parse_args()
    cc = args.cc or shutil.which('cc') or shutil.which('gcc') or shutil.which('clang')
    if not cc:
        candidates = sorted((PROJECT/'.tools/toolchains').glob('llvm-mingw*/bin/clang.exe'))
        cc = str(candidates[-1]) if candidates else None
    if not cc:
        raise SystemExit('No host C compiler found. Supply --cc with a native Windows gcc/clang executable.')
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    exe = out / ('test_control.exe' if sys.platform == 'win32' else 'test_control')
    sources = [ROOT/'src/sc_control.c', ROOT/'tests/test_control.c']
    inputs = sources + [ROOT/'include/sc_control.h',ROOT/'include/sc_policy.h',Path(__file__)]
    command = [cc,*args.cc_arg,'-std=c99','-Wall','-Wextra','-Werror','-pedantic',
               '-O2','-I',str(ROOT/'include'),*(str(p) for p in sources),'-o',str(exe)]
    build = subprocess.run(command, capture_output=True, text=True, encoding='utf-8', errors='replace')
    version = subprocess.run([cc,*args.cc_arg,'--version'],capture_output=True,text=True,encoding='utf-8',errors='replace')
    result = {'generated_at_utc':datetime.now(timezone.utc).isoformat(),
              'scope':'Host execution of the production portable C control core. No STM32 peripheral, SPICE plant, or board qualification.',
              'compiler':version.stdout.splitlines()[0] if version.stdout else cc,
              'build_command':command,'build_returncode':build.returncode,
              'build_stdout':build.stdout,'build_stderr':build.stderr,
              'inputs':[{'path':str(p),'sha256':sha(p)} for p in inputs],
              'executable':str(exe),'hardware_qualified':False}
    if build.returncode == 0:
        executed = subprocess.run([str(exe)],capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=30)
        result.update({'execution_returncode':executed.returncode,
                       'stdout':executed.stdout,'stderr':executed.stderr,
                       'executable_sha256':sha(exe)})
        if executed.stdout:
            result['test_results']=json.loads(executed.stdout)
    dest = out/'control-sil-result.json'
    dest.write_text(json.dumps(result,indent=2,ensure_ascii=False)+'\n',encoding='utf-8')
    print(json.dumps({'result':str(dest),'build_returncode':build.returncode,
                      'execution_returncode':result.get('execution_returncode'),
                      'test_results':result.get('test_results')},ensure_ascii=False,indent=2))
    if build.stderr: print(build.stderr,file=sys.stderr)
    if result.get('stderr'): print(result['stderr'],file=sys.stderr)
    return 0 if build.returncode == 0 and result.get('execution_returncode') == 0 else 1

if __name__ == '__main__':
    raise SystemExit(main())
