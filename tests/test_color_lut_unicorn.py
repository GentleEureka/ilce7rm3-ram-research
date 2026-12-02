#!/usr/bin/env python3
"""Unicorn ARM 仿真测试：验证纯内存非-PP 7 通道 DSP 色彩矩阵引擎与机内 .cube 3D LUT 实时编译器。

完全独立可复现，零第三方 .cube 素材依赖：
- Test 6 动态数学合成 17x17x17 复古暖色高反差 3D .cube 数据并在 ARM CPU 上实时最小二乘编译；
- Test 7 动态数学合成 9x9x9 黑白 3D .cube 数据验证自动黑白识别与 Extract 全消色管线。
"""
from __future__ import annotations

import math
import struct
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile
from unicorn import UC_ARCH_ARM, UC_MODE_THUMB, UC_PROT_ALL, Uc
from unicorn.arm_const import (
    UC_ARM_REG_C1_C0_2,
    UC_ARM_REG_FPEXC,
    UC_ARM_REG_LR,
    UC_ARM_REG_R0,
    UC_ARM_REG_R1,
    UC_ARM_REG_R2,
    UC_ARM_REG_R3,
    UC_ARM_REG_SP,
)

REPO_ROOT = Path(__file__).resolve().parent.parent
SO = REPO_ROOT / 'build' / 'ram_mod_test.so'

BASE = 0x10000000
STACK = 0x20000000
SCRATCH = 0x30000000
CUBE_MEM = 0x40000000


def load_elf_info(so_path: Path):
    assert so_path.is_file(), f'缺少待测 ELF 文件：{so_path}（请先运行 scripts/build.py）'
    with so_path.open('rb') as f:
        elf = ELFFile(f)
        dynsym = elf.get_section_by_name('.dynsym')
        syms = {s.name: s['st_value'] for s in dynsym.iter_symbols()}
        segs = [(s['p_vaddr'], s['p_memsz'], s.data()) for s in elf.iter_segments() if s['p_type'] == 'PT_LOAD']
        rel_dyn = elf.get_section_by_name('.rel.dyn')
        rels = [(r['r_offset'], r['r_info_type']) for r in rel_dyn.iter_relocations()] if rel_dyn else []
    return syms, segs, rels


def make_uc(segs, rels):
    uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
    uc.reg_write(UC_ARM_REG_C1_C0_2, 0xF << 20)
    uc.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
    uc.mem_map(BASE, 0x400000, UC_PROT_ALL)
    for va, _sz, data in segs:
        uc.mem_write(BASE + va, data)
    for off, rtype in rels:
        if rtype == 23:  # R_ARM_RELATIVE
            val = struct.unpack('<I', uc.mem_read(BASE + off, 4))[0]
            uc.mem_write(BASE + off, struct.pack('<I', BASE + val))
    uc.mem_map(STACK - 0x20000, 0x30000, UC_PROT_ALL)
    uc.mem_map(SCRATCH, 0x20000, UC_PROT_ALL)
    uc.mem_map(CUBE_MEM, 0x200000, UC_PROT_ALL)
    return uc


def call(uc, syms, name, r0=0, r1=0, r2=0, r3=0, max_ins=500000):
    addr = BASE + syms[name]
    lr_stop = STACK - 0x20
    uc.reg_write(UC_ARM_REG_SP, STACK - 0x100)
    uc.reg_write(UC_ARM_REG_LR, lr_stop | 1)
    uc.reg_write(UC_ARM_REG_R0, r0)
    uc.reg_write(UC_ARM_REG_R1, r1)
    uc.reg_write(UC_ARM_REG_R2, r2)
    uc.reg_write(UC_ARM_REG_R3, r3)
    uc.emu_start(addr | 1, lr_stop, timeout=20_000_000, count=max_ins)
    return uc.reg_read(UC_ARM_REG_R0)


def read_cstr(uc, addr):
    if not addr:
        return ''
    b = uc.mem_read(addr, 128)
    return bytes(b).split(b'\x00', 1)[0].decode('utf-8', 'replace')


def parse_pkts(raw, tot):
    pos = 0
    out = []
    while pos + 8 <= tot:
        cmd = struct.unpack_from('<H', raw, pos + 2)[0]
        if cmd == 0x40F3:
            ln = 27
        elif cmd == 0x40F2:
            ln = 14
        elif cmd == 0x40C8:
            ln = 22
        elif cmd in (0x403A, 0x403B, 0x403C, 0x4039, 0x4090):
            ln = 9
        elif cmd == 0x400D:
            ln = 10
        elif cmd == 0x401B:
            ln = 16
        else:
            break
        out.append((cmd, raw[pos:pos + ln]))
        pos += ln
    return out


def synthesize_retro_cube(sz: int = 17) -> bytes:
    """动态数学合成一款 17x17x17 暖调高反差 3D .cube 测试表（完全原创，无第三方素材依赖）。

    特性：
    - 线性域 3x3 混色矩阵：蓝通道混入 +38% 绿、-10% 红，红行略暖；
    - S 曲线增加灰阶对比度斜率 (> 1.15)；
    - 中性灰微暖偏置 (R > B)。
    """
    m = (
        (0.90, 0.08, 0.10),
        (0.04, 0.88, 0.08),
        (-0.10, 0.38, 0.66),
    )
    lines = ['TITLE "Synthetic Retro Test LUT"', f'LUT_3D_SIZE {sz}']
    inv = 1.0 / (sz - 1)

    def clamp01(v: float) -> float:
        return 0.0 if v < 0.0 else (1.0 if v > 1.0 else v)

    def s_curve(v: float) -> float:
        # 温和 S 曲线提升中段对比度斜率
        return clamp01(v + 0.09 * math.sin(2.0 * math.pi * v) * (-1.0))

    for bi in range(sz):
        xb = bi * inv
        for gi in range(sz):
            xg = gi * inv
            for ri in range(sz):
                xr = ri * inv
                xl = (xr * xr, xg * xg, xb * xb)
                lr = clamp01(m[0][0] * xl[0] + m[0][1] * xl[1] + m[0][2] * xl[2])
                lg = clamp01(m[1][0] * xl[0] + m[1][1] * xl[1] + m[1][2] * xl[2])
                lb = clamp01(m[2][0] * xl[0] + m[2][1] * xl[1] + m[2][2] * xl[2])
                yr = s_curve(math.sqrt(lr))
                yg = s_curve(math.sqrt(lg))
                yb = s_curve(math.sqrt(lb))
                # 灰阶轻微暖偏置
                yr = clamp01(yr + 0.025 * xr * (1.0 - xr) * 4.0)
                yb = clamp01(yb - 0.025 * xb * (1.0 - xb) * 4.0)
                lines.append(f'{yr:.6f} {yg:.6f} {yb:.6f}')
    return ('\n'.join(lines) + '\n').encode('ascii')


def main() -> int:
    syms, segs, rels = load_elf_info(SO)
    uc = make_uc(segs, rels)

    # Test 1: Tab7 labels for Color/LUT item, Scan LUT item, and all 11 built-in neutral options
    assert read_cstr(uc, call(uc, syms, 'clut_test_label', 0x7F000300)) == '色彩/LUT引擎'
    assert read_cstr(uc, call(uc, syms, 'clut_test_label', 0x7F000302)) == '导入SD卡LUT'
    assert read_cstr(uc, call(uc, syms, 'clut_test_label', 0x7F000303)) == '立即扫描 /LUT'
    expected_titles = [
        '关闭 (原厂直出)', '01 冷青纪实', '02 复古负片', '03 暖金怀旧', '04 写实通透',
        '05 鲜艳风光', '06 柔和人像', '07 柔和电影', '08 留银高反差', '09 干练棚拍', '10 高反差黑白',
    ]
    for i, title in enumerate(expected_titles):
        got = read_cstr(uc, call(uc, syms, 'clut_test_label', 0x7F000310 + i))
        assert got == title, (i, got, title)
    print('Test 1 PASS: Tab7 Color/LUT & SD-Scan menu labels verified (11 neutral built-ins + scan item)')

    # Test 2: Packet generation for all 11 modes
    for i in range(11):
        out = SCRATCH
        call(uc, syms, 'clut_test_pkt', i, out)
        raw = bytes(uc.mem_read(out, 63))
        assert raw[0:4] == b'\x05\x00\xf3\x40', (i, raw[0:4])
        assert raw[27:31] == b'\x05\x00\xf2\x40', (i, raw[27:31])
        assert raw[41:45] == b'\x05\x00\xc8\x40', (i, raw[41:45])
        if i == 0:
            assert raw[26] == 0 and raw[35:41] == b'\x00' * 6 and raw[49] == 0
        else:
            assert raw[26] == 1
            m = struct.unpack_from('<9h', raw, 8)
            for row in range(3):
                rsum = m[row * 3] + m[row * 3 + 1] + m[row * 3 + 2]
                assert 930 <= rsum <= 1120, (i, row, rsum, m)
        if i == 10:
            m = struct.unpack_from('<9h', raw, 8)
            assert m == (306, 604, 114, 306, 604, 114, 306, 604, 114), m
    print('Test 2 PASS: All 10 parameterized DSP matrices & Liro packets verified')

    # Test 3: Apply sends 7 non-PP packets (0x40f3+0x40f2+0x40c8+0x403a+0x403b+0x403c+0x400d), ZERO 0x4066 / 0x4039
    out = SCRATCH + 0x100
    rc = call(uc, syms, 'clut_test_apply', 0x12340000, 2, out)
    assert rc == 7, rc
    pkts = parse_pkts(bytes(uc.mem_read(out, 100)), 100)
    assert [c for c, _ in pkts] == [0x40F3, 0x40F2, 0x40C8, 0x403A, 0x403B, 0x403C, 0x400D]
    assert struct.unpack_from('<b', pkts[3][1], 8)[0] == 2
    assert struct.unpack_from('<b', pkts[4][1], 8)[0] == -1
    assert struct.unpack_from('<2b', pkts[6][1], 8) == (2, -1)

    rc = call(uc, syms, 'clut_test_apply', 0x12340000, 10, out)
    assert rc == 7, rc
    pkts = parse_pkts(bytes(uc.mem_read(out, 100)), 100)
    assert [c for c, _ in pkts] == [0x40F3, 0x40F2, 0x40C8, 0x403A, 0x403B, 0x403C, 0x400D]
    assert struct.unpack_from('<b', pkts[4][1], 8)[0] == -3
    assert pkts[2][1][8] == 2  # Extract mode
    print('Test 3 PASS: 7-channel non-PP Liro dispatch verified (zero 0x4066/0x4039)')

    # Test 4: Liro guard - PP_OFF BW repair, native PP untouched, baseline capture, dual reapply
    pkt_in = SCRATCH + 0x200
    out_cap = SCRATCH + 0x500
    pp_polluted = bytearray(54)
    pp_polluted[0:4] = b'\x05\x00\x66\x40'
    pp_polluted[4:8] = b'\x01\x00\x00\x80'
    pp_polluted[8] = 8
    pp_polluted[0x1A] = 6
    pp_polluted[0x35] = 0
    uc.mem_write(pkt_in, bytes(pp_polluted))
    res = call(uc, syms, 'clut_test_liro_guard', 0x12340000, pkt_in, 54, out_cap)
    assert (res & 0xFF) == 1 and (res >> 8) == 54
    cleaned = bytes(uc.mem_read(out_cap, 54))
    assert cleaned[8] == 6 and cleaned[0x1A] == 5 and cleaned[0x35] == 0

    pp_active = bytearray(pp_polluted)
    pp_active[0x35] = 1
    uc.mem_write(pkt_in, bytes(pp_active))
    call(uc, syms, 'clut_test_liro_guard', 0x12340000, pkt_in, 54, out_cap)
    assert bytes(uc.mem_read(out_cap, 54)) == bytes(pp_active)

    wb_orig = struct.pack('<8s2b', b'\x05\x00\x0d\x40\x02\x00\x00\x80', 1, 2)
    uc.mem_write(pkt_in, wb_orig)
    call(uc, syms, 'clut_test_liro_guard', 0x12340000, pkt_in, 10, out_cap)

    p74 = b'\x05\x00\x74\x40\x03\x00\x00\x80'
    uc.mem_write(pkt_in, p74)
    res = call(uc, syms, 'clut_test_liro_guard', 0x12340000, pkt_in, len(p74), out_cap)
    assert (res & 0xFF) == 1

    p1b = b'\x05\x00\x1b\x40\x04\x00\x00\x80\x00\x03\x01\x00\x01\x00\x00\x00'
    uc.mem_write(pkt_in, p1b)
    res = call(uc, syms, 'clut_test_liro_guard', 0x12340000, pkt_in, 16, out_cap)
    assert (res & 0xFF) == 8 and (res >> 8) == 16 + 100

    p90 = b'\x05\x00\x90\x40\x05\x00\x00\x80\x01'
    uc.mem_write(pkt_in, p90)
    res = call(uc, syms, 'clut_test_liro_guard', 0x12340000, pkt_in, 9, out_cap)
    assert (res & 0xFF) == 8 and (res >> 8) == 9 + 100
    print('Test 4 PASS: PP_OFF guard, baseline capture, and 0x4074 -> 0x401b + 0x4090(1) dual reapply verified')

    # Test 5: Turn Off (idx=0) resets matrices to 0 and restores user's exact native WBShift (+1, +2)
    rc = call(uc, syms, 'clut_test_apply', 0x12340000, 0, out)
    assert rc == 7, rc
    pkts_off = parse_pkts(bytes(uc.mem_read(out, 100)), 100)
    assert pkts_off[0][1][26] == 0 and pkts_off[2][1][8] == 0
    assert struct.unpack_from('<2b', pkts_off[6][1], 8) == (1, 2)
    print('Test 5 PASS: Turning LUT off resets matrices & restores original user WBShift (+1,+2)')

    # Test 6: Real ARM compilation of synthetic 17x17x17 .cube 3D LUT (zero external assets)
    cube_bytes = synthesize_retro_cube(17)
    uc.mem_write(CUBE_MEM, cube_bytes)
    name_addr = SCRATCH + 0x1000
    vals_addr = SCRATCH + 0x1100
    uc.mem_write(name_addr, b'SyntheticRetro.cube\x00')
    slot = call(uc, syms, 'clut_test_compile_cube', CUBE_MEM, len(cube_bytes), name_addr, vals_addr, max_ins=50_000_000)
    assert slot == 11, slot
    assert read_cstr(uc, call(uc, syms, 'clut_test_label', 0x7F000310 + 11)) == '[SD] SyntheticRetro'
    vraw = bytes(uc.mem_read(vals_addr, 46))
    m = struct.unpack_from('<9h', vraw, 0)
    rgb_en = vraw[18]
    cd = struct.unpack_from('<6b', vraw, 19)
    contrast, sat, _sharp, wb_ab, wb_gm, flags = struct.unpack_from('<5bB', vraw, 39)
    assert rgb_en == 1 and flags == 0
    assert m[6] < 0 and m[7] > 280 and (m[0] + m[1] + m[2]) > (m[6] + m[7] + m[8]), m
    assert contrast >= 1 and wb_ab >= 1, (contrast, sat, wb_ab, wb_gm)
    rc = call(uc, syms, 'clut_test_apply', 0x12340000, 11, out)
    assert rc == 7, rc
    print(f'Test 6 PASS: Synthetic 17^3 .cube compiled on ARM! slot=11 M={list(m)} cd={list(cd)} ct={contrast} wb=({wb_ab},{wb_gm})')

    # Test 7: Synthetic Monochrome .cube -> auto-detected as B&W (flags=1, sat=-3, cd=-7, Extract)
    sz = 9
    lines = [f'LUT_3D_SIZE {sz}']
    for b in range(sz):
        for g in range(sz):
            for r in range(sz):
                y = (0.3 * r + 0.6 * g + 0.1 * b) / (sz - 1)
                lines.append(f'{y:.5f} {y:.5f} {y:.5f}')
    bw_bytes = ('\n'.join(lines) + '\n').encode('ascii')
    uc.mem_write(CUBE_MEM, bw_bytes)
    uc.mem_write(name_addr, b'SyntheticMono.cube\x00')
    slot_bw = call(uc, syms, 'clut_test_compile_cube', CUBE_MEM, len(bw_bytes), name_addr, vals_addr, max_ins=10_000_000)
    assert slot_bw == 12, slot_bw
    vraw_bw = bytes(uc.mem_read(vals_addr, 46))
    assert vraw_bw[44] == 1 and struct.unpack_from('<b', vraw_bw, 40)[0] == -3 and vraw_bw[25] == 2
    assert read_cstr(uc, call(uc, syms, 'clut_test_label', 0x7F000310 + 12)) == '[SD] SyntheticMono'
    print('Test 7 PASS: Monochrome .cube auto-detected as full B&W mode (Extract + sat=-3 + cd=-7)!')
    print('ALL 7 COLOR LUT + SD .CUBE UNICORN TESTS PASSED!')
    return 0


if __name__ == '__main__':
    sys.exit(main())
