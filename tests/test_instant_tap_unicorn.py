"""Unicorn ARM 仿真测试：验证 5 大控件家族的“点击一步直达瞬移选中（0 中间帧）”逻辑。

覆盖场景（直接加载真实编译出的 ram_mod_debug.so ARM Thumb 机器码）：
1. 主 MENU 顶部 Tab：当前在 Tab1 第 3 行，点击第 7 栏 -> 仅发 1 次 RAW_KEY_DOWN，直接瞬移至 Tab7 记忆页第 0 行（0 次 UP/LEFT/RIGHT）；
2. 主 MENU 列表条目：当前在第 0 行，点击第 5 行 -> 预设 [tab+0x1dc]=4, [tab+0x1e4]=1，仅发 1 次 RAW_KEY_DOWN + 1 次 RAW_KEY_CENTER；
3. 主 MENU 列表灰行保护：点击灰行导致原厂自动翻页 -> 不误发 RAW_KEY_CENTER，立即发 1 次 RAW_KEY_UP 退回原页；
4. 主 MENU 二级弹窗 (PAS_MenuListPopup)：从第 0 行点第 4 行仅发 1 次 DOWN + CENTER；从第 4 行点第 0 行仅发 1 次 UP + CENTER；
5. Fn 12 宫格 (ViewFnMenu)：从第 0 格点第 10 格 -> 通过 my_fn_pre_step 在熄灭旧格后写入前驱 9，仅发 1 次 RIGHT + CENTER 一步点亮第 10 格；
6. Fn 左侧竖条 (Belt Zako)：触摸触发 my_belt_zako_scroll 时，g_nav_belt_instant=1 自动调用 g_grid_apply_pos + g_grid_set_scroll_pos(grid, tgt_line, 0, 0) 消除过渡动画。
"""
from pathlib import Path
import os
import struct
import sys
from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_CODE, UC_HOOK_INTR
from unicorn.arm_const import (
    UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_R7,
    UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_PC,
    UC_ARM_REG_C1_C0_2, UC_ARM_REG_FPEXC,
)

SO_PATH = str(Path(__file__).resolve().parent.parent / 'build' / 'ram_mod_debug.so')

RAW_TOUCH_EVENT = 0x11013001
RAW_KEY_CENTER = 0x15010060
RAW_KEY_UP = 0x15010070
RAW_KEY_DOWN = 0x15010080
RAW_KEY_RIGHT = 0x15010090
RAW_KEY_LEFT = 0x150100A0
RAW_KEY_MENU = 0x15010110

BASE = 0x40000000
STUB_BASE = 0x50000000
VU2_BASE = 0x60000000
HEAP = 0x70000000
STACK_TOP = 0x80080000
STOP_ADDR = 0x5000F000


class InstantTapSim:
    def __init__(self, so_path=SO_PATH):
        self.uc = Uc(UC_ARCH_ARM, UC_MODE_ARM)
        self.uc.reg_write(UC_ARM_REG_C1_C0_2, 0xF << 20)
        self.uc.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
        self.uc.mem_map(BASE, 0x200000)
        self.uc.mem_map(STUB_BASE, 0x20000)
        self.uc.mem_map(VU2_BASE, 0x600000)
        self.uc.mem_map(HEAP, 0x200000)
        self.uc.mem_map(STACK_TOP - 0x40000, 0x50000)

        self.syms = {}
        self.stub_map = {}
        self._load_elf(so_path)
        self._install_stubs()
        self.uc.hook_add(UC_HOOK_CODE, self._on_code, begin=STUB_BASE, end=STUB_BASE + 0x10000)
        self.uc.hook_add(UC_HOOK_CODE, self._on_vu2_code, begin=VU2_BASE, end=VU2_BASE + 0x600000)
        self.uc.hook_add(UC_HOOK_INTR, self._on_intr)

        self.sent_keys = []
        self.gray_rows = set()
        self.fn_pre_called = 0
        self.grid_apply_calls = []
        self.grid_setpos_calls = []
        self.tab_addr = HEAP + 0x10000
        self.popup_addr = HEAP + 0x40000
        self.fn_view_addr = HEAP + 0x50000
        self.belt_addr = HEAP + 0x60000

    def _load_elf(self, path):
        with open(path, 'rb') as f:
            elf = ELFFile(f)
            for seg in elf.iter_segments():
                if seg['p_type'] == 'PT_LOAD':
                    self.uc.mem_write(BASE + seg['p_vaddr'], seg.data())
            for sec_name in ('.symtab', '.dynsym'):
                sec = elf.get_section_by_name(sec_name)
                if sec:
                    for s in sec.iter_symbols():
                        if s.name and s['st_value']:
                            self.syms[s.name] = BASE + s['st_value']
            rel_dyn = elf.get_section_by_name('.rel.dyn')
            if rel_dyn:
                for r in rel_dyn.iter_relocations():
                    if r['r_info_type'] == 23:  # R_ARM_RELATIVE
                        off = BASE + r['r_offset']
                        val = struct.unpack('<I', self.uc.mem_read(off, 4))[0]
                        self.uc.mem_write(off, struct.pack('<I', BASE + val))
            rel_plt = elf.get_section_by_name('.rel.plt')
            dynsym = elf.get_section_by_name('.dynsym')
            self.plt_got = {}
            if rel_plt and dynsym:
                for r in rel_plt.iter_relocations():
                    sym = dynsym.get_symbol(r['r_info_sym'])
                    self.plt_got[sym.name] = BASE + r['r_offset']

    def _add_stub(self, idx, name):
        addr = STUB_BASE + idx * 16
        # ARM bx lr
        self.uc.mem_write(addr, struct.pack('<I', 0xE12FFF1E))
        self.stub_map[addr] = name
        return addr

    def _install_stubs(self):
        self.w32(self.syms['g_vu2_base'], VU2_BASE)
        # stub functions in VU2_BASE: get_hlt for tab (+0x56d462) and popup (+0x53bdf0)
        for off in (0x56D462, 0x53BDF0):
            # Thumb bx lr
            self.uc.mem_write(VU2_BASE + off, struct.pack('<H', 0x4770))

        stubs = {
            'usleep': 1,
            'fn_callback_convert': 2,
            'orig_input_servant': 3,
            'orig_fn_pre_step': 4,
            'orig_belt_zako_scroll': 5,
            'grid_apply_pos': 6,
            'grid_set_scroll_pos': 7,
            'grid_calc_idx': 8,
            'clock_gettime': 9,
        }
        addrs = {k: self._add_stub(v, k) for k, v in stubs.items()}
        for imp in ('usleep', 'clock_gettime'):
            if imp in self.plt_got:
                self.w32(self.plt_got[imp], addrs[imp])

        self.w32(self.syms['g_fn_callback_convert'], addrs['fn_callback_convert'])
        self.w32(self.syms['g_orig_input_servant'], addrs['orig_input_servant'])
        self.w32(self.syms['g_orig_fn_pre_step'], addrs['orig_fn_pre_step'])
        self.w32(self.syms['g_orig_belt_zako_scroll'], addrs['orig_belt_zako_scroll'])
        self.w32(self.syms['g_grid_apply_pos'], addrs['grid_apply_pos'])
        self.w32(self.syms['g_grid_set_scroll_pos'], addrs['grid_set_scroll_pos'])
        self.w32(self.syms['g_grid_calc_idx'], addrs['grid_calc_idx'])

    def w8(self, a, v): self.uc.mem_write(a, bytes([v & 0xFF]))
    def r8(self, a): return self.uc.mem_read(a, 1)[0]
    def w32(self, a, v): self.uc.mem_write(a, struct.pack('<I', v & 0xFFFFFFFF))
    def w32s(self, a, v): self.uc.mem_write(a, struct.pack('<i', v))
    def r32(self, a): return struct.unpack('<I', self.uc.mem_read(a, 4))[0]
    def r32s(self, a): return struct.unpack('<i', self.uc.mem_read(a, 4))[0]

    def _on_intr(self, uc, intno, ud):
        if intno == 2:  # SVC
            nr = uc.reg_read(UC_ARM_REG_R7)
            if nr == 78:  # gettimeofday
                r0 = uc.reg_read(UC_ARM_REG_R0)
                if r0: uc.mem_write(r0, b'\x00' * 8)
                uc.reg_write(UC_ARM_REG_R0, 0)
                return
            if nr == 263:  # clock_gettime
                r1 = uc.reg_read(UC_ARM_REG_R1)
                if r1: uc.mem_write(r1, b'\x00' * 8)
                uc.reg_write(UC_ARM_REG_R0, 0)
                return
        raise RuntimeError(f'Unhandled intr {intno}')

    def _on_vu2_code(self, uc, addr, size, ud):
        if addr == VU2_BASE + 0x56D462:  # PAS_MenuListTab::getHlt
            tab = uc.reg_read(UC_ARM_REG_R0)
            uc.reg_write(UC_ARM_REG_R0, self.r32(tab + 0x1DC))
        elif addr == VU2_BASE + 0x53BDF0:  # PAS_MenuListPopup::getHltPos
            pop = uc.reg_read(UC_ARM_REG_R0)
            uc.reg_write(UC_ARM_REG_R0, self.r8(pop + 0x630D))

    def _on_code(self, uc, addr, size, ud):
        name = self.stub_map.get(addr)
        if not name:
            return
        r0 = uc.reg_read(UC_ARM_REG_R0)
        r1 = uc.reg_read(UC_ARM_REG_R1)
        r2 = uc.reg_read(UC_ARM_REG_R2)
        r3 = uc.reg_read(UC_ARM_REG_R3)
        ret = 0

        if name == 'fn_callback_convert':
            key = self.r32(r1)
            down = self.r32(r1 + 8)
            if down == 1:
                self.sent_keys.append(key)
                self._simulate_firmware_key(key)
        elif name == 'orig_fn_pre_step':
            self.fn_pre_called += 1
        elif name == 'orig_belt_zako_scroll':
            grid = r0 + 0x7D0
            cur_first = self.r32s(grid + 0x194)
            step = r3 if r3 else 1
            tgt = cur_first + (step if r1 == 1 else -step)
            self.w32s(grid + 0x19C, 3)      # 正在平滑动画中
            self.w32s(grid + 0x358, tgt)    # 目标行
        elif name == 'grid_apply_pos':
            self.grid_apply_calls.append((r0, struct.unpack('<i', struct.pack('<I', r1))[0], r2, r3))
            self.w32s(r0 + 0x194, struct.unpack('<i', struct.pack('<I', r1))[0])
        elif name == 'grid_set_scroll_pos':
            self.grid_setpos_calls.append((r0, struct.unpack('<i', struct.pack('<I', r1))[0], r2, r3))
            if r3 == 0:
                self.w32s(r0 + 0x19C, 0)
        elif name == 'grid_calc_idx':
            raw = struct.unpack('<i', struct.pack('<I', r1))[0]
            lnum = self.r32s(r0 + 0x320)
            ret = (raw % lnum) if lnum > 0 else raw

        uc.reg_write(UC_ARM_REG_R0, ret & 0xFFFFFFFF)

    def _simulate_firmware_key(self, key):
        # 1. 主 MENU 仿真（完全对齐反汇编 0x56e69a + 0x2157b0）
        if self.r32(self.syms['g_nav_menu_active']):
            tab = self.r32(self.syms['g_nav_cur_tab'])
            root = self.r32(tab + 0x181AC)
            if key == RAW_KEY_DOWN:
                use_cached = self.r8(tab + 0x1E4)
                if use_cached:
                    t_sr = self.r32s(tab + 0x1D4)
                    p_sr = self.r32s(tab + 0x1D8)
                    row = self.r32s(tab + 0x1DC)
                    in_bar = self.r8(tab + 0x1BC)
                else:
                    t_sr = self.r32s(root + 0x18)
                    tn = self.r32(self.r32(root + 0x04) + (t_sr - 1) * 4)
                    p_sr = self.r32s(tn + 0x18)
                    pg = self.r32(self.r32(tn + 0x04) + (p_sr - 1) * 4)
                    row = self.r32s(pg + 0x18) - 1
                    in_bar = self.r8(tab + 0x1BC)
                self.w8(tab + 0x1E4, 0)
                if in_bar:
                    nxt_row = 0
                    nxt_bar = 0
                else:
                    nxt_row = row + 1
                    nxt_bar = 0
                # 跳过灰行
                while nxt_row < 6 and nxt_row in self.gray_rows:
                    nxt_row += 1
                if nxt_row >= 6:
                    # 自动翻到下一页第 0 行
                    p_sr += 1
                    nxt_row = 0
                # 同步回 setting_node_s 树与 tab 缓存
                self.w32s(root + 0x18, t_sr)
                tn = self.r32(self.r32(root + 0x04) + (t_sr - 1) * 4)
                self.w32s(tn + 0x18, p_sr)
                pg = self.r32(self.r32(tn + 0x04) + (p_sr - 1) * 4)
                self.w32s(pg + 0x18, nxt_row + 1)
                self.w8(tab + 0x1BC, nxt_bar)
                self.w32s(tab + 0x1D4, t_sr)
                self.w32s(tab + 0x1D8, p_sr)
                self.w32s(tab + 0x1DC, nxt_row)
                self.w32(self.syms['g_menu_tree_gen'], self.r32(self.syms['g_menu_tree_gen']) + 1)
            elif key == RAW_KEY_UP:
                t_sr = self.r32s(root + 0x18)
                tn = self.r32(self.r32(root + 0x04) + (t_sr - 1) * 4)
                p_sr = self.r32s(tn + 0x18)
                if p_sr > 1:
                    self.w32s(tn + 0x18, p_sr - 1)
                    self.w32s(tab + 0x1D8, p_sr - 1)
            return

        # 2. 主 MENU 二级弹窗仿真（完全对齐 0x53bf42）
        if self.r32(self.syms['g_nav_popup_open']):
            pop = self.r32(self.syms['g_nav_cur_popup'])
            hlt = self.r8(pop + 0x630D)
            vis = self.r8(pop + 0x6300)
            if key == RAW_KEY_DOWN and hlt + 1 < vis:
                self.w8(pop + 0x630D, hlt + 1)
            elif key == RAW_KEY_UP and hlt > 0:
                self.w8(pop + 0x630D, hlt - 1)
            return

        # 3. Fn 12 宫格仿真（完全对齐 ViewFnMenu::onKeyRight 0x193ff2）
        if self.r32(self.syms['g_nav_fn_open']):
            view_fn = self.r32(self.syms['g_nav_cur_fn_view'])
            if key == RAW_KEY_RIGHT:
                # 模拟真实固件 ViewFnMenu::onKeyRight -> 0x18c680(my_fn_pre_step) -> +1
                tgt = self.r32s(self.syms['g_nav_fn_target_slot'])
                if 0 <= tgt < 12:
                    self.w32s(self.syms['g_nav_fn_target_slot'], -1)
                    pre = 11 if tgt == 0 else (tgt - 1)
                    self.w32s(view_fn + 0x14C, pre)
                    self.fn_pre_called += 1
                cur = self.r32s(view_fn + 0x14C)
                nxt = 0 if cur == 11 else (cur + 1)
                self.w32s(view_fn + 0x14C, nxt)
            return

    def call(self, fn_addr, *args):
        uc = self.uc
        for i, v in enumerate(args[:4]):
            uc.reg_write([UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3][i], v & 0xFFFFFFFF)
        uc.reg_write(UC_ARM_REG_SP, STACK_TOP - 0x40)
        uc.reg_write(UC_ARM_REG_LR, STOP_ADDR)
        uc.emu_start(fn_addr, STOP_ADDR, timeout=2000000)
        return uc.reg_read(UC_ARM_REG_R0)

    def tap(self, x, y):
        packed = ((x & 0xFFFF) << 16) | (y & 0xFFFF)
        inp = HEAP + 0x100
        self.sent_keys.clear()
        self.uc.mem_write(inp, struct.pack('<4I', RAW_TOUCH_EVENT, packed, 1, 0))
        self.call(self.syms['my_input_servant'], inp)
        self.uc.mem_write(inp, struct.pack('<4I', RAW_TOUCH_EVENT, packed, 0, 0))
        self.call(self.syms['my_input_servant'], inp)
        return list(self.sent_keys)

    def build_menu_tree(self, cur_tab=1, cur_pg=1, cur_row=0, tab7_saved_pg=2):
        # setting_node_s: +0x04 subnodes**, +0x08 sub_cnt, +0x18 selected_sr
        base = HEAP + 0x2000
        root = base
        tab_ptrs = base + 0x100
        self.w32(root + 0x04, tab_ptrs)
        self.w32s(root + 0x08, 7)
        self.w32s(root + 0x18, cur_tab)

        cursor = base + 0x200
        for t in range(1, 8):
            tn = cursor; cursor += 0x40
            pg_ptrs = cursor; cursor += 0x20
            self.w32(tab_ptrs + (t - 1) * 4, tn)
            self.w32(tn + 0x04, pg_ptrs)
            self.w32s(tn + 0x08, 3)
            self.w32s(tn + 0x18, tab7_saved_pg if t == 7 else (cur_pg if t == cur_tab else 1))
            for p in range(1, 4):
                pg = cursor; cursor += 0x40
                self.w32(pg_ptrs + (p - 1) * 4, pg)
                self.w32(pg + 0x04, 0)
                self.w32s(pg + 0x08, 6)
                self.w32s(pg + 0x18, (cur_row + 1) if (t == cur_tab and p == cur_pg) else 1)

        tab = self.tab_addr
        self.uc.mem_write(tab, b'\x00' * 0x19000)
        self.w32(tab + 0x181AC, root)
        self.w8(tab + 0x1BC, 0)
        self.w32s(tab + 0x1D0, 6)
        self.w32s(tab + 0x1D4, cur_tab)
        self.w32s(tab + 0x1D8, cur_pg)
        self.w32s(tab + 0x1DC, cur_row)
        self.w8(tab + 0x1E4, 0)
        self.w32(self.syms['g_nav_cur_tab'], tab)
        self.w32(self.syms['g_nav_menu_active'], 1)
        self.w32(self.syms['g_nav_popup_open'], 0)
        self.w32(self.syms['g_nav_mpop_open'], 0)
        self.w32(self.syms['g_nav_fn_open'], 0)
        self.w32(self.syms['g_nav_fn_subview'], 0)
        self.w32(self.syms['g_nav_belt_open'], 0)
        return root, tab


def run_all():
    sim = InstantTapSim()

    # 测试 1：主 MENU 当前在 Tab1 第 3 行，点顶部第 7 栏 (x=560, y=30) -> 仅发 1 次 DOWN 一步直达 Tab7 第 2 页第 0 行！
    root, tab = sim.build_menu_tree(cur_tab=1, cur_pg=1, cur_row=3, tab7_saved_pg=2)
    keys = sim.tap(560, 30)
    assert keys == [RAW_KEY_DOWN], f'Test 1 expected [DOWN], got {[hex(k) for k in keys]}'
    assert sim.r32s(root + 0x18) == 7, f'Test 1 expected root->selected_sr=7, got {sim.r32s(root + 0x18)}'
    assert sim.r32s(tab + 0x1D8) == 2, f'Test 1 expected tab7 saved page=2, got {sim.r32s(tab + 0x1D8)}'
    assert sim.r32s(tab + 0x1DC) == 0 and sim.r8(tab + 0x1BC) == 0
    print('[PASS 1] 主 MENU Tab1(row 3) -> 点第 7 栏：仅 1 次 DOWN 一步瞬移至 Tab7 记忆页第 0 行！')

    # 测试 2：主 MENU 当前在第 0 行，点第 5 行 (y = 126 + 5*50 + 20 = 396) -> 仅 1 次 DOWN + CENTER！
    root, tab = sim.build_menu_tree(cur_tab=1, cur_pg=1, cur_row=0)
    sim.gray_rows.clear()
    keys = sim.tap(240, 396)
    assert keys == [RAW_KEY_DOWN, RAW_KEY_CENTER], f'Test 2 expected [DOWN, CENTER], got {[hex(k) for k in keys]}'
    assert sim.r32s(tab + 0x1DC) == 5
    print('[PASS 2] 主 MENU 第 0 行 -> 点第 5 行：仅 1 次 DOWN + CENTER（0 中间行过渡）！')

    # 测试 3：主 MENU 当前在第 4 行，点第 0 行 (y = 135) -> 仅 1 次 DOWN + CENTER（利用 in_bar=1, row=-1 瞬移回第 0 行）！
    root, tab = sim.build_menu_tree(cur_tab=1, cur_pg=1, cur_row=4)
    keys = sim.tap(240, 135)
    assert keys == [RAW_KEY_DOWN, RAW_KEY_CENTER], f'Test 3 expected [DOWN, CENTER], got {[hex(k) for k in keys]}'
    assert sim.r32s(tab + 0x1DC) == 0
    print('[PASS 3] 主 MENU 第 4 行 -> 点第 0 行：仅 1 次 DOWN + CENTER 一步直达首行！')

    # 测试 4：主 MENU 灰行翻页保护：第 5 行为灰行，点击第 5 行触发翻页 -> 绝不发 CENTER 并立刻发 UP 退回原页！
    root, tab = sim.build_menu_tree(cur_tab=1, cur_pg=1, cur_row=0)
    sim.gray_rows = {5}
    keys = sim.tap(240, 396)
    assert keys == [RAW_KEY_DOWN, RAW_KEY_UP], f'Test 4 expected [DOWN, UP], got {[hex(k) for k in keys]}'
    assert sim.r32s(tab + 0x1D8) == 1
    sim.gray_rows.clear()
    print('[PASS 4] 主 MENU 灰行保护：点灰行触发翻页时绝不误确认，立即退回原页！')

    # 测试 5：主 MENU 二级弹窗 (PAS_MenuListPopup)：0->4 仅 1 次 DOWN + CENTER；4->0 仅 1 次 UP + CENTER！
    pop = sim.popup_addr
    sim.uc.mem_write(pop, b'\x00' * 0x7000)
    sim.w8(pop + 0x6300, 6)  # vis_rows
    sim.w8(pop + 0x630C, 0)  # scroll_top
    sim.w8(pop + 0x630D, 0)  # cur_hlt = 0
    sim.w32(sim.syms['g_nav_cur_popup'], pop)
    sim.w32(sim.syms['g_nav_menu_active'], 0)
    sim.w32(sim.syms['g_nav_popup_open'], 1)
    keys_down = sim.tap(280, 95 + 4 * 50 + 20)
    assert keys_down == [RAW_KEY_DOWN, RAW_KEY_CENTER], f'Test 5a got {[hex(k) for k in keys_down]}'
    assert sim.r8(pop + 0x630D) == 4
    keys_up = sim.tap(280, 95 + 0 * 50 + 20)
    assert keys_up == [RAW_KEY_UP, RAW_KEY_CENTER], f'Test 5b got {[hex(k) for k in keys_up]}'
    assert sim.r8(pop + 0x630D) == 0
    print('[PASS 5] 二级弹窗 PAS_MenuListPopup：0->4 仅 1 次 DOWN+CENTER，4->0 仅 1 次 UP+CENTER！')

    # 测试 6：Fn 12 宫格 (ViewFnMenu)：先直接运行编译后的 my_fn_pre_step 机器码验证 0->10 与 10->0 前驱改写，再测完整点击流程
    vf = sim.fn_view_addr
    sim.uc.mem_write(vf, b'\x00' * 0x400)
    sim.w32s(vf + 0x14C, 0)
    sim.w32s(sim.syms['g_nav_fn_target_slot'], 10)
    sim.fn_pre_called = 0
    sim.call(sim.syms['my_fn_pre_step'], vf)
    assert sim.fn_pre_called == 1 and sim.r32s(vf + 0x14C) == 9 and sim.r32s(sim.syms['g_nav_fn_target_slot']) == -1
    sim.w32s(vf + 0x14C, 10)
    sim.w32s(sim.syms['g_nav_fn_target_slot'], 0)
    sim.call(sim.syms['my_fn_pre_step'], vf)
    assert sim.fn_pre_called == 2 and sim.r32s(vf + 0x14C) == 11 and sim.r32s(sim.syms['g_nav_fn_target_slot']) == -1

    sim.w32s(vf + 0x14C, 0)  # cur_slot = 0
    sim.w32s(vf + 0x360, 1)  # grid mode
    sim.w32(sim.syms['g_nav_cur_fn_view'], vf)
    sim.w32(sim.syms['g_nav_popup_open'], 0)
    sim.w32(sim.syms['g_nav_fn_open'], 1)
    sim.fn_pre_called = 0
    keys_fn = sim.tap(440, 385)
    assert keys_fn == [RAW_KEY_RIGHT, RAW_KEY_CENTER], f'Test 6 got {[hex(k) for k in keys_fn]}'
    assert sim.fn_pre_called == 1 and sim.r32s(vf + 0x14C) == 10
    # 再测从第 10 格点第 0 格（跨尾绕回 pre=11 -> +1=0）
    keys_fn0 = sim.tap(45, 310)
    assert keys_fn0 == [RAW_KEY_RIGHT, RAW_KEY_CENTER], f'Test 6b got {[hex(k) for k in keys_fn0]}'
    assert sim.r32s(vf + 0x14C) == 0
    print('[PASS 6] Fn 12 宫格 ViewFnMenu：my_fn_pre_step 机器码与 0->10 / 10->0 均仅 1 次 RIGHT+CENTER 一步点亮！')

    # 测试 7：Fn 左侧竖条 Belt 触摸触发滚动即时消除动画
    belt = sim.belt_addr
    sim.uc.mem_write(belt, b'\x00' * 0x2000)
    grid = belt + 0x7D0
    sim.w32s(grid + 0x194, 2)
    sim.w32s(grid + 0x31C, 5)
    sim.w32s(grid + 0x320, 8)
    sim.w32(sim.syms['g_nav_belt_instant'], 1)
    sim.grid_apply_calls.clear()
    sim.grid_setpos_calls.clear()
    sim.call(sim.syms['my_belt_zako_scroll'], belt, 1, 0, 1)
    assert len(sim.grid_apply_calls) == 1 and sim.grid_apply_calls[0] == (grid, 3, 0, 1), sim.grid_apply_calls
    assert len(sim.grid_setpos_calls) == 1 and sim.grid_setpos_calls[0] == (grid, 3, 0, 0), sim.grid_setpos_calls
    assert sim.r32s(grid + 0x19C) == 0
    # 物理按键触发（g_nav_belt_instant=0）时保持原厂平滑滚动动画，不干涉
    sim.w32(sim.syms['g_nav_belt_instant'], 0)
    sim.grid_apply_calls.clear()
    sim.grid_setpos_calls.clear()
    sim.call(sim.syms['my_belt_zako_scroll'], belt, 1, 0, 1)
    assert len(sim.grid_apply_calls) == 0 and len(sim.grid_setpos_calls) == 0
    assert sim.r32s(grid + 0x19C) == 3
    print('[PASS 7] Fn 左侧竖条 Belt：触摸即时消除过渡动画瞬移到位，物理按键原厂动画保持无损！')
    print('ALL 7 INSTANT-TAP UNICORN TESTS PASSED!')


if __name__ == '__main__':
    run_all()
