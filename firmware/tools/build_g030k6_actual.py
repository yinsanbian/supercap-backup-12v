"""Build STM32G030K6T6 (32 KiB Flash) firmware adapted to actual soldered E24 resistors.

Actual soldered ADC divider resistors (2026-11-29):
  - R5 = 180k / R6 = 1M   -> x1.180 (ADC_C1)
  - R7 = 750k / R8 = 1M   -> x1.750 (ADC_C2)
  - R9 = 1.5M / R10 = 1M  -> x2.500 (ADC_C3)
  - R11 = 3.3M / R12 = 1M -> x4.300 (ADC_C4)
  - R13 = 430k / R14 = 100k -> x5.300 (ADC_VIN)
  - R15 = 430k / R16 = 100k -> x5.300 (ADC_VOUT)

MCU Flash adaptation:
  - STM32G030K6T6: 32 KiB Flash (0x08000000..0x08007FFF), 8 KiB RAM
  - Code Flash: 30 KiB (0x08000000..0x080077FF)
  - SC_NVM page: Page 15 (0x08007800..0x08007FFF)
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

if hasattr(sys.stdout, 'reconfigure'):
    sys.stdout.reconfigure(encoding='utf-8')
ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / 'build_g030k6_actual'
PREBUILT_FW = ROOT / 'prebuilt' / 'stm32g030k6_actual'

sys.path.insert(0, str(ROOT / 'tools'))
import build as base_build


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cc', help='Override arm-none-eabi-gcc path')
    parser.add_argument('--host-cc', help='Override host C compiler path')
    parser.add_argument('--update-prebuilt', action='store_true', help='Copy built HEX/BIN into firmware/prebuilt/stm32g030k6_actual/')
    args = parser.parse_args()

    info_path = ROOT / 'tools/toolchain-info.json'
    info = json.loads(info_path.read_text(encoding='utf-8-sig')) if info_path.is_file() else {}
    cc = base_build.compiler_path(args.cc, info, 'arm')
    host_cc = base_build.compiler_path(args.host_cc, info, 'host')
    cc_dir = cc.parent
    objcopy = base_build._tool_sibling(cc, 'arm-none-eabi-objcopy')
    size = base_build._tool_sibling(cc, 'arm-none-eabi-size')
    objdump = base_build._tool_sibling(cc, 'arm-none-eabi-objdump')

    BUILD.mkdir(parents=True, exist_ok=True)
    calibration = base_build.prepare_calibration()

    include = ['include', 'build/generated', 'vendor/stm32g0/Include', 'vendor/cmsis/CMSIS/Core/Include']
    flags = [
        '-mcpu=cortex-m0plus', '-mthumb', '-mfloat-abi=soft', '-std=c11', '-Os', '-g3',
        '-ffunction-sections', '-fdata-sections', '-fstack-usage',
        '-Wall', '-Wextra', '-Werror', '-Wshadow', '-Wundef',
        '-DSTM32G031xx', '-DSC_TARGET_G030K6', '-DSC_ADC_DIVIDER_ACTUAL_20261129',
    ]
    flags.extend('-I' + x for x in include)

    sources = [
        'src/main.c', 'src/board_stm32g031.c', 'src/sc_measurements.c',
        'src/sc_control.c', 'src/runtime.c',
        'vendor/stm32g0/Source/Templates/system_stm32g0xx.c',
        'vendor/stm32g0/Source/Templates/gcc/startup_stm32g031xx.s',
    ]

    objects = []
    for source in sources:
        obj = 'build_g030k6_actual/' + Path(source).stem + '.o'
        base_build.run([str(cc), *flags, '-c', source, '-o', obj])
        objects.append(obj)

    elf = 'build_g030k6_actual/supercap_g030k6_actual.elf'
    hex_out = BUILD / 'supercap_g030k6_actual.hex'
    bin_out = BUILD / 'supercap_g030k6_actual.bin'
    map_out = 'build_g030k6_actual/supercap_g030k6_actual.map'

    gcc_version = base_build.run([cc, '-dumpfullversion']).strip()
    library_flags = base_build.safe_lib_flags(cc_dir, gcc_version, ROOT)

    base_build.run([
        cc, '-mcpu=cortex-m0plus', '-mthumb', '-mfloat-abi=soft', '-nostartfiles',
        '--specs=nano.specs', '--specs=nosys.specs', *library_flags, *objects,
        '-Tlinker/stm32g030k6.ld',
        f'-Wl,--gc-sections,-Map={map_out},--print-memory-usage',
        '-o', elf,
    ])
    base_build.run([objcopy, '-O', 'ihex', elf, 'build_g030k6_actual/supercap_g030k6_actual.hex'])
    base_build.run([objcopy, '-O', 'binary', elf, 'build_g030k6_actual/supercap_g030k6_actual.bin'])

    sizes = base_build.run([size, '--format=berkeley', elf])
    binary = bin_out.read_bytes()
    stack, reset = struct.unpack_from('<II', binary)
    assert stack == 0x20002000, f'Unexpected SP: {hex(stack)}'
    assert (reset & 1) and (0x08000000 < reset < 0x08007800), f'Unexpected Reset: {hex(reset)}'
    assert len(binary) <= 30 * 1024, f'Binary exceeds 30 KiB: {len(binary)}'
    base_build.verify_hex(hex_out, binary)

    # Verify NVM address 0x08007800 is compiled in (and 0x0800f800 is NOT!)
    disasm = subprocess.run([str(objdump), '-d', elf], cwd=ROOT, capture_output=True, text=True, check=True).stdout
    assert '08007800' in disasm.lower(), 'Missing G030K6 NVM address 0x08007800!'
    assert '0800f800' not in disasm.lower(), 'Stale G031K8 NVM address 0x0800f800 still present!'

    # Host verification of actual E24 ADC divider multipliers!
    test_c_rel = 'build_g030k6_actual/test_actual_dividers.c'
    test_exe_name = 'test_actual_dividers.exe' if sys.platform == 'win32' else 'test_actual_dividers'
    test_exe_rel = 'build_g030k6_actual/' + test_exe_name
    test_c = BUILD / 'test_actual_dividers.c'
    test_c.write_text(r'''
#include "sc_measurements.h"
#include <assert.h>
#include <stdio.h>
static uint16_t adc_mv(unsigned mv) { return (uint16_t)((mv * 4095u + 1650u) / 3300u); }
int main(void) {
    sc_adc_frame_t f = {{0}, 1500u, 100u, true};
    /* Expected pin mV at 4 x 2500mV cells (taps 2500,5000,7500,10000), VIN=12000, VOUT=12000 */
    /* R5=180k/1M(1.18), R7=750k/1M(1.75), R9=1.5M/1M(2.50), R11=3.3M/1M(4.30), R13/15=430k/100k(5.30) */
    unsigned pin_mv[9] = {2119u, 2857u, 3000u, 2326u, 2264u, 2264u, 500u, 1650u, 1650u};
    for (unsigned i = 0; i < 9; ++i) f.count[i] = adc_mv(pin_mv[i]);
    f.count[9] = 1364u; /* VDDA = 3300 mV */
    sc_calibration_t cal;
    sc_measurements_t m;
    sc_calibration_nominal(&cal);
    sc_decode_frame(&f, &cal, &m);
    assert(m.valid && m.errors == 0u);
    for (unsigned i = 0; i < 4; ++i) {
        assert(m.cell_mv[i] >= 2490u && m.cell_mv[i] <= 2510u);
    }
    assert(m.vin_mv >= 11985u && m.vin_mv <= 12015u);
    assert(m.vout_mv >= 11985u && m.vout_mv <= 12015u);
    printf("PASS G030K6 actual E24 dividers: cells=%u,%u,%u,%u mV vin=%u mV vout=%u mV\n",
           m.cell_mv[0], m.cell_mv[1], m.cell_mv[2], m.cell_mv[3], m.vin_mv, m.vout_mv);
    return 0;
}
''', encoding='ascii')
    base_build.run([
        str(host_cc), '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
        '-DSC_ADC_DIVIDER_ACTUAL_20261129', '-Iinclude',
        test_c_rel, 'src/sc_measurements.c', '-o', test_exe_rel, '-lm'
    ])
    base_build.run([str(BUILD / test_exe_name)])

    if args.update_prebuilt:
        PREBUILT_FW.mkdir(parents=True, exist_ok=True)
        shutil.copy2(hex_out, PREBUILT_FW / 'supercap_g030k6_actual.hex')
        shutil.copy2(bin_out, PREBUILT_FW / 'supercap_g030k6_actual.bin')
        print('Updated prebuilt:', PREBUILT_FW)

    print(f'G030K6 ACTUAL BUILD OK! Size={len(binary)} bytes (<=30720), NVM=0x08007800 (Page 15)')


if __name__ == '__main__':
    main()
