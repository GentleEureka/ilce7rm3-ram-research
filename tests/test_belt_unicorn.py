# -*- coding: utf-8 -*-
"""
使用 ARM Unicorn 机器码仿真测试 ram_mod_debug.so 的 Fn 二级 Belt / Popup 触摸修复效果。
"""
import struct
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_CODE, UC_HOOK_INTR
from unicorn.arm_const import (
    UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_R7,
    UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_CPSR,
    UC_ARM_REG_C1_C0_2, UC_ARM_REG_FPEXC,
)

SO_PATH = Path(__file__).resolve().parent.parent / 'build' / 'ram_mod_debug.so'
BASE = 0x10000000
STUB_PAGE = 0x20000000
STACK_TOP = 0x30100000
HEAP_PAGE = 0x40000000
VU2_BASE = 0x50000000
STOP_ADDR = STUB_PAGE + 0xF000

RAW_KEY_CENTER = 0x15010060
RAW_KEY_UP = 0x15010070
RAW_KEY_DOWN = 0x15010080
RAW_KEY_RIGHT = 0x15010090
RAW_KEY_LEFT = 0x150100A0
RAW_KEY_MENU = 0x15010110
RAW_KEY_FN = 0x15010120


def align_up(v, a=0x1000):
    return (v + a - 1) & ~(a - 1)


def align_dn(v, a=0x1000):
    return v & ~(a - 1)


class V65Sim:
    def __init__(self):
        self.uc = Uc(UC_ARCH_ARM, UC_MODE_ARM)
        # 开启 VFP/NEON 支持浮点指令 (belt_round_f32 / calcWorldClipArea)
        cpacr = self.uc.reg_read(UC_ARM_REG_C1_C0_2)
        self.uc.reg_write(UC_ARM_REG_C1_C0_2, cpacr | (0xF << 20))
        self.uc.reg_write(UC_ARM_REG_FPEXC, 0x40000000)

        self.syms = {}
        self.stubs = {}
        self.sent_keys = []
        self.rects = {}          # ptr -> (fx, fy, fw, fh)
        self.grid_items = {}     # (grid_ptr, idx) -> item_ptr
        self.belt_state = {}     # belt_ptr -> dict(kind, cnt, cur, pad, vis, is_loop)
        self.mpop_state = {}     # popup_ptr -> dict(vis_cnt, cur)

        self._load_elf()
        self.uc.mem_map(STUB_PAGE, 0x10000)
        self.uc.mem_map(STACK_TOP - 0x40000, 0x40000)
        self.uc.mem_map(HEAP_PAGE, 0x100000)
        self.uc.mem_map(VU2_BASE, 0x600000)

        # 初始化 stub 区：放 ARM 模式 bx lr (0xe12fff1e) + nop；让硬件自己依据 LR[0] 切 Thumb/ARM 返回！
        for off in range(0, 0x4000, 16):
            self.uc.mem_write(STUB_PAGE + off, struct.pack('<I', 0xE12FFF1E))

        self._wire_symbols()
        self.uc.hook_add(UC_HOOK_CODE, self._on_code, begin=STUB_PAGE, end=STUB_PAGE + 0x4000)
        self.uc.hook_add(UC_HOOK_CODE, self._on_vu2, begin=VU2_BASE + 0x5510C0, end=VU2_BASE + 0x5510C4)
        self.uc.hook_add(UC_HOOK_INTR, self._on_intr)

    def _on_intr(self, uc, intno, user_data):
        if intno == 2:  # SWI / SVC
            nr = uc.reg_read(UC_ARM_REG_R7)
            if nr == 78:  # gettimeofday(tv=r0, tz=r1)
                r0 = uc.reg_read(UC_ARM_REG_R0)
                if r0:
                    uc.mem_write(r0, b'\x00' * 8)
                uc.reg_write(UC_ARM_REG_R0, 0)
                return
            if nr == 263:  # clock_gettime(clk_id=r0, ts=r1)
                r1 = uc.reg_read(UC_ARM_REG_R1)
                if r1:
                    uc.mem_write(r1, b'\x00' * 8)
                uc.reg_write(UC_ARM_REG_R0, 0)
                return
        raise RuntimeError(f'Unhandled intr {intno}')

    def _load_elf(self):
        with open(SO_PATH, 'rb') as f:
            raw = f.read()
            f.seek(0)
            elf = ELFFile(f)

            max_va = 0
            for seg in elf.iter_segments():
                if seg.header.p_type == 'PT_LOAD':
                    end_va = seg.header.p_vaddr + seg.header.p_memsz
                    if end_va > max_va:
                        max_va = end_va
            self.uc.mem_map(BASE, align_up(max_va + 0x10000))
            self.uc.mem_write(BASE, b'\x00' * align_up(max_va + 0x10000))

            for seg in elf.iter_segments():
                if seg.header.p_type == 'PT_LOAD':
                    va = BASE + seg.header.p_vaddr
                    po = seg.header.p_offset
                    fs = seg.header.p_filesz
                    self.uc.mem_write(va, raw[po:po + fs])

            symtab = elf.get_section_by_name('.symtab')
            for s in symtab.iter_symbols():
                if s.name and s.entry.st_value:
                    self.syms[s.name] = BASE + s.entry.st_value

            # 应用重定位 (.rel.dyn 与 .rel.plt)
            for sname in ('.rel.dyn', '.rel.plt'):
                relsec = elf.get_section_by_name(sname)
                dynsym = elf.get_section_by_name('.dynsym')
                if not relsec:
                    continue
                for r in relsec.iter_relocations():
                    off = BASE + r.entry.r_offset
                    rtype = r.entry.r_info_type
                    sym = dynsym.get_symbol(r.entry.r_info_sym) if dynsym else None
                    if rtype == 23:  # R_ARM_RELATIVE
                        val = self.r32(off)
                        self.w32(off, BASE + val)
                    elif rtype in (21, 22):  # R_ARM_GLOB_DAT / JUMP_SLOT
                        name = sym.name if sym else ''
                        stub_va = self._alloc_stub(name)
                        self.w32(off, stub_va)
                    elif rtype == 2:  # R_ARM_ABS32
                        if sym and sym.entry.st_value:
                            self.w32(off, self.r32(off) + BASE + sym.entry.st_value)

    def _alloc_stub(self, name):
        idx = len(self.stubs) + 1
        va = STUB_PAGE + idx * 16
        self.stubs[va] = name
        return va

    def _wire_symbols(self):
        # 绑定外部函数桩
        self.fn_stubs = {}
        for fn_name in (
            'widget_world_clip', 'grid_get_item', 'grid_calc_idx',
            'fn_callback_convert', 'orig_input_servant',
            'orig_belt_zako_open', 'orig_belt_zako_update', 'orig_belt_zako_scroll',
            'orig_belt_wheel_open', 'orig_belt_wheel_update', 'orig_belt_wheel_scroll',
            'orig_belt_data_open', 'orig_belt_data_update', 'orig_belt_data_scroll',
            'orig_mpop_open', 'orig_mpop_close', 'orig_mpop_move_hlt',
        ):
            self.fn_stubs[fn_name] = self._alloc_stub(fn_name)

        self.w32(self.syms['g_widget_world_clip'], self.fn_stubs['widget_world_clip'])
        self.w32(self.syms['g_grid_get_item'], self.fn_stubs['grid_get_item'])
        self.w32(self.syms['g_grid_calc_idx'], self.fn_stubs['grid_calc_idx'])
        self.w32(self.syms['g_fn_callback_convert'], self.fn_stubs['fn_callback_convert'])
        self.w32(self.syms['g_orig_input_servant'], self.fn_stubs['orig_input_servant'])
        self.w32(self.syms['g_orig_belt_zako_open'], self.fn_stubs['orig_belt_zako_open'])
        self.w32(self.syms['g_orig_belt_zako_update'], self.fn_stubs['orig_belt_zako_update'])
        self.w32(self.syms['g_orig_belt_zako_scroll'], self.fn_stubs['orig_belt_zako_scroll'])
        self.w32(self.syms['g_orig_belt_wheel_open'], self.fn_stubs['orig_belt_wheel_open'])
        self.w32(self.syms['g_orig_belt_wheel_update'], self.fn_stubs['orig_belt_wheel_update'])
        self.w32(self.syms['g_orig_belt_wheel_scroll'], self.fn_stubs['orig_belt_wheel_scroll'])
        self.w32(self.syms['g_orig_belt_data_open'], self.fn_stubs['orig_belt_data_open'])
        self.w32(self.syms['g_orig_belt_data_update'], self.fn_stubs['orig_belt_data_update'])
        self.w32(self.syms['g_orig_belt_data_scroll'], self.fn_stubs['orig_belt_data_scroll'])
        self.w32(self.syms['g_orig_mpop_open'], self.fn_stubs['orig_mpop_open'])
        self.w32(self.syms['g_orig_mpop_close'], self.fn_stubs['orig_mpop_close'])
        self.w32(self.syms['g_orig_mpop_move_hlt'], self.fn_stubs['orig_mpop_move_hlt'])
        self.w32(self.syms['g_vu2_base'], VU2_BASE)
        self.w32(self.syms['g_libobj_base'], VU2_BASE + 0x300000)

        # viewUnified2.so get_vis_cnt 函数位于 VU2_BASE + 0x5510c1 (Thumb): 只放 Thumb bx lr (0x4770)
        self.uc.mem_write(VU2_BASE + 0x5510C0, struct.pack('<HH', 0x4770, 0xBF00))

    def r32(self, addr):
        return struct.unpack('<I', self.uc.mem_read(addr, 4))[0]

    def r32s(self, addr):
        return struct.unpack('<i', self.uc.mem_read(addr, 4))[0]

    def w32(self, addr, val):
        self.uc.mem_write(addr, struct.pack('<I', val & 0xFFFFFFFF))

    def w32s(self, addr, val):
        self.uc.mem_write(addr, struct.pack('<i', val))

    def wf32(self, addr, val):
        self.uc.mem_write(addr, struct.pack('<f', float(val)))

    def w8(self, addr, val):
        self.uc.mem_write(addr, bytes([val & 0xFF]))

    def _on_vu2(self, uc, address, size, user_data):
        if (address & ~1) == (VU2_BASE + 0x5510C0):
            popup = uc.reg_read(UC_ARM_REG_R0)
            st = self.mpop_state.get(popup, {'vis_cnt': 3})
            uc.reg_write(UC_ARM_REG_R0, st['vis_cnt'])

    def _on_code(self, uc, address, size, user_data):
        name = self.stubs.get(address)
        if not name:
            return
        r0 = uc.reg_read(UC_ARM_REG_R0)
        r1 = uc.reg_read(UC_ARM_REG_R1)
        r2 = uc.reg_read(UC_ARM_REG_R2)
        r3 = uc.reg_read(UC_ARM_REG_R3)
        ret = 0

        if name == 'usleep':
            ret = 0
        elif name == 'widget_world_clip':
            if r0 in self.rects:
                fx, fy, fw, fh = self.rects[r0]
                self.wf32(r1, fx)
                self.wf32(r2, fy)
                self.wf32(r3, fw)
                sp0 = self.r32(uc.reg_read(UC_ARM_REG_SP))
                self.wf32(sp0, fh)
                ret = 1
            else:
                ret = 0
        elif name == 'grid_get_item':
            ret = self.grid_items.get((r0, struct.unpack('<i', struct.pack('<I', r1))[0]), 0)
        elif name == 'grid_calc_idx':
            raw = struct.unpack('<i', struct.pack('<I', r1))[0]
            lnum = self.r32s(r0 + 0x320)
            ret = (raw % lnum) if lnum > 0 else raw
        elif name == 'fn_callback_convert':
            key = self.r32(r1)
            down = self.r32(r1 + 8)
            if down == 1:
                self.sent_keys.append(key)
                # 同步模拟 Belt 光标移动
                cur_belt = self.r32(self.syms['g_nav_cur_belt'])
                if cur_belt in self.belt_state and key in (RAW_KEY_UP, RAW_KEY_DOWN):
                    bs = self.belt_state[cur_belt]
                    cnt = bs['cnt']
                    if key == RAW_KEY_DOWN:
                        bs['cur'] = (bs['cur'] + 1) % cnt
                    else:
                        bs['cur'] = (bs['cur'] - 1) % cnt
                    self.w32s(bs['tgt_ptr'], bs['cur'])
                    self.w8(bs['flg_ptr'], 1)
                cur_mp = self.r32(self.syms['g_nav_cur_mpop'])
                if cur_mp in self.mpop_state and key in (RAW_KEY_UP, RAW_KEY_DOWN):
                    ms = self.mpop_state[cur_mp]
                    # 真实固件 PAS_MenuPopup::moveHlt 读取 [popup+0x630D] 后 +1/-1 写回 [popup+0x630D]
                    cur_hlt = self.uc.mem_read(cur_mp + 0x630D, 1)[0]
                    if key == RAW_KEY_DOWN and cur_hlt + 1 < ms['vis_cnt']:
                        cur_hlt += 1
                    elif key == RAW_KEY_UP and cur_hlt > 0:
                        cur_hlt -= 1
                    ms['cur'] = cur_hlt
                    self.w8(cur_mp + 0x630D, cur_hlt)
            ret = 0
        elif name in ('orig_belt_zako_open', 'orig_belt_zako_update',
                      'orig_belt_wheel_open', 'orig_belt_wheel_update',
                      'orig_belt_data_open', 'orig_belt_data_update',
                      'orig_mpop_open', 'orig_mpop_move_hlt'):
            ret = 1
        elif name == 'orig_input_servant':
            ret = 1

        uc.reg_write(UC_ARM_REG_R0, ret & 0xFFFFFFFF)

    def call(self, fn_addr, *args):
        uc = self.uc
        for i, v in enumerate(args[:4]):
            uc.reg_write([UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3][i], v & 0xFFFFFFFF)
        sp = STACK_TOP - 0x40
        uc.reg_write(UC_ARM_REG_SP, sp)
        uc.reg_write(UC_ARM_REG_LR, STOP_ADDR)
        uc.emu_start(fn_addr, STOP_ADDR, timeout=2000000)
        return uc.reg_read(UC_ARM_REG_R0)

    def tap(self, x, y, fn_sub=True, mpop=False, belt=True):
        self.w32(self.syms['g_nav_fn_subview'], 1 if fn_sub else 0)
        self.w32(self.syms['g_nav_fn_open'], 0)
        self.w32(self.syms['g_nav_menu_active'], 0)
        self.w32(self.syms['g_nav_popup_open'], 0)
        self.w32(self.syms['g_nav_mpop_open'], 1 if mpop else 0)
        self.w32(self.syms['g_nav_belt_open'], 1 if belt else 0)
        packed = ((x & 0xFFFF) << 16) | (y & 0xFFFF)
        inp = HEAP_PAGE + 0x1000
        self.sent_keys.clear()
        self.uc.mem_write(inp, struct.pack('<4I', 0x11013001, packed, 1, 0))
        self.call(self.syms['my_input_servant'], inp)
        self.uc.mem_write(inp, struct.pack('<4I', 0x11013001, packed, 0, 0))
        self.call(self.syms['my_input_servant'], inp)
        return list(self.sent_keys)

    def setup_belt(self, kind, cnt, cur, vis=5, is_loop=True,
                   bad_cnt_ptr_trap=0x14A79E70, animated_misaligned=False,
                   subnode_small_items=False):
        belt = HEAP_PAGE + 0x10000
        self.uc.mem_write(belt, b'\x00' * 0x2600)
        if kind == 1:  # ZAKO
            grid_off, pad_off, tgt_off, flg_off = 0x7D0, 0x1464, 0x1468, 0x146C
            # 故意在旧误看字段 0x141c 写入指针陷阱，确认不会被误读为 cnt！
            self.w32(belt + 0x141C, bad_cnt_ptr_trap)
        elif kind == 3:  # DATA
            grid_off, pad_off, tgt_off, flg_off = 0x7D8, 0x1464, 0x1468, 0x146C
            self.w32(belt + 0x1420, bad_cnt_ptr_trap)
        else:  # WHEEL
            grid_off, pad_off, tgt_off, flg_off = 0x7D0, 0x1024, 0x1028, 0x102C
            self.w32s(belt + 0x0FC0, cnt)

        pad = 4 if cnt == 1 else (3 if cnt == 2 else 0)
        lnum = cnt + pad
        grid = belt + grid_off
        self.w32s(grid + 0x31C, vis)
        self.w32s(grid + 0x320, lnum)
        self.w8(grid + 0x1D4, 1 if is_loop else 0)
        self.w32s(grid + 0x340, cur)
        self.w32s(grid + 0x194, cur - (vis // 2))
        self.w32s(belt + pad_off, pad)
        self.w32s(belt + tgt_off, cur)
        self.w8(belt + flg_off, 1)

        # GEN_GridList::sep_arr (grid + 0x38c): 0..cnt-1 = 0, cnt..lnum-1 = 1
        sep_addr = HEAP_PAGE + 0x20000
        self.uc.mem_write(sep_addr, bytes([0] * cnt + [1] * pad))
        self.w32(grid + 0x38C, sep_addr)

        self.belt_state[belt] = {
            'kind': kind, 'cnt': cnt, 'cur': cur,
            'tgt_ptr': belt + tgt_off, 'flg_ptr': belt + flg_off,
        }

        # calcWorldClipArea 返回的是 (x, y, w, h) — 实机数据 (21, 51, 70, 336)!
        self.rects.clear()
        self.grid_items.clear()
        self.rects[grid] = (21.0, 51.0, 70.0, 336.0)

        half = vis // 2
        item_base = HEAP_PAGE + 0x30000
        for row in range(vis):
            line_idx = cur - half + row
            if pad == 0:
                item_idx = line_idx % cnt
            else:
                # real_cnt = 1/2 带 pad 占位
                item_idx = line_idx
                if item_idx < 0 or item_idx >= cnt:
                    continue
            item_ptr = item_base + row * 0x100
            y0 = 51.0 + row * 67.0
            if subnode_small_items:
                # 模拟实机观察到的 34px 高内部图标 (仍以 67px 排布在每槽中央!)
                item_h = 34.0
                y0 = y0 + 16.0
                w_px = 51.0
            else:
                item_h = 60.0
                w_px = 70.0
            if animated_misaligned and item_idx == cur:
                # 模拟滚动画刚开始一瞬间: cur 项仍在顶上 y0=52 或上一格 y0=120 偏位!
                y0 = 52.0
            self.rects[item_ptr] = (21.0, y0, w_px, item_h)
            self.grid_items[(grid, item_idx)] = item_ptr

        return belt


def run_all_tests():
    sim = V65Sim()
    snap_addr = sim.syms['g_belt_snap']

    # 1. 复现实机 view/COMMON_SHOO / COMMON_DEDI (Zako, cnt=5, cur=0, 含垃圾指针陷阱 & 34px 图标)
    belt = sim.setup_belt(kind=1, cnt=5, cur=0, subnode_small_items=True)
    sim.call(sim.syms['my_belt_zako_open'], belt, 0, 2, 1)
    bx0, by0, bx1, by1, cy, sh, scnt = struct.unpack('<7i', sim.uc.mem_read(snap_addr + 20, 28))
    cnt_read = sim.r32s(snap_addr + 8)
    assert cnt_read == 5, f'expected cnt=5, got {cnt_read}'
    assert (bx0, by0, bx1, by1) == (21, 51, 91, 387), f'bad box {(bx0,by0,bx1,by1)}'
    assert 215 <= cy <= 223, f'expected cy ~219, got {cy}'
    assert 64 <= sh <= 70, f'expected slot_h ~67, got {sh}'
    print(f'[PASS 1] Zako snapshot: cnt={cnt_read} box=({bx0},{by0},{bx1},{by1}) cy={cy} sh={sh} scnt={scnt}')

    # 实机中用户点击第 2 个选项的全部真实 y 坐标: 266, 268, 274, 279, 283, 285 -> 全必须严格只发 1 次 DOWN!
    for idx_y in (266, 268, 274, 279, 283, 285):
        sim.setup_belt(kind=1, cnt=5, cur=0, subnode_small_items=True)
        sim.call(sim.syms['my_belt_zako_update'], belt, 0)
        keys = sim.tap(65, idx_y)
        assert keys == [RAW_KEY_DOWN], f'cur=0 tap y={idx_y} got keys={keys}, expected [DOWN]'
    print('[PASS 2] Real tap cluster y=266..285 (2nd item) -> ALL strictly 1 x RAW_KEY_DOWN!')

    # 3. 测试其它行: center(219)->CENTER, -1(152)->1xUP, -2(77/82)->2xUP, +2(340)->2xDOWN, right(260)->RIGHT, bottom_fn(450)->FN
    sim.setup_belt(kind=1, cnt=5, cur=2, subnode_small_items=True)
    sim.call(sim.syms['my_belt_zako_update'], belt, 0)
    assert sim.tap(55, 219) == [RAW_KEY_CENTER]
    assert sim.tap(50, 148) == [RAW_KEY_UP]
    assert sim.tap(67, 77) == [RAW_KEY_UP, RAW_KEY_UP]
    sim.setup_belt(kind=1, cnt=5, cur=2, subnode_small_items=True)
    sim.call(sim.syms['my_belt_zako_update'], belt, 0)
    assert sim.tap(65, 340) == [RAW_KEY_DOWN, RAW_KEY_DOWN]
    assert sim.tap(300, 220) == [RAW_KEY_RIGHT]
    assert sim.tap(540, 450) == [RAW_KEY_FN]
    print('[PASS 3] All 5 vertical slots + right pane + bottom-right FN back passed!')

    # 4. DataSelectBelt (kind=3, 如 view/FOCUSMODE) + 动画未对齐中心瞬态 (曾导致 sel=86!)
    belt = sim.setup_belt(kind=3, cnt=5, cur=0, animated_misaligned=True, subnode_small_items=True)
    sim.call(sim.syms['my_belt_data_scroll'], belt, 0, 0, 1)
    cy_anim = sim.r32s(snap_addr + 36)
    sh_anim = sim.r32s(snap_addr + 40)
    assert 215 <= cy_anim <= 223, f'animated frame poisoned cy to {cy_anim}!'
    assert 64 <= sh_anim <= 70, f'animated frame poisoned sh to {sh_anim}!'
    keys = sim.tap(72, 283)
    assert keys == [RAW_KEY_DOWN], f'FOCUSMODE tap (72,283) after anim scroll got {keys}'
    print(f'[PASS 4] DataSelectBelt animation-lag guard preserved cy={cy_anim} sh={sh_anim}, tap(72,283)->1xDOWN!')

    # 5. real_cnt = 2 带 pad=3 (sep_arr=[0,0,1,1,1])：点下方真第 2 项(+1)通行，点上方空白(-1/-2)及最底空白(+2)不跳转！
    belt = sim.setup_belt(kind=1, cnt=2, cur=0, is_loop=True)
    sim.call(sim.syms['my_belt_zako_update'], belt, 0)
    assert sim.r32s(snap_addr + 8) == 2
    assert sim.tap(60, 152) == []      # 上方空白槽 (-1): 不应跳
    assert sim.tap(60, 82) == []       # 上方空白槽 (-2): 不应跳
    assert sim.tap(60, 350) == []      # 下方空白槽 (+2): 不应跳
    assert sim.tap(60, 274) == [RAW_KEY_DOWN]  # 下方第 2 个真项: 1x DOWN!
    print('[PASS 5] 2-item padded Belt blocks empty separator rows and selects item 1 accurately!')

    # 6. Wheel (kind=2) 验证 real_cnt 与旋转调节
    belt = sim.setup_belt(kind=2, cnt=12, cur=4)
    sim.call(sim.syms['my_belt_wheel_open'], belt, 0, 2, 1)
    assert sim.r32s(snap_addr + 8) == 12
    assert sim.tap(60, 285) == [RAW_KEY_DOWN]
    print('[PASS 6] BeltWheel 12-item direct cnt & tap selection passed!')

    # 7. PAS_MenuPopup (mpop) 修复 +0x630D 偏移并一步瞬移：cur=0 点第 3 项 (slot 2) 仅发 1x DOWN + CENTER
    popup = HEAP_PAGE + 0x50000
    sim.uc.mem_write(popup, b'\x00' * 0x7000)
    sim.w8(popup + 0x630C, 0)  # scroll_top
    sim.w8(popup + 0x630D, 0)  # hlt_pos
    sim.w8(popup + 0x630E, 1)  # is_open
    sim.mpop_state[popup] = {'vis_cnt': 3, 'cur': 0}
    sim.rects.clear()
    sim.rects[popup] = (120.0, 90.0, 360.0, 200.0)
    for s in range(3):
        item_w = popup + 0x1050 + s * 0x370
        sim.w32(item_w, 0x12345678)
        sim.rects[item_w] = (140.0, 100.0 + s * 56.0, 320.0, 48.0)
    sim.call(sim.syms['my_mpop_open'], popup, 0)
    msnap = sim.syms['g_mpop_snap']
    px0, py0, px1, py1 = struct.unpack('<4i', sim.uc.mem_read(msnap + 8, 16))
    assert (px0, py0, px1, py1) == (120, 90, 480, 290), f'mpop bad rect {(px0,py0,px1,py1)}'
    keys = sim.tap(280, 230, fn_sub=True, mpop=True, belt=False)
    assert keys == [RAW_KEY_DOWN, RAW_KEY_CENTER], f'mpop instant tap slot 2 got {keys}'
    assert sim.uc.mem_read(popup + 0x630D, 1)[0] == 2
    print('[PASS 7] PAS_MenuPopup (x,y,w,h)->rect conversion and instant 1-key selection passed!')


if __name__ == '__main__':
    run_all_tests()
    print('ALL 7 ARM UNICORN SIMULATION SUITES PASSED!')
