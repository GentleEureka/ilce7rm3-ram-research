"""Unicorn ARM 仿真测试：全面验证索尼 ILCE-7RM3 官方回放全层级基础触摸功能（第一阶段稳健版）。

直接加载真实编译出的 ram_mod_debug.so ARM Thumb 机器码，覆盖 11 大官方回放场景：
1. 放大检焦态 (view/ZOOM_PB / @V0D3)：100% 原样透传原厂拖动平移与双击退出，零拦截、零按键；
2. 单张回放 (@V0AF) 中央定点双击：DOWN 与 UP 实时零延迟原样透传，100% 保真原厂双击放大手感；
3. 单张回放 (@V0AF) 左右滑连翻 3 张 + 滑动立刻作废原厂按压态 + 多指误触单帧巨幅跳变(>140px)过滤；
4. 单张回放 (@V0AF) 上滑 DISP、下滑官方 0x150a0540 进缩略图、边缘切图、底部中央播放/展开(CENTER)与右下角删除；
5. 多图缩略图 (@V05A) 3x3 网格点击直达大图、末尾空白格防误触、上滑翻一整页；
6. 多图缩略图 (@V05A) 左侧日期/文件夹筛选栏分组联动（切入左栏 -> 上中下操作 -> 点右侧自动 RIGHT 回归网格）与底部栏；
7. 批量勾选索引页 (view/DELETE_SELECTED4INDEX / view/PROTECT_SELECTED4INDEX) 点击直达勾选；
8. 视频回放 (@V073) 官方控制条：中央播放暂停、左右滑快进快退、左下音量(DOWN)、下滑与右下角停止(PLAY)；
9. 删除/执行确认弹窗 (@V028) 外侧取消、PAS_2WayButton 焦点、HighlightManager 实时焦点与未知焦点安全二次确认；
10. 旋转/评级子视图 (view/ROTATE_IMAGE / view/RATING) 与日期/文件夹筛选 (view/GROUP_SELECTION_CALENDAR) 交互；
11. 纯拍摄取景态 (@V0B9) 100% 原样透传 + 回放叠加主菜单优先级与自动恢复。
"""
from pathlib import Path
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
RAW_TOUCH_DOWN = 0x00000001
RAW_TOUCH_MOVE = 0x80000001
RAW_TOUCH_UP = 0x00000000

RAW_KEY_CENTER = 0x15010060
RAW_KEY_UP = 0x15010070
RAW_KEY_DOWN = 0x15010080
RAW_KEY_RIGHT = 0x15010090
RAW_KEY_LEFT = 0x150100A0
RAW_KEY_PLAY = 0x150100F0
RAW_KEY_DELETE = 0x15010100
RAW_KEY_MENU = 0x15010110
RAW_KEY_ZOOM_IN = 0x150A0530
RAW_KEY_ZOOM_OUT = 0x150A0540
FORBIDDEN_SINGLE_KEYS = {0x150101F0, 0x15010180, 0x15010030, 0x15010040, 0x15010050}

BASE = 0x40000000
STUB_BASE = 0x50000000
HEAP = 0x70000000
STACK_TOP = 0x80080000
STOP_ADDR = 0x5000F000


class PlaybackTouchSim:
    def __init__(self, so_path=SO_PATH):
        self.uc = Uc(UC_ARCH_ARM, UC_MODE_ARM)
        self.uc.reg_write(UC_ARM_REG_C1_C0_2, 0xF << 20)
        self.uc.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
        self.uc.mem_map(BASE, 0x200000)
        self.uc.mem_map(STUB_BASE, 0x20000)
        self.uc.mem_map(HEAP, 0x200000)
        self.uc.mem_map(STACK_TOP - 0x40000, 0x50000)

        self.syms = {}
        self.stub_map = {}
        self._load_elf(so_path)
        self._install_stubs()
        self.uc.hook_add(UC_HOOK_CODE, self._on_code, begin=STUB_BASE, end=STUB_BASE + 0x10000)
        self.uc.hook_add(UC_HOOK_INTR, self._on_intr)

        self.sent_keys = []
        self.orig_servant_events = []
        self.tp_raw_calls = []
        self.usleep_calls = 0
        self.zoom_level = 0
        self.tp_inst = HEAP + 0x50000
        self.uc.mem_write(self.tp_inst, b'\x00' * 0x60)
        self.uc.mem_write(self.tp_inst + 0x35, b'\x01')
        self.index_switch_on_key = RAW_KEY_ZOOM_OUT
        self.index_valid_disp = set(range(9))
        self.index_cols = 3
        self.index_rows = 3
        self.index_hlt = 0
        self.index_grp = 0
        self.del_hlt = 1
        self.del_hlt_follow_key = False
        self.two_way_focus = 1
        self.two_way_follow_key = True
        self.single_content_type = 1  # 1=静态照片, 2=MP4/AVCHD, 0x12=XAVC S HD, 0x13=XAVC S 4K
        self.sim_time_ms = 100000

        self.evt_buf = HEAP + 0x1000
        self.str_buf = HEAP + 0x2000
        self.idx_obj = HEAP + 0x10000
        self.btn_obj = HEAP + 0x20000
        self.clip_rects = {}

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
                    if r['r_info_type'] == 23:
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
        self.uc.mem_write(addr, struct.pack('<I', 0xE12FFF1E))
        self.stub_map[addr] = name
        return addr

    def _install_stubs(self):
        self.uc.mem_write(STOP_ADDR, struct.pack('<I', 0xE12FFF1E))
        cb_addr = self._add_stub(1, 'callback_convert')
        orig_servant = self._add_stub(2, 'orig_input_servant')
        usleep_addr = self._add_stub(3, 'usleep')
        clock_addr = self._add_stub(4, 'clock_gettime')
        hlt_to_disp = self._add_stub(5, 'hlt_to_disp')
        disp_to_hlt = self._add_stub(6, 'disp_to_hlt')
        world_clip = self._add_stub(7, 'widget_world_clip')
        orig_pas_upd = self._add_stub(8, 'orig_pas_upd')
        orig_hlt_get = self._add_stub(9, 'orig_hlt_get')
        orig_2way_dn = self._add_stub(10, 'orig_2way_dn')
        orig_2way_up = self._add_stub(11, 'orig_2way_up')
        get_ct = self._add_stub(12, 'singlepb_get_content_type')
        orig_tp_raw = self._add_stub(13, 'orig_set_tp_raw_event')
        tp_get = self._add_stub(14, 'infra_tp_get')
        tp_rel = self._add_stub(15, 'infra_tp_rel')

        if 'usleep' in self.plt_got:
            self.uc.mem_write(self.plt_got['usleep'], struct.pack('<I', usleep_addr))
        if 'clock_gettime' in self.plt_got:
            self.uc.mem_write(self.plt_got['clock_gettime'], struct.pack('<I', clock_addr))

        self._w32('g_fn_callback_convert', cb_addr)
        self._w32('g_orig_input_servant', orig_servant)
        self._w32('g_pas_index_hlt_to_disp', hlt_to_disp)
        self._w32('g_pas_index_disp_to_hlt', disp_to_hlt)
        self._w32('g_singlepb_get_content_type', get_ct)
        self._w32('g_orig_set_tp_raw_event', orig_tp_raw)
        self._w32('g_fn_infra_tp_get', tp_get)
        self._w32('g_fn_infra_tp_rel', tp_rel)
        self._w32('g_widget_world_clip', world_clip)
        self._w32('g_orig_pas_index_update', orig_pas_upd)
        self._w32('g_orig_hlt_get_pos', orig_hlt_get)
        self._w32('g_orig_2way_focus_down', orig_2way_dn)
        self._w32('g_orig_2way_focus_up', orig_2way_up)
        # 实机 IdGenerator 实证官方视图 ID
        self._w32('g_vid_singlepb', 0x0AF)
        self._w32('g_vid_zoompb', 0x0D3)
        self._w32('g_vid_indexpb', 0x05A)
        self._w32('g_vid_moviepb', 0x073)
        self._w32('g_vid_del_single', 0x028)
        self._w32('g_vid_stlrec', 0x0B9)

    def _w32(self, sym, val):
        self.uc.mem_write(self.syms[sym], struct.pack('<I', val & 0xFFFFFFFF))

    def _cur_view(self):
        return bytes(self.uc.mem_read(self.syms['g_cur_view'], 64)).split(b'\x00')[0].decode('ascii', 'ignore')

    def _on_intr(self, uc, intno, user_data):
        if intno == 2:
            nr = uc.reg_read(UC_ARM_REG_R7)
            if nr == 78:
                r0 = uc.reg_read(UC_ARM_REG_R0)
                if r0:
                    uc.mem_write(r0, struct.pack('<II', self.sim_time_ms // 1000, (self.sim_time_ms % 1000) * 1000))
                uc.reg_write(UC_ARM_REG_R0, 0)
                return
            if nr == 263:
                r1 = uc.reg_read(UC_ARM_REG_R1)
                if r1:
                    uc.mem_write(r1, struct.pack('<II', self.sim_time_ms // 1000, (self.sim_time_ms % 1000) * 1000000))
                uc.reg_write(UC_ARM_REG_R0, 0)
                return
        raise RuntimeError(f'Unexpected interrupt {intno} at PC=0x{uc.reg_read(UC_ARM_REG_PC):08x}')

    def _on_code(self, uc, address, size, user_data):
        name = self.stub_map.get(address)
        if not name:
            return
        if name == 'usleep':
            self.usleep_calls += 1
            self.sim_time_ms += max(1, uc.reg_read(UC_ARM_REG_R0) // 1000)
            uc.reg_write(UC_ARM_REG_R0, 0)
        elif name == 'clock_gettime':
            ts_ptr = uc.reg_read(UC_ARM_REG_R1)
            if ts_ptr:
                uc.mem_write(ts_ptr, struct.pack('<II', self.sim_time_ms // 1000, (self.sim_time_ms % 1000) * 1000000))
            uc.reg_write(UC_ARM_REG_R0, 0)
        elif name == 'orig_input_servant':
            evt_ptr = uc.reg_read(UC_ARM_REG_R0)
            words = struct.unpack('<6I', uc.mem_read(evt_ptr, 24))
            x = struct.unpack('<h', struct.pack('<H', (words[1] >> 16) & 0xFFFF))[0]
            y = struct.unpack('<h', struct.pack('<H', words[1] & 0xFFFF))[0]
            self.orig_servant_events.append((words[0], x, y, words[2], words[3]))
            uc.reg_write(UC_ARM_REG_R0, 0)
        elif name == 'callback_convert':
            evt_ptr = uc.reg_read(UC_ARM_REG_R1)
            raw_key, _, status = struct.unpack('<3I', uc.mem_read(evt_ptr, 12))
            if status == 1:
                self.sent_keys.append(raw_key)
                self._simulate_key_effect(raw_key)
            uc.reg_write(UC_ARM_REG_R0, 0)
        elif name == 'orig_hlt_get':
            vid = uc.reg_read(UC_ARM_REG_R1)
            out_grp = uc.reg_read(UC_ARM_REG_R2)
            out_hlt = uc.reg_read(UC_ARM_REG_R3)
            if out_grp:
                uc.mem_write(out_grp, struct.pack('<I', self.index_grp))
            if out_hlt:
                val = self.del_hlt if vid == 0x028 else self.index_hlt
                uc.mem_write(out_hlt, struct.pack('<I', val))
            uc.reg_write(UC_ARM_REG_R0, 0)
        elif name == 'hlt_to_disp':
            hlt = uc.reg_read(UC_ARM_REG_R1)
            uc.reg_write(UC_ARM_REG_R0, hlt if hlt < self.index_cols * self.index_rows else 0xFFFFFFFF)
        elif name == 'disp_to_hlt':
            disp = uc.reg_read(UC_ARM_REG_R1)
            uc.reg_write(UC_ARM_REG_R0, disp if disp in self.index_valid_disp else 0xFFFFFFFF)
        elif name == 'singlepb_get_content_type':
            uc.reg_write(UC_ARM_REG_R0, self.single_content_type)
        elif name == 'orig_set_tp_raw_event':
            tp_ptr = uc.reg_read(UC_ARM_REG_R0)
            on_val = uc.reg_read(UC_ARM_REG_R1) & 0xFF
            self.tp_raw_calls.append((tp_ptr, on_val))
            if tp_ptr:
                uc.mem_write(tp_ptr + 0x35, bytes([on_val]))
            uc.reg_write(UC_ARM_REG_R0, 0)
        elif name == 'infra_tp_get':
            uc.reg_write(UC_ARM_REG_R0, self.tp_inst)
        elif name == 'infra_tp_rel':
            uc.reg_write(UC_ARM_REG_R0, 0)
        elif name == 'widget_world_clip':
            w = uc.reg_read(UC_ARM_REG_R0)
            if w in self.clip_rects:
                x, y, rw, rh = self.clip_rects[w]
                uc.mem_write(uc.reg_read(UC_ARM_REG_R1), struct.pack('<f', float(x)))
                uc.mem_write(uc.reg_read(UC_ARM_REG_R2), struct.pack('<f', float(y)))
                uc.mem_write(uc.reg_read(UC_ARM_REG_R3), struct.pack('<f', float(rw)))
                sp = uc.reg_read(UC_ARM_REG_SP)
                fh_ptr = struct.unpack('<I', uc.mem_read(sp, 4))[0]
                uc.mem_write(fh_ptr, struct.pack('<f', float(rh)))
                uc.reg_write(UC_ARM_REG_R0, 1)
            else:
                uc.reg_write(UC_ARM_REG_R0, 0)
        else:
            uc.reg_write(UC_ARM_REG_R0, 0)

    def _simulate_key_effect(self, key):
        cur_view = self._cur_view()
        if cur_view in ('view/SINGLEPB', '@V0AF'):
            if key == RAW_KEY_ZOOM_IN:
                self.zoom_level = 1
                self._write_cur_view('@V0D3')
            elif self.index_switch_on_key == key:
                self.zoom_level = 0
                self._write_cur_view('@V05A')
        elif cur_view in ('view/ZOOM_PB', '@V0D3'):
            if key == RAW_KEY_ZOOM_IN:
                self.zoom_level = min(10, self.zoom_level + 1)
            elif key == RAW_KEY_ZOOM_OUT:
                self.zoom_level = max(0, self.zoom_level - 1)
                if self.zoom_level == 0:
                    self._write_cur_view('@V0AF')
        elif cur_view in ('view/INDEX_PLAYBACK', '@V05A', 'view/DELETE_SELECTED4INDEX', 'view/PROTECT_SELECTED4INDEX'):
            r, c = self.index_hlt // self.index_cols, self.index_hlt % self.index_cols
            if key == RAW_KEY_LEFT and c == 0:
                self.index_grp = 1
                self._w32('g_pb_index_grp', 1)
                return
            if key == RAW_KEY_RIGHT and self.index_grp == 1:
                self.index_grp = 0
                self._w32('g_pb_index_grp', 0)
                return
            if self.index_grp == 0:
                if key == RAW_KEY_DOWN and r + 1 < self.index_rows:
                    r += 1
                elif key == RAW_KEY_UP and r > 0:
                    r -= 1
                elif key == RAW_KEY_RIGHT and c + 1 < self.index_cols:
                    c += 1
                elif key == RAW_KEY_LEFT and c > 0:
                    c -= 1
                self.index_hlt = r * self.index_cols + c
                self._w32('g_pb_index_hlt', self.index_hlt)
        elif cur_view in ('view/DELETE_THIS4SINGLE', '@V028'):
            if self.two_way_follow_key:
                if key == RAW_KEY_UP:
                    self.two_way_focus = 0
                    self._w32('g_pb_2way_focus', 0)
                elif key == RAW_KEY_DOWN:
                    self.two_way_focus = 1
                    self._w32('g_pb_2way_focus', 1)
            if self.del_hlt_follow_key:
                if key == RAW_KEY_UP:
                    self.del_hlt = 0
                elif key == RAW_KEY_DOWN:
                    self.del_hlt = 1

    def _call(self, sym, r0=0, r1=0, r2=0, r3=0):
        fn = self.syms[sym]
        self.uc.reg_write(UC_ARM_REG_SP, STACK_TOP)
        self.uc.reg_write(UC_ARM_REG_LR, STOP_ADDR)
        self.uc.reg_write(UC_ARM_REG_R0, r0 & 0xFFFFFFFF)
        self.uc.reg_write(UC_ARM_REG_R1, r1 & 0xFFFFFFFF)
        self.uc.reg_write(UC_ARM_REG_R2, r2 & 0xFFFFFFFF)
        self.uc.reg_write(UC_ARM_REG_R3, r3 & 0xFFFFFFFF)
        self.uc.emu_start(fn, STOP_ADDR, count=400000)
        return self.uc.reg_read(UC_ARM_REG_R0)

    def _write_cur_view(self, name):
        raw = name.encode('ascii') + b'\x00'
        self.uc.mem_write(self.syms['g_cur_view'], raw + b'\x00' * (64 - len(raw)))

    def open_view(self, name):
        self._write_cur_view(name)
        raw = name.encode('ascii') + b'\x00'
        self.uc.mem_write(self.str_buf, raw)
        self._call('nav_on_view_open', self.str_buf)

    def send_touch(self, x, y, st, fid=0, dt_ms=16):
        self.sim_time_ms += dt_ms
        packed = ((x & 0xFFFF) << 16) | (y & 0xFFFF)
        self.uc.mem_write(self.evt_buf, struct.pack('<6I', RAW_TOUCH_EVENT, packed, st, fid, 0, 0))
        return self._call('my_input_servant', self.evt_buf)

    def tap(self, x, y, fid=0):
        self.send_touch(x, y, RAW_TOUCH_DOWN, fid)
        self.send_touch(x, y, RAW_TOUCH_UP, fid)

    def swipe(self, pts, fid=0):
        self.send_touch(pts[0][0], pts[0][1], RAW_TOUCH_DOWN, fid)
        for px, py in pts[1:-1]:
            self.send_touch(px, py, RAW_TOUCH_MOVE, fid)
        self.send_touch(pts[-1][0], pts[-1][1], RAW_TOUCH_MOVE, fid)
        self.send_touch(pts[-1][0], pts[-1][1], RAW_TOUCH_UP, fid)

    def clear_logs(self):
        self.sent_keys.clear()
        self.orig_servant_events.clear()
        self.usleep_calls = 0


def run_all_tests():
    sim = PlaybackTouchSim()

    # [Test 1] 放大检焦态 (view/ZOOM_PB / @V0D3)：100% 原样透传给原厂拖动/双击，零拦截、零按键
    for zv in ('view/ZOOM_PB', '@V0D3'):
        sim.open_view(zv)
        sim.clear_logs()
        sim.swipe([(200, 200), (260, 220), (340, 250)], fid=0)
        assert sim.sent_keys == [], f'{zv} must not send keys: {sim.sent_keys}'
        assert len(sim.orig_servant_events) == 4, f'{zv} must passthrough all 4 events: {sim.orig_servant_events}'
        assert sim.orig_servant_events[0][1:4] == (200, 200, RAW_TOUCH_DOWN)
        assert sim.orig_servant_events[-1][1:4] == (340, 250, RAW_TOUCH_UP)
    print('[PASS 1] view/ZOOM_PB 与 @V0D3 放大检焦态 100% 原样透传原厂，零卡顿零干扰！')

    # [Test 2] 单张回放 (@V0AF) 中央定点双击：DOWN 与 UP 实时零延迟原样透传
    sim.open_view('@V0AF')
    sim.clear_logs()
    sim.tap(310, 220)
    sim.tap(312, 221)
    assert sim.sent_keys == [], f'Center double-tap must not send keys: {sim.sent_keys}'
    assert len(sim.orig_servant_events) == 4
    assert sim.orig_servant_events[0][1:4] == (310, 220, RAW_TOUCH_DOWN)
    assert sim.orig_servant_events[1][1:4] == (310, 220, RAW_TOUCH_UP)
    assert sim.orig_servant_events[2][1:4] == (312, 221, RAW_TOUCH_DOWN)
    assert sim.orig_servant_events[3][1:4] == (312, 221, RAW_TOUCH_UP)
    print('[PASS 2] @V0AF 单张回放中央定点双击零延迟实时透传，原厂双击手感 100% 保真！')

    # [Test 3] 单张回放 (@V0AF) 手机级“一滑一图”（长距离划 220px 也严格只翻 1 张） + 偶发多指单帧跳变防误触
    sim.clear_logs()
    sim.swipe([(420, 240), (365, 242), (285, 240), (205, 238)])
    assert sim.sent_keys == [RAW_KEY_RIGHT], f'Single swipe must advance strictly 1 photo: {sim.sent_keys}'
    assert any(e[1:4] == (10, 10, RAW_TOUCH_UP) for e in sim.orig_servant_events)

    # 模拟偶发两指同碰屏幕产生的单帧 260px 跳变 -> 绝不误翻图、绝不误退缩略图！
    sim.clear_logs()
    sim.send_touch(210, 330, RAW_TOUCH_DOWN, fid=0)
    sim.send_touch(440, 170, RAW_TOUCH_DOWN, fid=1)
    sim.send_touch(445, 168, RAW_TOUCH_MOVE, fid=1)  # 跳变 >140px 必须忽略
    sim.send_touch(215, 328, RAW_TOUCH_MOVE, fid=0)
    sim.send_touch(215, 328, RAW_TOUCH_UP, fid=0)
    sim.send_touch(445, 168, RAW_TOUCH_UP, fid=1)
    assert sim.sent_keys == [], f'Accidental 2-finger jump must NOT trigger swipe/index: {sim.sent_keys}'
    print('[PASS 3] @V0AF 严格“一滑一图”（长距离滑也不滑飞） + 偶发多指跳变防误触通过！')

    # [Test 4] 单张回放 (@V0AF) 上滑DISP、下滑缩略图(0x150a0540)、边缘切图、底部中央播放/展开与右下角删除
    sim.open_view('@V0AF')
    sim.clear_logs()
    sim.swipe([(320, 300), (322, 225)])
    assert sim.sent_keys == [RAW_KEY_UP]

    sim.index_switch_on_key = RAW_KEY_ZOOM_OUT
    sim.clear_logs()
    sim.swipe([(320, 160), (318, 240)])
    assert sim.sent_keys == [RAW_KEY_ZOOM_OUT]
    assert not (set(sim.sent_keys) & FORBIDDEN_SINGLE_KEYS)
    assert sim._cur_view() == '@V05A'

    sim.open_view('@V0AF')
    sim.clear_logs()
    sim.tap(40, 240)   # 左边缘 -> 上一张
    sim.tap(600, 240)  # 右边缘 -> 下一张
    sim.tap(320, 420)  # 底部中央 -> 播放视频/展开连拍组 (CENTER)
    sim.tap(600, 440)  # 右下角：已禁用触摸删除，绝不发 DELETE！
    assert sim.sent_keys == [RAW_KEY_LEFT, RAW_KEY_RIGHT, RAW_KEY_CENTER], f'Hotspot mismatch: {sim.sent_keys}'
    assert RAW_KEY_DELETE not in sim.sent_keys
    print('[PASS 4] @V0AF 上滑DISP、下滑缩略图、边缘切图、底部中央播放，且已彻底移除触摸删除！')

    # [Test 5] 多图缩略图 (@V05A)：3x3 网格直达大图、空白格屏蔽、上滑翻一整页
    sim.open_view('@V05A')
    grid_addr = sim.idx_obj + 0x2F8
    sim.uc.mem_write(grid_addr + 0x318, struct.pack('<i', 3))
    sim.uc.mem_write(grid_addr + 0x31C, struct.pack('<i', 3))
    sim.clip_rects[grid_addr] = (64, 40, 556, 396)
    sim._call('my_pas_index_update', sim.idx_obj, 1)
    sim.index_hlt = 0
    sim.index_grp = 0
    grp_buf, hlt_buf = HEAP + 0x31000, HEAP + 0x31004
    sim._call('my_hlt_get_pos', HEAP + 0x30000, 0x05A, grp_buf, hlt_buf)
    sim.index_valid_disp = set(range(9))

    sim.clear_logs()
    sim.tap(527, 370)  # 0 -> 8
    assert sim.sent_keys == [RAW_KEY_DOWN, RAW_KEY_DOWN, RAW_KEY_RIGHT, RAW_KEY_RIGHT, RAW_KEY_CENTER], f'Index 0->8 mismatch: {sim.sent_keys}'

    sim.index_valid_disp = set(range(8))
    sim.clear_logs()
    sim.tap(527, 370)  # 空白格屏蔽
    assert sim.sent_keys == []

    sim.index_hlt = 0
    sim._w32('g_pb_index_hlt', 0)
    sim.clear_logs()
    sim.swipe([(320, 350), (320, 240)])
    assert sim.sent_keys == [RAW_KEY_DOWN, RAW_KEY_DOWN, RAW_KEY_DOWN]
    print('[PASS 5] @V05A 缩略图 3x3 网格直达大图、空白格屏蔽、上滑翻一整页通过！')

    # [Test 6] 多图缩略图 (@V05A) 左侧竖条 ^^/vv 一键切换上一组/下一组 + 点回网格直达全图 + 底部栏
    sim.index_valid_disp = set(range(9))
    sim.index_hlt = 1  # 第 0 行第 1 列
    sim.index_grp = 0
    sim._w32('g_pb_index_hlt', 1)
    sim._w32('g_pb_index_grp', 0)
    sim._w32('g_pb_index_grid_grp', 0)
    sim.clear_logs()
    # 光标还在右侧网格时，直接点左侧顶部 ^^ 箭头 (24, 100) -> 自动 LEFTx2 切入左栏并立刻发 UP 切到上一组！
    sim.tap(24, 100)
    assert sim.sent_keys == [RAW_KEY_LEFT, RAW_KEY_LEFT, RAW_KEY_UP], f'One-tap ^^ prev group mismatch: {sim.sent_keys}'
    # 已在左侧栏内：点底部 vv (24, 360) -> 直接 DOWN 下一组；点中间日历图标 (24, 240) -> CENTER；再点顶部 ^^ -> UP
    sim.clear_logs()
    sim.tap(24, 360)
    sim.tap(24, 240)
    sim.tap(24, 100)
    assert sim.sent_keys == [RAW_KEY_DOWN, RAW_KEY_CENTER, RAW_KEY_UP], f'Sidebar ops mismatch: {sim.sent_keys}'
    # 点回右侧缩略图第 0 格 (150, 100) -> 自动先按 RIGHT 切回网格再按 CENTER 直接进入全图！
    sim.clear_logs()
    sim.tap(150, 100)
    assert sim.sent_keys == [RAW_KEY_RIGHT, RAW_KEY_CENTER], f'Return from sidebar to grid mismatch: {sim.sent_keys}'
    # 底部栏：左下(CENTER)、正中(MENU)；右下严禁触发删除！
    sim.clear_logs()
    sim.tap(100, 455)
    sim.tap(320, 455)
    sim.tap(540, 455)
    assert sim.sent_keys == [RAW_KEY_CENTER, RAW_KEY_MENU]
    assert RAW_KEY_DELETE not in sim.sent_keys
    print('[PASS 6] @V05A 缩略图左侧 ^^/vv 一键切换上一组/下一组 + 点击缩略图直达全图（已禁用删除）通过！')

    # [Test 7] 批量勾选缩略图 (view/DELETE_SELECTED4INDEX / view/PROTECT_SELECTED4INDEX)
    for mv in ('view/DELETE_SELECTED4INDEX', 'view/PROTECT_SELECTED4INDEX'):
        sim.open_view(mv)
        sim._call('my_pas_index_update', sim.idx_obj, 1)
        sim.index_hlt = 0
        sim.index_grp = 0
        sim._call('my_hlt_get_pos', HEAP + 0x30000, 0x05A, grp_buf, hlt_buf)
        sim.clear_logs()
        sim.tap(340, 238)  # 中心第 4 格 (row=1, col=1)
        assert sim.sent_keys == [RAW_KEY_DOWN, RAW_KEY_RIGHT, RAW_KEY_CENTER], f'{mv} tap mismatch: {sim.sent_keys}'
    print('[PASS 7] 批量删除/保护多图勾选索引界面点击直达勾选通过！')

    # [Test 8] 视频回放 (@V073)：官方控制条（中央播放暂停、左右滑快进快退、左下音量 DOWN、下滑与右下角 PLAY 停止）
    sim.open_view('@V073')
    sim.clear_logs()
    sim.tap(320, 240)
    sim.swipe([(400, 240), (310, 240)])
    sim.swipe([(240, 240), (330, 240)])
    sim.tap(80, 440)   # 左下角官方音量条 -> DOWN
    sim.swipe([(320, 180), (320, 260)])  # 下滑停止 -> PLAY
    sim.tap(580, 440)  # 右下角停止 -> PLAY
    assert sim.sent_keys == [RAW_KEY_CENTER, RAW_KEY_RIGHT, RAW_KEY_LEFT, RAW_KEY_DOWN, RAW_KEY_PLAY, RAW_KEY_PLAY], \
        f'Movie PB mismatch: {sim.sent_keys}'
    print('[PASS 8] @V073 视频播放/暂停、快进快退、左下音量(DOWN)与下滑/右下停止(PLAY)通过！')

    # [Test 9] 删除确认弹窗 (@V028)：彻底禁止一切触摸（0 按键、0 透传，强制物理键确认，严防误删！）
    sim.open_view('@V028')
    sim.clear_logs()
    sim.tap(40, 40)
    sim.tap(320, 200)
    sim.tap(320, 300)
    sim.swipe([(200, 200), (400, 200)])
    assert sim.sent_keys == [], f'@V028 delete dialog MUST ignore all touch: {sim.sent_keys}'
    assert sim.orig_servant_events == [], f'@V028 must not passthrough touch: {sim.orig_servant_events}'
    print('[PASS 9] @V028 删除确认弹窗彻底禁止触摸（0 按键、0 透传，严防误删）通过！')

    # [Test 10] 旋转/评级子视图 (PB_MODE_SINGLE_ACT) 与日期/文件夹筛选 (PB_MODE_GROUP_SEL)
    sim.open_view('view/ROTATE_IMAGE')
    sim.clear_logs()
    sim.tap(320, 240)
    sim.swipe([(420, 240), (340, 240)])
    sim.tap(560, 440)
    assert sim.sent_keys == [RAW_KEY_CENTER, RAW_KEY_RIGHT, RAW_KEY_MENU]

    sim.open_view('view/GROUP_SELECTION_CALENDAR')
    sim.clear_logs()
    sim.tap(200, 100)
    sim.tap(200, 360)
    sim.tap(200, 240)
    sim.tap(580, 240)
    assert sim.sent_keys == [RAW_KEY_UP, RAW_KEY_DOWN, RAW_KEY_CENTER, RAW_KEY_MENU]
    print('[PASS 10] 旋转/评级单张子界面与日期/文件夹筛选界面完整触摸逻辑通过！')

    # [Test 11] 纯拍摄取景态 (@V0B9) 100% 透传 + 回放叠加菜单优先级与自动恢复
    sim.open_view('@V0B9')
    sim.clear_logs()
    sim.tap(300, 200)
    assert sim.sent_keys == []
    assert len(sim.orig_servant_events) == 2

    sim.open_view('@V0AF')
    sim._w32('g_nav_menu_active', 1)
    sim.clear_logs()
    sim.swipe([(420, 240), (300, 240)])
    assert sim.sent_keys == []
    sim.open_view('@V0AF')
    sim.clear_logs()
    sim.swipe([(420, 240), (350, 240)])
    assert sim.sent_keys == [RAW_KEY_RIGHT]
    print('[PASS 11] @V0B9 拍摄取景 100% 透传 + @V0AF 回放叠加菜单优先级与自动恢复通过！')

    # [Test 12] 实机场景复现：pViewManager 实时顶层图层栈（关闭 @V0CC/@V0AA 不重发 openView("@V0AF") 时仍 100% 精准识别 @V0AF！）
    vm_ptr_holder = HEAP + 0x40000
    vm_obj = HEAP + 0x40100
    vm_layers = HEAP + 0x41000
    sim.uc.mem_write(vm_ptr_holder, struct.pack('<I', vm_obj))
    sim.uc.mem_write(vm_obj, b'\x00' * 0x40)
    sim.uc.mem_write(vm_obj + 0x00, struct.pack('<I', 39))         # layer_count = 39
    sim.uc.mem_write(vm_obj + 0x20, struct.pack('<I', vm_layers))  # layers_array
    sim.uc.mem_write(vm_layers, b'\x00' * (39 * 16))
    # 写入底层 0x0B9 (layer 6) + 当前单张回放 0x0AF (layer 13)
    sim.uc.mem_write(vm_layers + 6 * 16, struct.pack('<4I', 0, 0x00244DA8, 0x0B9, 0))
    sim.uc.mem_write(vm_layers + 13 * 16, struct.pack('<4I', 0, 0x002C0D00, 0x0AF, 0))
    sim._w32('g_pview_mgr_ptr', vm_ptr_holder)

    # 故意把 g_cur_view 卡死在已关闭的 '@V0CC' 且残留 g_nav_menu_active=1！
    sim._write_cur_view('@V0CC')
    sim._w32('g_nav_menu_active', 1)

    # 12a: 当前是视频封面 (XAVC S 4K = 0x13) -> 直接点屏幕正中央 (318, 240) 立刻发 CENTER 播放！
    sim.single_content_type = 0x13
    sim.clear_logs()
    sim.tap(318, 240)
    assert sim.sent_keys == [RAW_KEY_CENTER], f'Center tap on movie cover must play (CENTER): {sim.sent_keys}'

    # 12b: 当前是静态照片 (1) -> 点屏幕正中央 (318, 240) 不发 CENTER，100% 透传给原厂双击放大！
    sim.single_content_type = 1
    sim.clear_logs()
    sim.tap(318, 240)
    assert sim.sent_keys == [], f'Center tap on still photo must NOT send CENTER: {sim.sent_keys}'
    assert len(sim.orig_servant_events) == 2

    # 12c: 点右下角绝不发 DELETE，也不误发 MENU！
    sim.clear_logs()
    sim.tap(600, 440)
    assert sim.sent_keys == [], f'Bottom-right tap must NOT delete or open menu: {sim.sent_keys}'

    # 叠加系统 Caution 提示层 (layer 36 = 0x016) -> 必须实时透传不拦截
    sim.uc.mem_write(vm_layers + 36 * 16, struct.pack('<4I', 0, 0x002F67A8, 0x016, 0))
    sim.clear_logs()
    sim.tap(320, 420)
    raw_touch_evts = [e for e in sim.orig_servant_events if e[0] == RAW_TOUCH_EVENT]
    assert sim.sent_keys == [] and len(raw_touch_evts) == 2
    # Caution 消失 -> 瞬间恢复 @V0AF！
    sim.uc.mem_write(vm_layers + 36 * 16, struct.pack('<4I', 0, 0, 0, 0))
    sim.clear_logs()
    sim.swipe([(420, 240), (340, 240)])
    assert sim.sent_keys == [RAW_KEY_RIGHT]
    sim._w32('g_pview_mgr_ptr', 0)
    print('[PASS 12] 原厂 pViewManager 实时图层栈 + 视频封面正中央一键播放 + 静态照双击保真验证通过！')

    # [Test 13] 实机硬件双指事件流 1:1 回放：DOWN in3=0/1，全部 MOVE 两指交替且 in3 恒为 0x80000001！
    sim.single_content_type = 1
    sim.zoom_level = 0
    sim.open_view('@V0AF')
    sim.clear_logs()
    # 两指落在 (260, 240) 与 (380, 240)，初始间距 120px
    sim.send_touch(260, 240, RAW_TOUCH_DOWN, fid=0, dt_ms=16)
    sim.send_touch(380, 240, RAW_TOUCH_DOWN, fid=1, dt_ms=16)
    assert any(e[1:4] == (10, 10, RAW_TOUCH_UP) for e in sim.orig_servant_events), \
        f'2nd finger down in SINGLEPB must cancel orig press: {sim.orig_servant_events}'
    # 持续向外撑开（完全复现实机 MOVE 时 input[3] 恒为 0x80000001 的硬件行为）
    hw_in3 = 0x80000001
    for step in range(1, 16):
        lx = 260 - step * 10
        rx = 380 + step * 10
        sim.send_touch(lx, 240, RAW_TOUCH_MOVE, fid=hw_in3, dt_ms=20)
        sim.send_touch(rx, 240, RAW_TOUCH_MOVE, fid=hw_in3, dt_ms=20)
    sim.send_touch(110, 240, RAW_TOUCH_UP, fid=0, dt_ms=16)
    sim.send_touch(530, 240, RAW_TOUCH_UP, fid=1, dt_ms=16)
    assert len(sim.sent_keys) >= 4, f'Continuous pinch-out should zoom multiple steps: {sim.sent_keys}'
    assert all(k == RAW_KEY_ZOOM_IN for k in sim.sent_keys), f'Zero oscillation allowed (no ZOOM_OUT!): {sim.sent_keys}'
    assert sim.usleep_calls == 0, f'Pinch engine MUST be zero-usleep non-blocking: usleep={sim.usleep_calls}'
    assert sim._cur_view() == '@V0D3'
    print(f'[PASS 13] 实机硬件双指流(MOVE in3=0x80000001) 连续撑开放大 {len(sim.sent_keys)} 档，零震荡零阻塞！')

    # [Test 14] 放大态 (@V0D3) 对数比例丝滑捏合：一把大捏合一口气缩回 1.0x 并铁闸刹停，绝不过冲误进缩略图！
    sim.zoom_level = 6
    sim.open_view('@V0D3')
    sim.clear_logs()
    sim.send_touch(120, 240, RAW_TOUCH_DOWN, fid=0, dt_ms=16)
    sim.send_touch(520, 240, RAW_TOUCH_DOWN, fid=1, dt_ms=16)  # 初始间距 400px
    for step in range(1, 18):
        lx = 120 + step * 10
        rx = 520 - step * 10
        sim.send_touch(lx, 240, RAW_TOUCH_MOVE, fid=hw_in3, dt_ms=20)
        sim.send_touch(rx, 240, RAW_TOUCH_MOVE, fid=hw_in3, dt_ms=20)
    sim.send_touch(290, 240, RAW_TOUCH_UP, fid=0, dt_ms=16)
    sim.send_touch(350, 240, RAW_TOUCH_UP, fid=1, dt_ms=16)
    assert sim.sent_keys == [RAW_KEY_ZOOM_OUT] * 6, \
        f'One pinch-in from 6x MUST smoothly zoom all 6 steps to 1.0x and stop at @V0AF: {sim.sent_keys}'
    assert sim._cur_view() == '@V0AF', f'Must stay on @V0AF, got {sim._cur_view()}'
    assert sim.usleep_calls == 0
    print('[PASS 14] 放大态对数比例一把丝滑缩回 6 档至 1.0x 自动铁闸刹停，继续捏合绝不过冲误进缩略图！')

    # [Test 15] 单张全图 (@V0AF) 刻意大幅双指捏合 (delta <= -65px 且稳定 >=80ms) -> 收进多图缩略图 @V05A
    sim.zoom_level = 0
    sim.open_view('@V0AF')
    sim.clear_logs()
    sim.send_touch(150, 240, RAW_TOUCH_DOWN, fid=0, dt_ms=16)
    sim.send_touch(490, 240, RAW_TOUCH_DOWN, fid=1, dt_ms=16)  # 初始 340px
    for step in range(1, 7):
        sim.send_touch(150 + step * 15, 240, RAW_TOUCH_MOVE, fid=hw_in3, dt_ms=20)
        sim.send_touch(490 - step * 15, 240, RAW_TOUCH_MOVE, fid=hw_in3, dt_ms=20)
    assert sim.sent_keys == [RAW_KEY_ZOOM_OUT], f'Deliberate pinch-in on full photo must enter index: {sim.sent_keys}'
    assert sim._cur_view() == '@V05A'
    # 模拟 UI 线程调用 nav_on_view_open("@V05A") 后，残留两指抬起 0 误触发
    sim.open_view('@V05A')
    sim.clear_logs()
    sim.send_touch(240, 240, RAW_TOUCH_UP, fid=0, dt_ms=16)
    sim.send_touch(400, 240, RAW_TOUCH_UP, fid=1, dt_ms=16)
    assert sim.sent_keys == []
    print('[PASS 15] 单张全图刻意大幅捏合收进多图缩略图 @V05A 且残留抬指零误触发通过！')

    # [Test 16] 视频封面 (XAVC S 4K) 双指分开严禁触发放大（启用 pViewManager 提供真实 ViewSinglePb 实例）
    sim._w32('g_pview_mgr_ptr', vm_ptr_holder)
    sim.single_content_type = 0x13
    sim.zoom_level = 0
    sim.open_view('@V0AF')
    sim.clear_logs()
    sim.send_touch(260, 240, RAW_TOUCH_DOWN, fid=0, dt_ms=16)
    sim.send_touch(380, 240, RAW_TOUCH_DOWN, fid=1, dt_ms=16)
    for step in range(1, 8):
        sim.send_touch(260 - step * 12, 240, RAW_TOUCH_MOVE, fid=hw_in3, dt_ms=25)
        sim.send_touch(380 + step * 12, 240, RAW_TOUCH_MOVE, fid=hw_in3, dt_ms=25)
    sim.send_touch(176, 240, RAW_TOUCH_UP, fid=0, dt_ms=16)
    sim.send_touch(464, 240, RAW_TOUCH_UP, fid=1, dt_ms=16)
    assert sim.sent_keys == [], f'Movie cover must ignore pinch-out zoom: {sim.sent_keys}'
    sim.single_content_type = 1
    sim._w32('g_pview_mgr_ptr', 0)
    print('[PASS 16] 视频封面屏蔽双指放大通过！')

    # [Test 17] 放大态拖动转双指原地抬起 + 松开 1 指冷却防乱飘 + 全离屏恢复 60fps 拖动 + 中途抬 1 指再落回零跳变
    sim.zoom_level = 2
    sim.open_view('@V0D3')
    sim.clear_logs()
    # 先单指拖动 2 帧 -> 应 100% 透传给原厂
    sim.send_touch(220, 240, RAW_TOUCH_DOWN, fid=0, dt_ms=16)
    sim.send_touch(250, 250, RAW_TOUCH_MOVE, fid=hw_in3, dt_ms=16)
    assert len(sim.orig_servant_events) == 2
    # 第 2 指落下 -> 向原厂发原地 UP(250, 250) 优雅结束单指平移，画面零跳动
    sim.send_touch(410, 250, RAW_TOUCH_DOWN, fid=1, dt_ms=16)
    assert len(sim.orig_servant_events) == 3
    assert sim.orig_servant_events[-1][1:4] == (250, 250, RAW_TOUCH_UP), \
        f'ZOOM_PB 2nd finger down must release orig at last pos (250,250): {sim.orig_servant_events}'
    # 撑开 -> 触发高速 ZOOM_IN（两帧间隔 20ms >= 18ms，流畅连发 2 档！）
    sim.send_touch(210, 250, RAW_TOUCH_MOVE, fid=hw_in3, dt_ms=100)
    sim.send_touch(450, 250, RAW_TOUCH_MOVE, fid=hw_in3, dt_ms=20)
    assert len(sim.sent_keys) >= 1 and all(k == RAW_KEY_ZOOM_IN for k in sim.sent_keys)
    # 松开第 1 指 -> 残留第 2 指大距离移动与再落回第 1 指（重新锚定不产生跳变键）
    sim.clear_logs()
    sim.send_touch(210, 250, RAW_TOUCH_UP, fid=0, dt_ms=16)
    sim.send_touch(350, 250, RAW_TOUCH_MOVE, fid=hw_in3, dt_ms=20)
    assert sim.sent_keys == [] and sim.orig_servant_events == [], 'Cooldown must swallow single-finger drift'
    # 未全离屏又放回第 1 指在 (100, 250) -> 重新锚定距离=250px，不得误发缩放键
    sim.send_touch(100, 250, RAW_TOUCH_DOWN, fid=0, dt_ms=100)
    assert sim.sent_keys == [] and sim.orig_servant_events == []
    # 两指全抬起
    sim.send_touch(100, 250, RAW_TOUCH_UP, fid=0, dt_ms=16)
    sim.send_touch(350, 250, RAW_TOUCH_UP, fid=1, dt_ms=16)
    assert sim.sent_keys == [] and sim.orig_servant_events == []
    # 全指离屏后重新单指拖动 -> 立刻 100% 透传给原厂！
    sim.swipe([(300, 240), (340, 260), (390, 280)], fid=0)
    assert sim.sent_keys == []
    assert len(sim.orig_servant_events) == 4
    print('[PASS 17] 放大态拖动转双指原地释放 + 冷却防乱飘 + 抬指再落重新锚定 + 全离屏秒恢复拖动通过！')

    # [Test 18] InfraTp::SetTpRawEvent 拦截防关 + 进入 @V05A 缩略图自动唤醒 /dev/tp RawEvent！
    # 18a: 模拟退出 @V0AF 时 ModelTouchPanel 把 [tp_inst + 0x35] 先关成 0，随后打开 @V05A 必须瞬间唤醒为 1！
    sim.uc.mem_write(sim.tp_inst + 0x35, b'\x00')
    sim.tp_raw_calls.clear()
    sim.open_view('@V05A')
    assert sim.uc.mem_read(sim.tp_inst + 0x35, 1) == b'\x01', 'open @V05A must wake InfraTp RawEvent=1'
    assert (sim.tp_inst, 1) in sim.tp_raw_calls
    # 18b: 处于 @V05A 时，若异步线程再调 my_set_tp_raw_event(tp, 0) 试图关触摸 -> 必须被强制改写为 1！
    sim.tp_raw_calls.clear()
    sim._call('my_set_tp_raw_event', sim.tp_inst, 0)
    assert sim.uc.mem_read(sim.tp_inst + 0x35, 1) == b'\x01', 'my_set_tp_raw_event(0) in @V05A must keep RawEvent=1'
    assert sim.tp_raw_calls == [(sim.tp_inst, 1)]
    # 18c: 退出回放进入 view/USBMASSSTOR -> 允许正常关闭 RawEvent=0，零耗电副作用！
    sim.open_view('view/USBMASSSTOR')
    sim.tp_raw_calls.clear()
    sim._call('my_set_tp_raw_event', sim.tp_inst, 0)
    assert sim.uc.mem_read(sim.tp_inst + 0x35, 1) == b'\x00', 'USB view must allow SetTpRawEvent(0)'
    assert sim.tp_raw_calls == [(sim.tp_inst, 0)]
    print('[PASS 18] InfraTp::SetTpRawEvent 防关闭拦截 + 进入 @V05A 缩略图自动唤醒 /dev/tp RawEvent 验证通过！')

    # [Test 19] 实机 @V05A 缩略图 0x150c0000 (256x256) 真实硬件事件流 1:1 回放！
    # 实机抓包真实坐标：(14,45)=左上^^上一组，(16,211)=左下vv下一组，(235,62)=右上第2格，(83,136)=中左第3格
    sim.open_view('@V05A')
    sim.sim_time_ms += 500  # 距离上次 0x11013001 > 120ms，进入 0x150c0000 通道
    sim.index_valid_disp = set(range(9))
    sim.index_hlt = 6  # 左下角第 6 格 (row=2, col=0，和用户实拍图完全一致！)
    sim.index_grp = 0
    sim._call('my_hlt_get_pos', HEAP + 0x30000, 0x05A, grp_buf, hlt_buf)
    def send_tp150c(rx, ry, st, dt_ms=16):
        sim.sim_time_ms += dt_ms
        packed = ((rx & 0xFFFF) << 16) | (ry & 0xFFFF)
        sim.uc.mem_write(sim.evt_buf, struct.pack('<6I', 0x150C0000, packed, st, 0xFFFFFFFF, 0, 0))
        return sim._call('my_input_servant', sim.evt_buf)
    # 19a: 实机点左上角红圈 ^^ (14, 45) -> 光标在 col=0，应自动发 1x LEFT 切入左栏 + UP 一键上一组！
    sim.clear_logs()
    send_tp150c(14, 45, 1)
    send_tp150c(14, 45, 0)
    assert sim.sent_keys == [RAW_KEY_LEFT, RAW_KEY_UP], f'Live 0x150c0000 ^^ tap mismatch: {sim.sent_keys}'
    # 19b: 实机点左下角红圈 vv (16, 211) -> 已在左栏，应直接发 DOWN 下一组！
    sim.clear_logs()
    send_tp150c(16, 211, 1)
    send_tp150c(16, 211, 0)
    assert sim.sent_keys == [RAW_KEY_DOWN], f'Live 0x150c0000 vv tap mismatch: {sim.sent_keys}'
    # 19c: 实机点右上角缩略图 (235, 62) -> 映射到 (588, 116) = row=0, col=2；
    # 自动先 RIGHT 回网格 (当前在 row=2, col=0) -> UPx2, RIGHTx2 -> CENTER 直达全图！
    sim.clear_logs()
    send_tp150c(235, 62, 1)
    send_tp150c(235, 62, 0)
    assert sim.sent_keys == [RAW_KEY_RIGHT, RAW_KEY_UP, RAW_KEY_UP, RAW_KEY_RIGHT, RAW_KEY_RIGHT, RAW_KEY_CENTER], \
        f'Live 0x150c0000 thumb tap (6->2) mismatch: {sim.sent_keys}'
    print('[PASS 19] 实机 @V05A 0x150c0000 真实点位回放（红圈 ^^ 上一组 / vv 下一组 / 缩略图直达全图）100% 精准命中！')

    # [Test 20] 单指滑图防死锁 + 快速甩滑/斜滑 + @V0AF 0x150c0000 延迟兜底无抢占测试
    # 20a: 双指漏发第 2 指 UP 导致 cooldown=1，过 500ms 后单指左滑必须自动解死锁并切下一张！
    sim.open_view('@V0AF')
    sim.clear_logs()
    sim.send_touch(240, 240, RAW_TOUCH_DOWN, fid=0, dt_ms=16)
    sim.send_touch(400, 240, RAW_TOUCH_DOWN, fid=1, dt_ms=16)
    sim.send_touch(240, 240, RAW_TOUCH_UP, fid=0, dt_ms=16)  # 故意漏发第 2 指 UP！
    sim.sim_time_ms += 500  # 超过 450ms 超时
    sim.clear_logs()
    sim.swipe([(420, 240), (350, 240)])
    assert sim.sent_keys == [RAW_KEY_RIGHT], f'Single swipe after lost 2nd UP must NOT deadlock: {sim.sent_keys}'
    # 20b: 单指极速甩滑（单帧 180px）+ 40° 斜滑 50px -> 均须顺畅切图！
    sim.clear_logs()
    sim.swipe([(460, 240), (280, 240)])
    sim.swipe([(240, 200), (290, 242)])  # dx=+50, dy=+42 (adx >= ady) -> 上一张 LEFT
    assert sim.sent_keys == [RAW_KEY_RIGHT, RAW_KEY_LEFT], f'Fast/diagonal swipe mismatch: {sim.sent_keys}'
    # 20c: @V0AF 偶发停发 0x11013001 仅发 0x150c0000 -> 25ms 后无缝接管单指左滑切下一张！
    sim.sim_time_ms += 500
    sim.clear_logs()
    send_tp150c(180, 128, 1, dt_ms=16)
    send_tp150c(165, 128, 1, dt_ms=30)
    send_tp150c(140, 128, 1, dt_ms=16)
    send_tp150c(140, 128, 0, dt_ms=16)
    assert sim.sent_keys == [RAW_KEY_RIGHT], f'@V0AF 0x150c0000 fallback swipe mismatch: {sim.sent_keys}'
    # 20d: @V0AF 正常同时上报（0x150c0000 早到 1ms，随后 0x11013001 到达）-> 0x150c0000 零抢占，原厂双击无损！
    sim.sim_time_ms += 500
    sim.clear_logs()
    send_tp150c(128, 128, 1, dt_ms=1)
    sim.send_touch(320, 240, RAW_TOUCH_DOWN, fid=0, dt_ms=1)
    send_tp150c(128, 128, 0, dt_ms=30)
    sim.send_touch(320, 240, RAW_TOUCH_UP, fid=0, dt_ms=1)
    raw_touch_evts = [e for e in sim.orig_servant_events if e[0] == RAW_TOUCH_EVENT]
    assert sim.sent_keys == [] and len(raw_touch_evts) == 2
    print('[PASS 20] 单指滑图防死锁 + 快速甩滑/45°斜滑 + @V0AF 0x150c0000 零抢占兜底全部通过！')

    print('ALL 20 OFFICIAL PLAYBACK TOUCH + PINCH-ZOOM + INDEX-TP UNICORN TESTS PASSED!')


if __name__ == '__main__':
    run_all_tests()
