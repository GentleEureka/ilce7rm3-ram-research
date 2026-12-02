#!/usr/bin/env python3
"""离线 ELF/ABI 约束与默认安全熔断 (-62) Unicorn ARM 校验脚本。"""
from __future__ import annotations

import struct
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile
from unicorn import UC_ARCH_ARM, UC_HOOK_CODE, UC_MODE_ARM, Uc
from unicorn.arm_const import (
    UC_ARM_REG_LR,
    UC_ARM_REG_PC,
    UC_ARM_REG_R0,
    UC_ARM_REG_R4,
    UC_ARM_REG_R5,
    UC_ARM_REG_R6,
    UC_ARM_REG_R7,
    UC_ARM_REG_R8,
    UC_ARM_REG_R9,
    UC_ARM_REG_R10,
    UC_ARM_REG_R11,
    UC_ARM_REG_SP,
)

REPO_ROOT = Path(__file__).resolve().parent.parent
BUILD_DIR = REPO_ROOT / 'build'

BASE, STACK, END, FIXTURE = 0x10000000, 0x30000000, 0x40000000, 0x50000000
SAVED = (
    UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_R7,
    UC_ARM_REG_R8, UC_ARM_REG_R9, UC_ARM_REG_R10, UC_ARM_REG_R11,
)


def verify_so(path: Path, unthrottled: bool = True) -> None:
    assert path.is_file(), f'缺少待测 ELF 文件：{path}（请先运行 scripts/build.py）'
    with path.open('rb') as f:
        elf = ELFFile(f)
        assert elf.header.e_flags == 0x5000200, hex(elf.header.e_flags)
        tags = list(elf.get_section_by_name('.dynamic').iter_tags())
        assert not any(
            t.entry.d_tag in ('DT_INIT', 'DT_INIT_ARRAY', 'DT_PREINIT_ARRAY', 'DT_RELCOUNT')
            for t in tags
        )
        assert all(s['p_flags'] != 7 for s in elf.iter_segments() if s['p_type'] == 'PT_LOAD')
        versions = {
            a.name
            for _, children in elf.get_section_by_name('.gnu.version_r').iter_versions()
            for a in children
        }
        assert versions <= {'GLIBC_2.4'}, versions
        needed = [t.needed for t in tags if t.entry.d_tag == 'DT_NEEDED']
        assert set(needed) == {'libdl.so.2', 'libc.so.6'}, needed

        syms = list(elf.get_section_by_name('.dynsym').iter_symbols())
        exports = {s.name: s['st_value'] for s in syms if s['st_shndx'] != 'SHN_UNDEF'}

        u = Uc(UC_ARCH_ARM, UC_MODE_ARM)
        segs = [s for s in elf.iter_segments() if s['p_type'] == 'PT_LOAD']
        size = max(s['p_vaddr'] + s['p_memsz'] for s in segs)
        u.mem_map(BASE, (size + 4095) & ~4095)
        for s in segs:
            u.mem_write(BASE + s['p_vaddr'], s.data())
        for sec in elf.iter_sections():
            if sec['sh_type'] != 'SHT_REL':
                continue
            for r in sec.iter_relocations():
                addr = BASE + r['r_offset']
                if r['r_info_type'] == 23:
                    (value,) = struct.unpack('<I', u.mem_read(addr, 4))
                    u.mem_write(addr, struct.pack('<I', BASE + value))
                elif r['r_info_type'] in (2, 21) and syms[r['r_info_sym']]['st_shndx'] != 'SHN_UNDEF':
                    u.mem_write(addr, struct.pack('<I', BASE + syms[r['r_info_sym']]['st_value']))

        u.mem_map(STACK, 0x10000)
        u.mem_map(END, 4096)
        u.mem_map(FIXTURE, 4096)

        def stop(uc, address, _size, _data):
            if address == END:
                uc.emu_stop()
            if uc.mem_read(address, 2) == b'\x00\xdf':
                raise AssertionError('unexpected syscall')

        u.hook_add(UC_HOOK_CODE, stop)

        def call(name: str, arg: int = 0) -> int:
            expected = [0xABC00000 + i for i in range(8)]
            for reg, value in zip(SAVED, expected):
                u.reg_write(reg, value)
            u.reg_write(UC_ARM_REG_R0, arg)
            u.reg_write(UC_ARM_REG_SP, STACK + 0xF000)
            u.reg_write(UC_ARM_REG_LR, END | 1)
            u.emu_start(BASE + exports[name], END, count=20000)
            assert u.reg_read(UC_ARM_REG_PC) == END
            assert u.reg_read(UC_ARM_REG_SP) == STACK + 0xF000
            assert [u.reg_read(r) for r in SAVED] == expected
            return u.reg_read(UC_ARM_REG_R0)

        # 默认构建必须安全熔断，返回 -62，不调用任何系统调用
        assert call('hook_entry') == 0xFFFFFFC2
        print(f'{path.name}: PASS ELF/ABI/dependencies and default installation gate (-62)')

        if 'v62_test_admit' not in exports:
            return

        if 'v64_test_x' in exports:
            for x, y in ((123, 234), (-12, 300), (321, -9), (-32768, 32767)):
                packed = ((x & 65535) << 16) | (y & 65535)
                assert call('v64_test_x', packed) == (x & 0xFFFFFFFF)
                assert call('v64_test_y', packed) == (y & 0xFFFFFFFF)
            print('PASS compiled ARM signed touch point decoding')

        assert call('v62_test_admit', 0) == 1
        assert call('v62_test_admit', 5000) == 0
        call('v62_test_release')
        if unthrottled:
            for ts in (0, 1, 10, 50, 100, 105, 110, 200, 1249, 1250, 1251, 0xFFFFFFF0, 0x4D1, 0x4D2):
                assert call('v62_test_admit', ts) == 1
                call('v62_test_release')
        assert call('v62_test_select', 0) == 0 and call('v62_test_id') == 0x33
        assert call('v62_test_select', 1) == 0 and call('v62_test_id') == 0x32
        assert call('v62_test_select', 2) == 0xFFFFFFFF and call('v62_test_id') == 0x32
        assert call('v62_test_select', 0xFFFFFFFF) == 0xFFFFFFFF and call('v62_test_id') == 0x32

        data = bytes((i * 17) & 255 for i in range(4096))
        u.mem_write(FIXTURE, data)
        assert call('v62_test_query', FIXTURE) == 7 and bytes(u.mem_read(FIXTURE, 4096)) == data
        print('PASS gate concurrency, slot isolation, read-only fixture integrity, SP/r4-r11 preservation')


def main() -> int:
    for name in ('ram_mod_safe.so', 'ram_mod_test.so'):
        verify_so(BUILD_DIR / name, unthrottled=True)
    return 0


if __name__ == '__main__':
    sys.exit(main())
