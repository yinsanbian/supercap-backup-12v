"""Reproducible GCC build for the actual STM32G031K8 schematic target."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys

sys.stdout.reconfigure(encoding='utf-8')
ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT/'build'

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def run(arguments):
    result = subprocess.run([str(x) for x in arguments],cwd=ROOT,
                            stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True,encoding='utf-8',errors='replace')
    if result.stdout: print(result.stdout,end='',flush=True)
    if result.returncode:
        raise RuntimeError(f'Command returned {result.returncode}: {arguments}')
    return result.stdout

def _tool_sibling(cc_path, stem):
    suffix = '.exe' if sys.platform == 'win32' else ''
    candidate = cc_path.parent / (stem + suffix)
    if candidate.is_file():
        return candidate
    plain = cc_path.parent / stem
    if plain.is_file():
        return plain
    found = shutil.which(stem)
    if found:
        return Path(found)
    return candidate

def _win_short_path(path):
    if sys.platform != 'win32':
        return str(path)
    import ctypes
    buf = ctypes.create_unicode_buffer(1024)
    n = ctypes.windll.kernel32.GetShortPathNameW(str(path), buf, len(buf))
    return buf.value if n else str(path)

def safe_lib_flags(cc_dir, gcc_version, root):
    candidates = [
        cc_dir.parent / 'lib/gcc/arm-none-eabi' / gcc_version / 'thumb/v6-m/nofp',
        cc_dir.parent / 'arm-none-eabi/lib/thumb/v6-m/nofp',
    ]
    flags = []
    for p in candidates:
        if not p.is_dir():
            continue
        try:
            rel = Path(os.path.relpath(p, root)).as_posix()
            if rel.isascii():
                flags.append('-L' + rel)
                continue
        except ValueError:
            pass
        sp = _win_short_path(p)
        flags.append('-L' + Path(sp).as_posix())
    return flags

def compiler_path(override, info, kind):
    if override:
        return Path(override)
    configured = Path(info.get(kind, {}).get('cc', '__missing__'))
    if configured.is_file():
        return configured
    pattern = 'arm-gnu*/bin/arm-none-eabi-gcc*' if kind == 'arm' else 'llvm-mingw*/bin/clang*'
    candidates = sorted(p for p in (ROOT.parent / '.tools/toolchains').glob(pattern) if p.is_file() and p.suffix in ('', '.exe'))
    if candidates:
        return candidates[-1]
    which_names = ['arm-none-eabi-gcc'] if kind == 'arm' else ['clang', 'gcc', 'cc']
    for name in which_names:
        found = shutil.which(name)
        if found:
            return Path(found)
    raise FileNotFoundError(
        'Compiler not found. Install arm-none-eabi-gcc / clang (or gcc) on PATH, '
        'run firmware/tools/bootstrap-toolchain.ps1 (Windows), or pass --cc / --host-cc explicitly.'
    )

def verify_hex(path, binary):
    base=0
    contents={}
    eof=False
    for line in path.read_text(encoding='ascii').splitlines():
        assert line.startswith(':')
        record=bytes.fromhex(line[1:])
        assert sum(record)%256==0, 'Intel HEX checksum'
        length=record[0]; address=(record[1]<<8)|record[2]; kind=record[3]
        assert len(record)==length+5
        data=record[4:4+length]
        if kind==4: base=int.from_bytes(data,'big')<<16
        elif kind==0:
            for offset,byte in enumerate(data): contents[base+address+offset]=byte
        elif kind==1: eof=True
    assert eof and min(contents)==0x08000000
    reconstructed=bytes(contents.get(0x08000000+i,0xFF) for i in range(len(binary)))
    assert reconstructed==binary, 'HEX data disagrees with BIN'
    return len(contents)

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--test',action='store_true',help='Build and execute host control/measurement tests as well')
    parser.add_argument('--cc',help='Override absolute arm-none-eabi-gcc path')
    parser.add_argument('--host-cc',help='Override Windows host C compiler')
    args=parser.parse_args()
    info_path=ROOT/'tools/toolchain-info.json'
    info=json.loads(info_path.read_text(encoding='utf-8-sig')) if info_path.is_file() else {}
    cc=compiler_path(args.cc,info,'arm')
    cc_dir=cc.parent
    objcopy=_tool_sibling(cc,'arm-none-eabi-objcopy')
    size=_tool_sibling(cc,'arm-none-eabi-size')
    objdump=_tool_sibling(cc,'arm-none-eabi-objdump')
    for tool in [cc,objcopy,size,objdump]:
        if not tool.is_file(): raise FileNotFoundError(tool)
    BUILD.mkdir(parents=True,exist_ok=True)
    vendor_records=json.loads((ROOT/'vendor/source-manifest.json').read_text(encoding='utf-8'))
    for record in vendor_records:
        vendor_file=ROOT.parent/record['path']
        assert vendor_file.is_file() and digest(vendor_file)==record['sha256'], 'Vendor source mismatch: '+str(vendor_file)
    calibration=prepare_calibration()
    version=run([cc,'--version']).splitlines()[0]
    include=['include','build/generated','vendor/stm32g0/Include','vendor/cmsis/CMSIS/Core/Include']
    flags=['-mcpu=cortex-m0plus','-mthumb','-mfloat-abi=soft','-std=c11','-Os','-g3',
           '-ffunction-sections','-fdata-sections','-fstack-usage','-Wall','-Wextra','-Werror',
           '-Wshadow','-Wundef','-DSTM32G031xx']
    flags.extend('-I'+x for x in include)
    sources=['src/main.c','src/board_stm32g031.c','src/sc_measurements.c','src/sc_control.c','src/runtime.c',
             'vendor/stm32g0/Source/Templates/system_stm32g0xx.c',
             'vendor/stm32g0/Source/Templates/gcc/startup_stm32g031xx.s']
    objects=[]; commands=[]
    for source in sources:
        obj='build/'+Path(source).stem+'.o'
        cmd=[str(cc),*flags,'-MMD','-MP','-c',source,'-o',obj]
        run(cmd); objects.append(obj)
        commands.append({'directory':str(ROOT),'file':source,'arguments':cmd})
    elf='build/supercap_g031.elf'
    # GCC's implicit absolute -L paths may fail with non-ASCII workspace paths on
    # Windows. Use relative multilib directories when on the same mount.
    gcc_version=run([cc,'-dumpfullversion']).strip()
    library_flags=safe_lib_flags(cc_dir,gcc_version,ROOT)
    run([cc,'-mcpu=cortex-m0plus','-mthumb','-mfloat-abi=soft','-nostartfiles',
         '--specs=nano.specs','--specs=nosys.specs',*library_flags,*objects,'-Tlinker/stm32g031k8.ld',
         '-Wl,--gc-sections,-Map=build/supercap_g031.map,--print-memory-usage','-o',elf])
    run([objcopy,'-O','ihex',elf,'build/supercap_g031.hex'])
    run([objcopy,'-O','binary',elf,'build/supercap_g031.bin'])
    sizes=run([size,'--format=berkeley',elf])
    (BUILD/'supercap_g031.size.txt').write_text(sizes,encoding='utf-8')
    sections=run([objdump,'-h',elf])
    (BUILD/'supercap_g031.sections.txt').write_text(sections,encoding='utf-8')
    binary=(BUILD/'supercap_g031.bin').read_bytes()
    stack,reset=struct.unpack_from('<II',binary)
    assert stack==0x20002000 and reset&1 and 0x08000000<reset<0x08010000
    hex_bytes=verify_hex(BUILD/'supercap_g031.hex',binary)
    fields=re.search(r'^\s*(\d+)\s+(\d+)\s+(\d+)\s+\d+\s+[0-9a-f]+\s+',sizes,re.M)
    assert fields
    text,data,bss=map(int,fields.groups())
    actual_bss=int(re.search(r'^\s*\d+\s+\.bss\s+([0-9a-f]+)',sections,re.M)[1],16)
    assert text+data<=65536 and data+bss<=8192
    (BUILD/'compile_commands.json').write_text(json.dumps(commands,indent=2),encoding='utf-8')
    manifest={'target':'STM32G031K8T6 / U5 option B','cpu':'Cortex-M0+ / Armv6-M',
              'clock_hz':16000000,'flash_origin':'0x08000000','flash_capacity_bytes':65536,
              'ram_capacity_bytes':8192,'compiler':version,'compiler_path':str(cc),
              'text_bytes':text,'data_bytes':data,'bss_bytes':bss,'flash_used_bytes':text+data,
              'static_ram_bytes':data+actual_bss,'reserved_stack_bytes':1536,
              'allocated_ram_including_stack_and_alignment_bytes':data+bss,
              'board_calibration':calibration,
              'initial_stack_pointer':hex(stack),'reset_vector':hex(reset),'hex_data_bytes':hex_bytes,
              'sources':[{'path':p,'sha256':digest(ROOT/p)} for p in sources],
              'headers':[{'path':p.relative_to(ROOT).as_posix(),'sha256':digest(p)} for p in sorted((ROOT/'include').glob('*.h'))],
              'linker_sha256':digest(ROOT/'linker/stm32g031k8.ld'),
              'vendor_manifest_sha256':digest(ROOT/'vendor/source-manifest.json'),
              'artifacts':[{'path':p.name,'bytes':p.stat().st_size,'sha256':digest(p)} for p in
                           [BUILD/'supercap_g031.elf',BUILD/'supercap_g031.hex',BUILD/'supercap_g031.bin',BUILD/'supercap_g031.map']],
              'hardware_tested':False,'flashed_to_hardware':False,'human_G_F_signed':False}
    (BUILD/'build-manifest.json').write_text(json.dumps(manifest,indent=2,ensure_ascii=False)+'\n',encoding='utf-8')
    if args.test:
        host=compiler_path(args.host_cc,info,'host')
        run([sys.executable,'sil/run_sil.py','--cc',str(host)])
        test_exe_name='test_measurements.exe' if sys.platform=='win32' else 'test_measurements'
        run([host,'-std=c11','-O2','-Wall','-Wextra','-Werror','-pedantic','-Iinclude',
             'tests/test_measurements.c','src/sc_measurements.c','-o','build/'+test_exe_name,'-lm'])
        result=run([str(BUILD/test_exe_name)])
        (BUILD/'measurement-test.log').write_text(result,encoding='utf-8')
        control=json.loads((BUILD/'host/control-sil-result.json').read_text(encoding='utf-8'))
        test_summary={'scope':'Host execution of production control and measurement C; no STM32 peripherals or physical power-stage qualification.',
                      'control_test_results':control['test_results'],'control_build_returncode':control['build_returncode'],
                      'control_execution_returncode':control['execution_returncode'],
                      'measurement_test_returncode':0,'measurement_stdout':result,
                      'measurement_ntc_temperature_points':146,'hardware_tested':False,
                      'inputs':[{'path':p,'sha256':digest(ROOT/p)} for p in
                                ['src/sc_control.c','src/sc_measurements.c','tests/test_control.c','tests/test_measurements.c',
                                 'include/sc_control.h','include/sc_measurements.h','include/sc_policy.h']],
                      'host_compiler':str(host)}
        (BUILD/'test-results.json').write_text(json.dumps(test_summary,indent=2)+'\n',encoding='utf-8')
    print('BUILD OK: build/supercap_g031.hex / .elf / .bin; software verification is distinct from board validation.')

def prepare_calibration():
    path=ROOT/'config/calibration.json'
    profile=json.loads(path.read_text(encoding='utf-8'))
    expected=['ADC_C1','ADC_C2','ADC_C3','ADC_C4','ADC_VIN','ADC_VOUT','ADC_IOUT','ADC_NTC1','ADC_NTC2']
    assert profile['channel_order']==expected
    gains=profile['gain_ppm']; offsets=profile['offset_mv']
    assert len(gains)==len(offsets)==9
    assert all(type(v) is int and 900000<=v<=1100000 for v in gains)
    assert all(type(v) is int and -100<=v<=100 for v in offsets)
    assert type(profile['current_zero_mv']) is int and -100<=profile['current_zero_mv']<=100
    assert type(profile['calibrated']) is bool
    evidence_hash=None
    if profile['calibrated']:
        assert profile['board_id'] not in ['', 'UNASSIGNED'] and profile['calibration_date']
        evidence=ROOT/profile['evidence_file']
        assert profile['evidence_file'] and evidence.is_file(), 'Calibration needs a real retained measurement record.'
        evidence_hash=digest(evidence)
    target=BUILD/'generated/sc_board_calibration.h'
    target.parent.mkdir(exist_ok=True)
    target.write_text('#ifndef SC_BOARD_CALIBRATION_H\n#define SC_BOARD_CALIBRATION_H\n'
        '#include "sc_measurements.h"\n'
        '#define SC_BOARD_ID '+json.dumps(profile['board_id'])+'\n'
        'static const sc_calibration_t sc_board_calibration = {\n'
        ' .gain_ppm = {'+','.join(str(v)+'u' for v in gains)+'},\n'
        ' .offset_mv = {'+','.join(str(v) for v in offsets)+'},\n'
        ' .current_zero_mv = '+str(profile['current_zero_mv'])+',\n'
        ' .calibrated = '+str(profile['calibrated']).lower()+'\n};\n#endif\n',encoding='ascii')
    return {'profile':'config/calibration.json','sha256':digest(path),'board_id':profile['board_id'],
            'calibrated':profile['calibrated'],'evidence_sha256':evidence_hash,
            'generated_header_sha256':digest(target)}

if __name__=='__main__':
    main()
