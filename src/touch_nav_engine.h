/* v65/v66 全局触摸导航模块（一步直达瞬移版，纯内存不写入相机 Flash）：
 * 1) 纯拍摄取景态（@V0B9/@V0AF 且无菜单/弹窗/Fn激活）100% 原样透传原生触控事件，
 *    完全保留原生触摸对焦、触控快门与触控板功能；
 * 2) 通过原厂控件内部状态机一步直达目标项（0 帧中间行/中间格滚动过程）：
 *    - 主 MENU（PAS_MenuListTab）：预设 0x1bc/0x1d4/0x1d8/0x1dc/0x1e4 后仅发 1 次按键瞬移选中；
 *    - 主 MENU / Fn 二级弹窗（PAS_MenuListPopup / PAS_MenuPopup）：预设 0x630d 后仅发 1 次按键瞬移选中；
 *    - Fn 12 宫格（ViewFnMenu）：挂接 0x18c680 熄灭旧格后改写前驱槽位，仅发 1 次按键一步点亮目标格；
 *    - Fn 左侧竖条（PAS_MenuSelectBelt*）：触摸滚动即时调用 GEN_GridList 位置锁定消除过渡动画。
 */
#ifndef TOUCH_NAV_V65_H
#define TOUCH_NAV_V65_H

extern int usleep(unsigned usec);

#define RAW_TOUCH_EVENT   0x11013001u
#define RAW_TP_EVENT      0x150c0000u /* 实机实证：@V05A 缩略图等非原生触控视图下 InfraTp 上报的 256x256 原始触控事件 */
#define RAW_TOUCH_DOWN    0x00000001u
#define RAW_TOUCH_MOVE    0x80000001u
#define RAW_TOUCH_UP      0x00000000u

/* 索尼 A7R3 InputService 物理按键原始事件码（经实机 trace 与固件反汇编实证） */
#define RAW_KEY_CENTER    0x15010060u
#define RAW_KEY_UP        0x15010070u
#define RAW_KEY_DOWN      0x15010080u
#define RAW_KEY_RIGHT     0x15010090u
#define RAW_KEY_LEFT      0x150100a0u
#define RAW_KEY_PLAY      0x150100f0u /* 实机实证：PLAY 回放键（@V0B9 <-> @V0AF，停止视频回放） */
#define RAW_KEY_DELETE    0x15010100u /* 实机实证：DELETE / C4 删除键（@V0AF -> @V028） */
#define RAW_KEY_MENU      0x15010110u
#define RAW_KEY_FN        0x15010120u
#define RAW_KEY_ZOOM_IN   0x150a0530u /* Unicorn 实证：ViewSinglePb(act=0x23) & ViewZoomPb(act=0x27) 全通用官方放大(+)事件，永不退回拍摄 */
#define RAW_KEY_ZOOM_OUT  0x150a0540u /* Unicorn 实证：ViewZoomPb(act=0x28) & ViewSinglePb(act=0x22/0x26) 全通用官方缩小/缩略图(-)事件 */
#define RAW_KEY_INDEX     RAW_KEY_ZOOM_OUT

static uint32_t (*g_orig_input_servant)(const uint32_t *) = 0;
static void (*g_fn_callback_convert)(int, const uint32_t *) = 0;
static uint32_t (*g_orig_menu_selector)(void *, uint32_t *, uint32_t *) = 0;
static uint32_t (*g_touch_event_id)(const void *) = 0;
static uint32_t (*g_touch_mapped_id)(const void *) = 0;

static int  (*g_orig_open_popup)(void *popup, void *node, void *a2) = 0;
static void (*g_orig_close_popup)(void *popup) = 0;
static int  (*g_orig_fn_update)(void *belt, void *node) = 0;
static void (*g_orig_fn_redraw)(void *view_fn) = 0;
static void (*g_orig_fn_pre_step)(void *view_fn) = 0;
static void (*g_orig_row_draw)(void *tab, int row, int mode, int a3, uint32_t a4) = 0;

/* PAS_MenuSelectBelt* 与 PAS_MenuPopup 原始函数及 libObj.so 几何辅助接口 */
static int  (*g_orig_belt_zako_open)(void *, void *, int, int) = 0;
static int  (*g_orig_belt_zako_update)(void *, void *) = 0;
static void (*g_orig_belt_zako_scroll)(void *, int, int, int) = 0;
static int  (*g_orig_belt_wheel_open)(void *, void *, int, int) = 0;
static int  (*g_orig_belt_wheel_update)(void *, void *) = 0;
static void (*g_orig_belt_wheel_scroll)(void *, int, int, int) = 0;
static int  (*g_orig_belt_data_open)(void *, void *, int, int) = 0;
static int  (*g_orig_belt_data_update)(void *, void *, int, int) = 0;
static void (*g_orig_belt_data_scroll)(void *, int, int, int) = 0;
static int  (*g_orig_mpop_open)(void *popup, void *open_info) = 0;
static void (*g_orig_mpop_close)(void *popup) = 0;
static int  (*g_orig_mpop_move_hlt)(void *popup, int dir) = 0;

/* 照片回放控件（PAS_Index 缩略图网格 / HighlightManager 高亮 / PAS_2WayButton 确认框）原厂钩子 */
static int  (*g_orig_pas_index_scroll)(void *idx, int mode, int dir, int step) = 0;
static void (*g_orig_pas_index_update)(void *idx, int flag) = 0;
static void (*g_orig_hlt_get_pos)(void *mgr, int view_id, uint32_t *out_grp, uint32_t *out_hlt) = 0;
static void (*g_orig_2way_focus_down)(void *btn) = 0;
static void (*g_orig_2way_focus_up)(void *btn) = 0;
static int  (*g_pas_index_hlt_to_disp)(void *idx, uint32_t hlt_pos) = 0;
static int  (*g_pas_index_disp_to_hlt)(void *idx, uint32_t disp_no) = 0;
static int  (*g_singlepb_get_content_type)(void *view) = 0; /* viewUnified2.so + 0x1f1a8d: 查询单张当前媒体类型(2/18/19=视频) */
static int  (*g_idgen_get)(const char *name) = 0;
static void * volatile *g_pview_mgr_ptr = 0; /* 指向 libObj.so::pViewManager，实时读取顶层真实 ViewID */
/* InfraTp 原始触摸事件开关钩子（彻底根治进入 @V05A 缩略图等回放子视图时 ModelTouchPanel 关闭 /dev/tp RawEvent 的问题） */
static void (*g_orig_set_tp_raw_event)(void *tp, int on) = 0;
static void *(*g_fn_infra_tp_get)(void) = 0;
static void (*g_fn_infra_tp_rel)(void) = 0;
static void * volatile g_infra_tp_inst = 0;

static void *(*g_grid_get_item)(void *grid, int idx) = 0;
static int  (*g_grid_calc_idx)(void *grid, int raw) = 0;
static int  (*g_widget_world_clip)(void *widget, float *x0, float *y0, float *x1, float *y1) = 0;
static void (*g_grid_set_scroll_pos)(void *grid, int pos, uint32_t offset_f32_bits, int with_anim) = 0;
static void (*g_grid_apply_pos)(void *grid, int pos, uint32_t offset_f32_bits, int update_cache) = 0;

static volatile uint8_t g_menu_row_vis[6] = {1, 1, 1, 1, 1, 1};
static volatile uint8_t g_menu_row_mode[6] = {1, 1, 1, 1, 1, 1};
static volatile int g_menu_hlt_row = -1;
static volatile uint32_t g_menu_tree_gen = 0;

struct touch_trace_v64 {
    uint32_t seq, ms, kind, raw_id, mapped_id;
    int32_t point_x_arg, point_y_arg;
    uint32_t raw_status, menu_state, out0, out1, tab, selected_tab;
    int32_t highlighted;
    uint32_t flags, reserved;
};
_Static_assert(sizeof(struct touch_trace_v64) == 64, "trace ABI");

static volatile struct touch_trace_v64 g_touch_trace[512];
static volatile uint32_t g_touch_trace_seq = 0, g_touch_trace_dropped = 0;
static volatile uint32_t g_touch_last_menu_state = 0xffffffffu;

/* 全局 UI 交互上下文状态 */
static void * volatile g_nav_cur_tab = 0;
static void * volatile g_nav_cur_popup = 0;
static void * volatile g_nav_cur_fn = 0;
static void * volatile g_nav_cur_fn_view = 0;
static struct setting_node_s * volatile g_nav_fn_node = 0;
static volatile uint32_t g_nav_menu_active = 0;
static volatile uint32_t g_nav_popup_open = 0;
static volatile uint32_t g_nav_fn_open = 0;
static volatile uint32_t g_nav_fn_subview = 0;
static volatile int g_nav_fn_cursor = 0;
static volatile int g_nav_fn_target_slot = -1;
static volatile uint32_t g_nav_belt_instant = 0;
static uint8_t *g_vu4_tramp = 0;
static volatile uint32_t g_vu4_hook_done = 0;
static volatile uint32_t g_vu4_pre_step_done = 0;
static char g_menu_view_name[64] = "";

#define BELT_KIND_NONE  0u
#define BELT_KIND_ZAKO  1u
#define BELT_KIND_WHEEL 2u
#define BELT_KIND_DATA  3u

struct belt_desc_s {
    uint32_t grid_off;
    uint32_t cnt_off;
    uint32_t pad_off;
    uint32_t tgt_off;
    uint32_t flg_off;
};

struct belt_slot_s {
    int32_t idx;
    int32_t x0, y0, x1, y1;
};

struct belt_snap_s {
    void *belt;
    uint8_t kind;
    uint8_t is_loop;
    int32_t item_cnt;
    int32_t vis_lines;
    int32_t cur_idx;
    int32_t bx0, by0, bx1, by1;
    int32_t center_y_mid;
    int32_t slot_h;
    int32_t slot_cnt;
    struct belt_slot_s slots[12];
};

struct mpop_snap_s {
    void *popup;
    int32_t vis_cnt;
    int32_t px0, py0, px1, py1;
    struct belt_slot_s slots[8];
};

static void * volatile g_nav_cur_belt = 0;
static volatile uint8_t g_nav_cur_belt_kind = BELT_KIND_NONE;
static volatile uint32_t g_nav_belt_open = 0;
static void * volatile g_nav_cur_mpop = 0;
static volatile uint32_t g_nav_mpop_open = 0;
static struct belt_snap_s g_belt_snap = {0};
static struct mpop_snap_s g_mpop_snap = {0};
static volatile uint32_t g_belt_hooks_ok = 0;
static volatile uint32_t g_mpop_hooks_ok = 0;
static volatile uint32_t g_pb_hooks_ok = 0;

/* 照片回放视图分类常量（严格对齐索尼 ILCE-7RM3 官方回放界面层级） */
#define PB_MODE_NONE        0u
#define PB_MODE_ZOOM        1u /* 第2层A 放大检焦(@V0D3)：单指 100% 透传原厂拖动/双击，双指零阻塞捏合缩放 */
#define PB_MODE_SINGLE      2u /* 第1层  单张回放(@V0AF)：双指分开放大/捏合缩略图、一滑一图、中央双击/视频点播 */
#define PB_MODE_INDEX       3u /* 第2层B 多图/批量勾选索引(@V05A)：缩略图网格直达 + 左侧筛选栏分组联动 + 上下滑翻页 */
#define PB_MODE_MOVIE       4u /* 第2层C 视频回放(@V073)：播放暂停、快进快退、左下音量(DOWN)、下滑/右下停止(PLAY) */
#define PB_MODE_DELETE      5u /* 跨层   删除/执行确认弹窗(@V028)：彻底禁止触摸，强制物理键确认防误删 */
#define PB_MODE_SINGLE_ACT  6u /* 跨层   单张旋转/分级/单张勾选：左右滑切图、中央CENTER执行、底部MENU返回 */
#define PB_MODE_GROUP_SEL   7u /* 第3层  日期/文件夹筛选：上下滑/点选组、中央CENTER确认、外侧/底部MENU返回 */

/* 双指硬件多点触控槽位（经实机 trace 实证 MOVE 时 input[3] 恒为 0x80000001，全程纯欧氏最近邻匹配） */
struct pb_mt_slot_s {
    uint8_t active;
    int32_t x, y;
    uint32_t last_ms;
};

static struct pb_mt_slot_s g_mt_pts[2] = {{0}, {0}};
static int g_mt_pinch_active = 0;    /* 当前是否已进入双指捏合缩放态 */
static int g_mt_pinch_cooldown = 0;  /* 松开 1 指后冷却锁定至全指离屏，防画面乱飘 */
static int g_mt_seen_zoom = 0;       /* 本次双指手势经过过放大态：缩回 1.0x 后绝不过冲进缩略图 */
static int g_mt_zoom_sent = 0;       /* 本次单张大幅捏合是否已发过缩略图命令 */
static int32_t g_mt_anchor_dist = 0;
static uint32_t g_mt_start_ms = 0;
static uint32_t g_mt_last_step_ms = 0;

static uint32_t g_pb_down_evt[6] = {0};
static int g_pb_active = 0;
static int g_pb_swiped = 0;
static int g_pb_moved = 0;
static int g_pb_orig_pressed = 0;   /* 是否已向原厂透传了单指 DOWN（需在滑图时作废释放） */
static int g_tp150c_pressed = 0;    /* 0x150c0000 单点流按压状态机（自动将连续 st=1 合成为 DOWN/MOVE） */
static int g_tp150c_pending = 0;    /* PB_MODE_SINGLE 延迟确认标记：防止 0x150c0000 比 0x11013001 早到 1ms 抢占 */
static uint32_t g_tp150c_pend_ms = 0;
static uint32_t g_tp150c_pend_evt[6] = {0};
static uint32_t g_last_raw_touch_ms = 0; /* 最近一次收到 0x11013001 的时间戳 */
static int32_t g_pb_down_x = 0, g_pb_down_y = 0;
static int32_t g_pb_anchor_x = 0, g_pb_anchor_y = 0;
static int32_t g_pb_last_x = 0, g_pb_last_y = 0;

static void * volatile g_pb_cur_index = 0;
static volatile int32_t g_pb_index_cols = 3;
static volatile int32_t g_pb_index_rows = 3;
static volatile int32_t g_pb_index_hlt = -1;
static volatile int32_t g_pb_index_grp = -1;
static volatile int32_t g_pb_index_grid_grp = -1;    /* 缩略图网格真实 Highlight group ID（动态捕获，零假设） */
static volatile int32_t g_pb_index_in_sidebar = 0;   /* 1=当前焦点位于缩略图左侧日期/文件夹/翻组栏 */
static void * volatile g_pb_hlt_mgr = 0;
static volatile int32_t g_pb_hlt_vid = -1;
/* 经实机 0x150c0000 抓包精确标定（^^=(35,84), vv=(40,395), 网格=72..616 x 50..420）：
 * 实机打开缩略图时若 PAS_Index 内网格框合理(x0 50..160)则自动以控件实时框为准 */
static volatile int32_t g_pb_ix0 = 72, g_pb_iy0 = 50, g_pb_ix1 = 616, g_pb_iy1 = 420;

static void * volatile g_pb_del_hlt_mgr = 0;
static volatile int32_t g_pb_del_hlt_vid = -1;
static volatile int32_t g_pb_del_hlt = -1;
static volatile int32_t g_pb_del_last_btn = -1; /* 未知焦点时的安全二次确认记忆 */

/* 启动时通过原厂 IdGenerator::Get() 动态解析的权威视图整数 ID（兼容 @V0xx 与 view/XXX 双格式） */
static int g_vid_stlrec = -1;
static int g_vid_singlepb = -1;
static int g_vid_singlepb4k = -1;
static int g_vid_panoramapb = -1;
static int g_vid_contpbgrp = -1;
static int g_vid_zoompb = -1;
static int g_vid_indexpb = -1;
static int g_vid_del_sel_idx = -1;
static int g_vid_prot_sel_idx = -1;
static int g_vid_dpof_sel_idx = -1;
static int g_vid_send_sel_idx = -1;
static int g_vid_send_sel_ftp = -1;
static int g_vid_moviepb = -1;
static int g_vid_demomovpb = -1;
static int g_vid_movpreview = -1;
static int g_vid_del_single = -1;
static int g_vid_del_index = -1;
static int g_vid_del_conf = -1;
static int g_vid_del_all_sgl = -1;
static int g_vid_prot_all = -1;
static int g_vid_dpof_cancel = -1;
static int g_vid_exec_conf = -1;
static int g_vid_rotate = -1;
static int g_vid_rating = -1;
static int g_vid_del_sel_sgl = -1;
static int g_vid_prot_sel_sgl = -1;
static int g_vid_dpof_sel_sgl = -1;
static int g_vid_send_sel_sgl = -1;
static int g_vid_grp_cal = -1;
static int g_vid_grp_fld = -1;
static int g_vid_caution = -1;

static void * volatile g_pb_2way_widget = 0;
static volatile int32_t g_pb_2way_focus = -1; /* 0=上按钮, 1=下按钮, -1=未知 */
static volatile int32_t g_pb_2way_x0 = 0, g_pb_2way_y0 = 0, g_pb_2way_x1 = 0, g_pb_2way_y1 = 0;

static int nav_str_eq(const char *a, const char *b)
{
    if (!a || !b) return 0;
    for (int i = 0; i < 64; ++i) {
        if (a[i] != b[i]) return 0;
        if (a[i] == 0) return 1;
    }
    return 1;
}

static int nav_str_prefix(const char *s, const char *pfx)
{
    if (!s || !pfx) return 0;
    for (int i = 0; i < 64; ++i) {
        if (pfx[i] == 0) return 1;
        if (s[i] != pfx[i]) return 0;
    }
    return 1;
}

/* 解析视图名称为官方整数 ID：兼容 @V0xx 十六进制短码与 view/XXX 长名称 */
static int nav_resolve_view_id(const char *name)
{
    if (!name || name[0] == 0) return -1;
    if (g_idgen_get) {
        int id = g_idgen_get(name);
        if (id >= 0) return id;
    }
    /* 无 IdGenerator 时对 @Vxxx 自行按原厂规则解析 3 位十六进制（如 @V0AF -> 0x0AF） */
    if (name[0] == '@' && name[1] == 'V' && name[2] && name[3] && name[4] && name[5] == 0) {
        int v = 0;
        for (int i = 2; i < 5; ++i) {
            char c = name[i];
            int d = -1;
            if (c >= '0' && c <= '9') d = c - '0';
            else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
            else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
            if (d < 0) return -1;
            v = (v << 4) | d;
        }
        return v;
    }
    return -1;
}

/* 直接从原厂 libObj.so::pViewManager 图层栈 O(1) 读取当前屏幕最顶层有效 ViewID 及其实例指针 */
static int nav_read_live_top_view(void **out_view_ptr)
{
    if (out_view_ptr) *out_view_ptr = 0;
    if (!g_pview_mgr_ptr) return -1;
    const uint8_t *vm = (const uint8_t *)(*g_pview_mgr_ptr);
    if (!vm) return -1;
    int32_t cnt = *(volatile int32_t *)(vm + 0x00u);
    const uint8_t *arr = *(const uint8_t * volatile *)(vm + 0x20u);
    if (cnt <= 0 || cnt > 64 || !arr) return -1;
    for (int32_t i = cnt - 1; i >= 0; --i) {
        const uint8_t *slot = arr + (uint32_t)i * 16u;
        uint32_t view_ptr = *(volatile uint32_t *)(slot + 4u);
        if (view_ptr != 0u) {
            if (out_view_ptr) *out_view_ptr = (void *)view_ptr;
            return *(volatile int32_t *)(slot + 8u);
        }
    }
    return -1;
}

static int nav_read_live_top_vid(void)
{
    return nav_read_live_top_view(0);
}

/* 查询当前单张回放 ViewSinglePb 显示的是否为视频封面（2=MP4/AVCHD, 0x12=XAVC S HD, 0x13=XAVC S 4K） */
static int pb_is_current_single_movie(void)
{
    if (!g_singlepb_get_content_type) return 0;
    void *view_ptr = 0;
    int vid = nav_read_live_top_view(&view_ptr);
    if (!view_ptr) return 0;
    if (!((g_vid_singlepb >= 0 && vid == g_vid_singlepb) || vid == 0x0AF)) return 0;
    int ct = g_singlepb_get_content_type(view_ptr);
    return (ct == 2 || ct == 0x12 || ct == 0x13) ? 1 : 0;
}

/* 按官方整数 ViewID 归类回放子模式 */
static uint32_t pb_classify_vid(int vid)
{
    if (vid < 0) return PB_MODE_NONE;
    if ((g_vid_zoompb >= 0 && vid == g_vid_zoompb) || vid == 0x0D3) return PB_MODE_ZOOM;
    if ((g_vid_singlepb >= 0 && vid == g_vid_singlepb) ||
        (g_vid_singlepb4k >= 0 && vid == g_vid_singlepb4k) ||
        (g_vid_panoramapb >= 0 && vid == g_vid_panoramapb) ||
        (g_vid_contpbgrp >= 0 && vid == g_vid_contpbgrp) ||
        vid == 0x0AF) {
        return PB_MODE_SINGLE;
    }
    if ((g_vid_indexpb >= 0 && vid == g_vid_indexpb) ||
        (g_vid_del_sel_idx >= 0 && vid == g_vid_del_sel_idx) ||
        (g_vid_prot_sel_idx >= 0 && vid == g_vid_prot_sel_idx) ||
        (g_vid_dpof_sel_idx >= 0 && vid == g_vid_dpof_sel_idx) ||
        (g_vid_send_sel_idx >= 0 && vid == g_vid_send_sel_idx) ||
        (g_vid_send_sel_ftp >= 0 && vid == g_vid_send_sel_ftp) ||
        vid == 0x05A) {
        return PB_MODE_INDEX;
    }
    if ((g_vid_moviepb >= 0 && vid == g_vid_moviepb) ||
        (g_vid_demomovpb >= 0 && vid == g_vid_demomovpb) ||
        (g_vid_movpreview >= 0 && vid == g_vid_movpreview) ||
        vid == 0x073) {
        return PB_MODE_MOVIE;
    }
    if ((g_vid_del_single >= 0 && vid == g_vid_del_single) ||
        (g_vid_del_index >= 0 && vid == g_vid_del_index) ||
        (g_vid_del_conf >= 0 && vid == g_vid_del_conf) ||
        (g_vid_del_all_sgl >= 0 && vid == g_vid_del_all_sgl) ||
        (g_vid_prot_all >= 0 && vid == g_vid_prot_all) ||
        (g_vid_dpof_cancel >= 0 && vid == g_vid_dpof_cancel) ||
        (g_vid_exec_conf >= 0 && vid == g_vid_exec_conf) ||
        vid == 0x028) {
        return PB_MODE_DELETE;
    }
    if ((g_vid_rotate >= 0 && vid == g_vid_rotate) ||
        (g_vid_rating >= 0 && vid == g_vid_rating) ||
        (g_vid_del_sel_sgl >= 0 && vid == g_vid_del_sel_sgl) ||
        (g_vid_prot_sel_sgl >= 0 && vid == g_vid_prot_sel_sgl) ||
        (g_vid_dpof_sel_sgl >= 0 && vid == g_vid_dpof_sel_sgl) ||
        (g_vid_send_sel_sgl >= 0 && vid == g_vid_send_sel_sgl)) {
        return PB_MODE_SINGLE_ACT;
    }
    if ((g_vid_grp_cal >= 0 && vid == g_vid_grp_cal) ||
        (g_vid_grp_fld >= 0 && vid == g_vid_grp_fld)) {
        return PB_MODE_GROUP_SEL;
    }
    return PB_MODE_NONE;
}

/* 精准识别给定视图名的回放子模式（同时覆盖官方 ID 与字符串名） */
static uint32_t pb_classify_view(const char *name)
{
    if (!name || name[0] == 0) return PB_MODE_NONE;
    int vid = nav_resolve_view_id(name);
    if (vid >= 0) {
        uint32_t m = pb_classify_vid(vid);
        if (m != PB_MODE_NONE) return m;
    }
    /* 文本名匹配兜底（含实机已实证的 @V0AF/@V0D3/@V05A/@V073/@V028 官方短码） */
    if (nav_str_eq(name, "view/ZOOM_PB") || nav_str_eq(name, "@V0D3")) return PB_MODE_ZOOM;
    if (nav_str_eq(name, "view/SINGLEPB") ||
        nav_str_eq(name, "view/SINGLEPB_4K") ||
        nav_str_eq(name, "view/PANORAMAPB") ||
        nav_str_eq(name, "view/CONTPBGROUP") ||
        nav_str_eq(name, "@V0AF")) {
        return PB_MODE_SINGLE;
    }
    if (nav_str_eq(name, "view/INDEX_PLAYBACK") ||
        nav_str_eq(name, "view/INDEX_PB") ||
        nav_str_eq(name, "view/DELETE_SELECTED4INDEX") ||
        nav_str_eq(name, "view/PROTECT_SELECTED4INDEX") ||
        nav_str_eq(name, "view/DPOF_SELECTED4INDEX") ||
        nav_str_eq(name, "view/SEND_SELECTED_4_INDEX") ||
        nav_str_eq(name, "view/SENDSELECTED4INDEXFTP") ||
        nav_str_eq(name, "@V05A")) {
        return PB_MODE_INDEX;
    }
    if (nav_str_eq(name, "view/MOVIEPB") ||
        nav_str_eq(name, "view/DEMO_MOVIE_PB") ||
        nav_str_eq(name, "view/MOVIEPREVIEW") ||
        nav_str_eq(name, "@V073")) {
        return PB_MODE_MOVIE;
    }
    if (nav_str_prefix(name, "view/DELETE_THIS") ||
        nav_str_eq(name, "view/DELETE_ALL_IN4SINGLE") ||
        nav_str_eq(name, "view/PROTECT_ALL") ||
        nav_str_eq(name, "view/DPOF_CANCEL_ALL") ||
        nav_str_eq(name, "view/EXECUTECONFIRMDLG") ||
        nav_str_eq(name, "@V028")) {
        return PB_MODE_DELETE;
    }
    if (nav_str_eq(name, "view/ROTATE_IMAGE") ||
        nav_str_eq(name, "view/RATING") ||
        nav_str_eq(name, "view/DELETE_SELECTED4SINGLE") ||
        nav_str_eq(name, "view/PROTECT_SELECTED4SINGLE") ||
        nav_str_eq(name, "view/DPOF_SELECTED4SINGLE") ||
        nav_str_eq(name, "view/SEND_SELECTED_4_SINGLE")) {
        return PB_MODE_SINGLE_ACT;
    }
    if (nav_str_eq(name, "view/GROUP_SELECTION_CALENDAR") ||
        nav_str_eq(name, "view/GROUP_SELECTION_FOLDER")) {
        return PB_MODE_GROUP_SEL;
    }
    return PB_MODE_NONE;
}

/* 实时查询当前屏幕最顶层的回放子模式：优先查原厂 pViewManager 图层栈，彻底防止 closeView 后状态陈旧 */
static uint32_t pb_current_mode(void)
{
    int live_vid = nav_read_live_top_vid();
    if (live_vid >= 0) {
        return pb_classify_vid(live_vid);
    }
    return pb_classify_view(g_cur_view);
}

static int nav_is_pure_shooting_view(const char *name)
{
    if (!name || name[0] == 0) return 0;
    if (pb_classify_view(name) != PB_MODE_NONE) return 0;
    int vid = nav_resolve_view_id(name);
    if (g_vid_stlrec >= 0 && vid == g_vid_stlrec) return 1;
    if (nav_str_eq(name, "@V0B9") || nav_str_eq(name, "view/STLREC")) return 1;
    return 0;
}

static int nav_has_menu_overlay(void)
{
    if (g_nav_mpop_open && g_nav_cur_mpop &&
        *(volatile uint8_t *)((const uint8_t *)g_nav_cur_mpop + 0x630eu) == 0) {
        g_nav_mpop_open = 0;
        g_nav_cur_mpop = 0;
    }
    /* 若原厂 pViewManager 顶层已明确回到回放或纯拍摄视图（例如主菜单/音量页 closeView 关闭但未重发 openView），
     * 立即清除过期的菜单/Fn 覆盖标志，彻底防止触控误落入菜单兜底分支！ */
    int live_vid = nav_read_live_top_vid();
    if (live_vid >= 0 && !g_nav_popup_open && !g_nav_mpop_open) {
        if (pb_classify_vid(live_vid) != PB_MODE_NONE ||
            (g_vid_stlrec >= 0 && live_vid == g_vid_stlrec) || live_vid == 0x0B9) {
            g_nav_menu_active = 0;
            g_nav_fn_open = 0;
            g_nav_fn_subview = 0;
            g_nav_belt_open = 0;
        }
    }
    return (g_nav_popup_open || g_nav_mpop_open || g_nav_menu_active ||
            g_nav_fn_open || g_nav_fn_subview || g_nav_belt_open) ? 1 : 0;
}

/* 触摸手势追踪状态 */
static int g_tg_active = 0;
static int32_t g_tg_down_x = 0, g_tg_down_y = 0;
static int g_tg_moved = 0;
static int g_tg_swiped = 0;

static int hook_thumb8(void *, const uint8_t[8], void *, void **, uint8_t *);
static void patch_got(uint32_t, void *);

static int32_t touch_point_x(uint32_t packed) { return (int16_t)(packed >> 16); }
static int32_t touch_point_y(uint32_t packed) { return (int16_t)packed; }

static void touch_trace_record(struct touch_trace_v64 *source)
{
    static volatile uint32_t lock;
    if (__sync_lock_test_and_set(&lock, 1)) {
        __sync_fetch_and_add(&g_touch_trace_dropped, 1);
        return;
    }
    uint32_t seq = g_touch_trace_seq + 1;
    volatile struct touch_trace_v64 *dest = &g_touch_trace[(seq - 1) & 511u];
    dest->seq = 0;
    source->ms = elapsed_ms();
    source->flags = (g_shutter_on ? 1u : 0u) | (g_is_mech ? 2u : 0u) |
                    (g_nav_menu_active ? 4u : 0u) | (g_nav_popup_open ? 8u : 0u) |
                    (g_nav_fn_open ? 16u : 0u) | (g_nav_fn_subview ? 32u : 0u);
    volatile uint32_t *d = (volatile uint32_t *)dest;
    const uint32_t *s = (const uint32_t *)source;
    for (unsigned i = 1; i < 16; ++i) d[i] = s[i];
    __sync_synchronize(); dest->seq = seq; g_touch_trace_seq = seq;
    __sync_lock_release(&lock);
}

static void send_key_tap_now(uint32_t raw_key)
{
    if (!g_fn_callback_convert) return;
    uint32_t evt[6] = {raw_key, 0, 1u, 0, 0, 0};
    g_fn_callback_convert(0, evt);
    evt[2] = 0u;
    g_fn_callback_convert(0, evt);
}

static void send_key_step(uint32_t raw_key, unsigned wait_ms)
{
    send_key_tap_now(raw_key);
    if (wait_ms) (void)usleep(wait_ms * 1000u);
}

/* 直接从固件 PAS_MenuListTab (0x1bc/0x1d0/0x1dc) 与 setting_node_s 树读取真实屏内高亮行号 (0..5)，Tab 栏内返回 -1 */
static int read_true_menu_row(void *tab, int *out_rows, int *out_in_bar)
{
    uint8_t in_bar = *(volatile uint8_t *)((uint8_t *)tab + 0x1bc);
    int rows_1d0 = *(volatile int32_t *)((uint8_t *)tab + 0x1d0);
    int row_1dc = *(volatile int32_t *)((uint8_t *)tab + 0x1dc);
    int tree_row = -1;
    int tree_rows = -1;
    struct setting_node_s *root = *(struct setting_node_s **)((uint8_t *)tab + 0x181ac);
    if (root && root->subnodes && root->selected_sr >= 1 && root->selected_sr <= root->sub_cnt) {
        struct setting_node_s *tn = root->subnodes[root->selected_sr - 1];
        if (tn && tn->subnodes && tn->selected_sr >= 1 && tn->selected_sr <= tn->sub_cnt) {
            struct setting_node_s *pg = tn->subnodes[tn->selected_sr - 1];
            if (pg) {
                tree_rows = pg->sub_cnt;
                if (pg->selected_sr >= 1 && pg->selected_sr <= pg->sub_cnt) {
                    tree_row = pg->selected_sr - 1;
                }
            }
        }
    }
    if (out_rows) *out_rows = (tree_rows >= 1 && tree_rows <= 6) ? tree_rows : rows_1d0;
    if (out_in_bar) *out_in_bar = in_bar ? 1 : 0;
    if (in_bar) return -1;
    if (tree_row >= 0 && tree_row < 6) return tree_row;
    return row_1dc;
}

static int read_cur_tab_sr(void *tab)
{
    struct setting_node_s *root = *(struct setting_node_s **)((uint8_t *)tab + 0x181ac);
    return root ? root->selected_sr : -1;
}

static int read_cur_pg(void *tab)
{
    struct setting_node_s *root = *(struct setting_node_s **)((uint8_t *)tab + 0x181ac);
    if (root && root->subnodes && root->selected_sr >= 1 && root->selected_sr <= root->sub_cnt) {
        struct setting_node_s *tn = root->subnodes[root->selected_sr - 1];
        if (tn) return tn->selected_sr;
    }
    return -1;
}

static int enter_list_wait(void *tab, int *out_rows)
{
    send_key_tap_now(RAW_KEY_DOWN);
    for (int w = 0; w < 50; ++w) {
        (void)usleep(4000u);
        int in_bar = 0, rows = 6;
        int cur = read_true_menu_row(tab, &rows, &in_bar);
        if (!in_bar && cur >= 0 && cur < 6) {
            if (out_rows) *out_rows = rows;
            return cur;
        }
    }
    int in_bar = 0;
    return read_true_menu_row(tab, out_rows, &in_bar);
}

/* 计算主菜单当前 Tab 与当前页屏内行号 (0..5)，在 Tab 栏内时返回 -1 */
static void read_menu_state(void *tab, int *out_tab, int *out_total_tabs, int *out_in_bar, int *out_screen_row, int *out_page_cnt)
{
    struct setting_node_s *root = *(struct setting_node_s **)((uint8_t *)tab + 0x181ac);
    int cur_tab = (root && root->selected_sr >= 1 && root->selected_sr <= 7) ? (root->selected_sr - 1) : 0;
    int total_tabs = (root && root->sub_cnt >= 6 && root->sub_cnt <= 7) ? root->sub_cnt : 7;
    uint8_t in_bar = *(uint8_t *)((uint8_t *)tab + 0x1bc);
    int (*get_hlt)(void *) = (int (*)(void *))(g_vu2_base + 0x56d463u);
    int cur_row = get_hlt(tab);

    int page_start = 0;
    int page_cnt = 6;
    if (root && root->subnodes && cur_tab >= 0 && cur_tab < root->sub_cnt) {
        struct setting_node_s *tn = root->subnodes[cur_tab];
        if (tn && tn->subnodes && tn->selected_sr >= 1 && tn->selected_sr <= tn->sub_cnt) {
            int cur_pg = tn->selected_sr - 1;
            for (int p = 0; p < cur_pg; ++p) {
                if (tn->subnodes[p]) page_start += tn->subnodes[p]->sub_cnt;
            }
            if (tn->subnodes[cur_pg]) page_cnt = tn->subnodes[cur_pg]->sub_cnt;
        }
    }

    int screen_row = -1;
    if (!in_bar && cur_row >= 0) {
        screen_row = cur_row - page_start;
        if (screen_row < 0 || screen_row >= 6) screen_row = cur_row % 6;
    }
    *out_tab = cur_tab;
    *out_total_tabs = total_tabs;
    *out_in_bar = in_bar ? 1 : 0;
    *out_screen_row = screen_row;
    *out_page_cnt = page_cnt;
}

/* 判断当前是否应由增强模块接管触摸（纯拍摄取景与系统提示框 100% 透传给原厂；
 * 放大检焦态 PB_MODE_ZOOM 进入回放引擎处理双指缩放，单指操作仍 100% 实时零延迟透传给原厂） */
static int nav_should_intercept(void)
{
    if (nav_has_menu_overlay()) return 1;
    int live_vid = nav_read_live_top_vid();
    if (live_vid >= 0) {
        if ((g_vid_caution >= 0 && live_vid == g_vid_caution) || live_vid == 0x016) return 0;
        if (pb_classify_vid(live_vid) != PB_MODE_NONE) return 1;
        if ((g_vid_stlrec >= 0 && live_vid == g_vid_stlrec) || live_vid == 0x0B9) return 0;
        return 1;
    }
    if (pb_classify_view(g_cur_view) != PB_MODE_NONE) return 1;
    if (nav_is_pure_shooting_view(g_cur_view)) return 0;
    if (nav_str_eq(g_cur_view, "view/CAUTION") || nav_str_eq(g_cur_view, "view/USBMASSSTOR")) return 0;
    if (g_cur_view[0] != 0) return 1;
    return 0;
}

static void pb_reset_gesture(void)
{
    g_pb_active = 0;
    g_pb_swiped = 0;
    g_pb_moved = 0;
    g_pb_orig_pressed = 0;
    g_tp150c_pressed = 0;
    g_tp150c_pending = 0;
    g_mt_pts[0].active = 0;
    g_mt_pts[1].active = 0;
    g_mt_pinch_active = 0;
    g_mt_pinch_cooldown = 0;
    g_mt_seen_zoom = 0;
    g_mt_zoom_sent = 0;
    g_mt_anchor_dist = 0;
    g_mt_start_ms = 0;
    g_mt_last_step_ms = 0;
}

static void nav_reset_sub_widgets(void)
{
    g_nav_belt_open = 0;
    g_nav_cur_belt = 0;
    g_nav_cur_belt_kind = BELT_KIND_NONE;
    g_nav_mpop_open = 0;
    g_nav_cur_mpop = 0;
    g_belt_snap.belt = 0;
    g_belt_snap.slot_cnt = 0;
    g_mpop_snap.popup = 0;
    g_mpop_snap.vis_cnt = 0;
    g_pb_2way_widget = 0;
    g_pb_2way_focus = -1;
    g_pb_2way_x0 = g_pb_2way_y0 = g_pb_2way_x1 = g_pb_2way_y1 = 0;
}

static void my_fn_view_redraw(void *view_fn)
{
    if (view_fn) {
        g_nav_cur_fn_view = view_fn;
        g_nav_fn_open = 1;
        g_nav_fn_subview = 0;
        nav_reset_sub_widgets();
        int32_t slot = *(volatile int32_t *)((const uint8_t *)view_fn + 0x14c);
        if (slot >= 0 && slot < 12) g_nav_fn_cursor = slot;
    }
    if (g_orig_fn_redraw) g_orig_fn_redraw(view_fn);
}

static void my_fn_pre_step(void *view_fn)
{
    if (g_orig_fn_pre_step) g_orig_fn_pre_step(view_fn);
    int tgt = g_nav_fn_target_slot;
    if (view_fn && tgt >= 0 && tgt < 12) {
        g_nav_fn_target_slot = -1;
        /* onKeyRight 刚熄灭旧格高亮，随后读取 [view_fn+0x14c] 并 +1 点亮新格 */
        int pre = (tgt == 0) ? 11 : (tgt - 1);
        *(volatile int32_t *)((uint8_t *)view_fn + 0x14c) = pre;
    }
}

/* 延迟挂载 viewUnified4.so ViewFnMenu::redraw 与步进前驱 hook，兼容开机后按需加载场景 */
static void ensure_vu4_fn_hook(void)
{
    if ((g_vu4_hook_done && g_vu4_pre_step_done) || !g_vu4_tramp) return;
    if (!g_vu4_base) g_vu4_base = find_mod_rx_base("/viewUnified4.so");
    if (!g_vu4_base) return;
    if (!g_vu4_hook_done) {
        static const uint8_t fn_redraw_orig[8] = {0x2d, 0xe9, 0xf0, 0x41, 0x00, 0x26, 0x00, 0xaf};
        if (hook_thumb8((void *)(g_vu4_base + 0x18cc09u), fn_redraw_orig,
                        my_fn_view_redraw, (void **)&g_orig_fn_redraw, g_vu4_tramp)) {
            g_vu4_hook_done = 1;
        }
    }
    if (!g_vu4_pre_step_done) {
        /* 跳板置于 g_vu4_tramp + 416（即 install_touch_probe 内部 tramp + 576，位于 12 个 sub_hooks 之后） */
        static const uint8_t fn_pre_step_orig[8] = {0xb0, 0xb5, 0x04, 0x46, 0xd0, 0xf8, 0x20, 0x02};
        if (hook_thumb8((void *)(g_vu4_base + 0x18c681u), fn_pre_step_orig,
                        my_fn_pre_step, (void **)&g_orig_fn_pre_step, g_vu4_tramp + 416u)) {
            g_vu4_pre_step_done = 1;
        }
    }
}

/* 将 view 名称前 12 字节写入 trace 辅助调试 */
static uint32_t pack_view_u32(const char *s, int off)
{
    if (!s) return 0;
    int len = 0;
    while (s[len] && len < 64) ++len;
    if (off >= len) return 0;
    uint32_t v = 0;
    for (int i = 0; i < 4 && (off + i) < len; ++i) {
        v |= ((uint32_t)(uint8_t)s[off + i]) << (i * 8);
    }
    return v;
}

static void pb_ensure_tp_raw_enabled(void)
{
    if (!g_orig_set_tp_raw_event) return;
    if (g_fn_infra_tp_get && g_fn_infra_tp_rel) {
        void *inst = g_fn_infra_tp_get();
        if (inst) {
            g_infra_tp_inst = inst;
            if (*(volatile uint8_t *)((const uint8_t *)inst + 0x35u) == 0u) {
                g_orig_set_tp_raw_event(inst, 1);
            }
            g_fn_infra_tp_rel();
        }
    } else if (g_infra_tp_inst) {
        if (*(volatile uint8_t *)((const uint8_t *)g_infra_tp_inst + 0x35u) == 0u) {
            g_orig_set_tp_raw_event(g_infra_tp_inst, 1);
        }
    }
}

/* 拦截 libObj.so::ModelTouchPanel 对 InfraTp::SetTpRawEvent 的关闭调用：
 * 进入 @V05A 缩略图 / @V073 视频回放等原厂不支持触摸的回放子视图时，拒绝关闭 RawEvent；
 * EVF 贴脸防误触走独立的 SetTpEventSw (+0x32)，100% 保留原厂行为不受影响。 */
static void my_set_tp_raw_event(void *tp, int on)
{
    if (tp) g_infra_tp_inst = tp;
    if (!on) {
        uint32_t pm = pb_current_mode();
        if (pm != PB_MODE_NONE || nav_has_menu_overlay()) {
            on = 1;
        }
    }
    if (g_orig_set_tp_raw_event) g_orig_set_tp_raw_event(tp, on);
}

/* 通知 ViewBase/viewManager 视图切换，刷新菜单、Fn 与回放上下文态 */
static void nav_on_view_open(const char *name)
{
    if (!name) return;
    uint32_t pb_mode = pb_classify_view(name);

    if (pb_mode != PB_MODE_NONE) {
        /* 切换到任何回放视图时，清除主菜单/Fn 残留上下文 */
        g_nav_menu_active = 0;
        g_nav_popup_open = 0;
        g_nav_cur_popup = 0;
        g_nav_fn_open = 0;
        g_nav_fn_subview = 0;
        if (pb_mode != PB_MODE_INDEX) {
            g_pb_cur_index = 0;
            g_pb_index_hlt = -1;
            g_pb_index_grp = -1;
            g_pb_index_grid_grp = -1;
            g_pb_index_in_sidebar = 0;
            g_pb_hlt_mgr = 0;
            g_pb_hlt_vid = -1;
        } else {
            g_pb_index_grid_grp = -1;
            g_pb_index_in_sidebar = 0;
        }
        /* 进入缩略图/视频/单张/放大等可触控回放视图时，主动确保 /dev/tp RawEvent 处于开启态 */
        if (pb_mode != PB_MODE_DELETE) {
            pb_ensure_tp_raw_enabled();
        }
        if (pb_mode != PB_MODE_DELETE) {
            g_pb_del_hlt_mgr = 0;
            g_pb_del_hlt_vid = -1;
            g_pb_del_hlt = -1;
            g_pb_del_last_btn = -1;
            nav_reset_sub_widgets();
        } else {
            /* 每次进入新的删除/确认弹窗时清空旧焦点残留，防止跨次误判 */
            g_pb_del_hlt_mgr = 0;
            g_pb_del_hlt_vid = -1;
            g_pb_del_hlt = -1;
            g_pb_del_last_btn = -1;
            g_pb_2way_widget = 0;
            g_pb_2way_focus = -1;
        }
        if (g_mt_pinch_active && (pb_mode == PB_MODE_ZOOM || pb_mode == PB_MODE_SINGLE)) {
            /* 单张 <-> 放大连续双指缩放切换时保留双指追踪槽位，手指不松开即可顺畅继续缩放 */
            if (pb_mode == PB_MODE_ZOOM) g_mt_seen_zoom = 1;
            g_pb_orig_pressed = 0;
        } else {
            pb_reset_gesture();
        }
    } else if (nav_is_pure_shooting_view(name)) {
        g_nav_menu_active = 0;
        g_nav_popup_open = 0;
        g_nav_cur_popup = 0;
        g_nav_fn_open = 0;
        g_nav_fn_subview = 0;
        g_nav_cur_fn = 0;
        g_nav_cur_fn_view = 0;
        g_nav_fn_node = 0;
        g_pb_cur_index = 0;
        g_pb_index_hlt = -1;
        g_pb_hlt_mgr = 0;
        g_pb_hlt_vid = -1;
        pb_reset_gesture();
        nav_reset_sub_widgets();
    } else if (nav_str_eq(name, "view/FNMENU")) {
        g_nav_fn_open = 1;
        g_nav_fn_subview = 0;
        g_nav_menu_active = 0;
        pb_reset_gesture();
        nav_reset_sub_widgets();
        ensure_vu4_fn_hook();
    } else if (g_menu_view_name[0] != 0 && nav_str_eq(name, g_menu_view_name)) {
        g_nav_menu_active = 1;
        g_nav_fn_open = 0;
        g_nav_fn_subview = 0;
        pb_reset_gesture();
        nav_reset_sub_widgets();
    } else if (!g_nav_popup_open && !g_nav_mpop_open) {
        /* 切换到新的子设置页时清除前一页残留 Belt/Popup 快照，防止错位 */
        if (!nav_str_eq(name, g_cur_view)) {
            nav_reset_sub_widgets();
        }
        /* 从 Fn 菜单点进子设置页（或其内部层级跳转）时，标记 Fn 子视图上下文以支持返回上一级 */
        if (g_nav_fn_open) g_nav_fn_subview = 1;
        g_nav_menu_active = 0;
        g_nav_fn_open = 0;
        pb_reset_gesture();
    }
    struct touch_trace_v64 rec = {0};
    rec.kind = 4;
    rec.raw_id = pack_view_u32(name, 0);
    rec.mapped_id = pack_view_u32(name, 4);
    rec.out0 = pack_view_u32(name, 8);
    rec.out1 = pack_view_u32(name, 12);
    rec.tab = (uint32_t)g_nav_cur_fn_view;
    touch_trace_record(&rec);
}

static int my_open_popup(void *popup, void *node, void *a2)
{
    int rc = g_orig_open_popup ? g_orig_open_popup(popup, node, a2) : 0;
    if (rc && popup) {
        g_nav_cur_popup = popup;
        g_nav_popup_open = 1;
    }
    return rc;
}

static void my_close_popup(void *popup)
{
    if (g_orig_close_popup) g_orig_close_popup(popup);
    if (!popup || popup == g_nav_cur_popup) {
        g_nav_popup_open = 0;
        g_nav_cur_popup = 0;
    }
}

static void nav_before_tree_update(void *tab)
{
    if (tab && tab == g_nav_cur_tab) {
        g_menu_hlt_row = -1;
    }
}

static void my_row_draw(void *tab, int row, int mode, int a3, uint32_t a4)
{
    (void)a3;
    if (tab == g_nav_cur_tab && row >= 0 && row < 6) {
        uint8_t vis = (mode >= 1 && mode <= 3) ? 1u : 0u;
        uint8_t in_bar = *(volatile uint8_t *)((uint8_t *)tab + 0x1bc);
        g_menu_row_vis[row] = vis;
        g_menu_row_mode[row] = vis ? (uint8_t)mode : 0u;
        if (!in_bar && mode == 3) {
            g_menu_hlt_row = row;
        } else if (g_menu_hlt_row == row && (in_bar || mode != 3)) {
            g_menu_hlt_row = -1;
        }
    }
    if (g_orig_row_draw) g_orig_row_draw(tab, row, mode, a3, a4);
}

static int my_belt_fn_update(void *belt, void *node)
{
    int rc = g_orig_fn_update ? g_orig_fn_update(belt, node) : 0;
    if (belt && node) {
        g_nav_cur_fn = belt;
        g_nav_fn_node = (struct setting_node_s *)node;
        ensure_vu4_fn_hook();
    }
    return rc;
}

static int32_t belt_round_f32(float v)
{
    if (v >= -2000.0f && v <= 4000.0f) {
        return (int32_t)(v + (v >= 0.0f ? 0.5f : -0.5f));
    }
    return 0;
}

static const struct belt_desc_s *belt_get_desc(uint8_t kind)
{
    static const struct belt_desc_s k_descs[3] = {
        /* ZAKO  */ {0x7d0u, 0u,      0x1464u, 0x1468u, 0x146cu},
        /* WHEEL */ {0x7d0u, 0x0fc0u, 0x1024u, 0x1028u, 0x102cu},
        /* DATA  */ {0x7d8u, 0u,      0x1464u, 0x1468u, 0x146cu},
    };
    if (kind >= BELT_KIND_ZAKO && kind <= BELT_KIND_DATA) return &k_descs[kind - 1u];
    return 0;
}

/* 将 Widget::calcWorldClipArea 返回的 (x, y, w, h) 转换为屏幕边界框 [x0, y0, x1, y1] */
static int widget_get_screen_rect(void *w, int32_t *ox0, int32_t *oy0, int32_t *ox1, int32_t *oy1)
{
    if (!g_widget_world_clip || !w) return 0;
    float fx = 0.0f, fy = 0.0f, fw = 0.0f, fh = 0.0f;
    if (!g_widget_world_clip(w, &fx, &fy, &fw, &fh)) return 0;
    int32_t x0 = belt_round_f32(fx);
    int32_t y0 = belt_round_f32(fy);
    int32_t w_px = belt_round_f32(fw);
    int32_t h_px = belt_round_f32(fh);
    if (w_px <= 8 || h_px <= 8) return 0;
    int32_t x1 = x0 + w_px;
    int32_t y1 = y0 + h_px;
    if (x1 <= 0 || x0 >= 640 || y1 <= 0 || y0 >= 480) return 0;
    if (ox0) *ox0 = x0;
    if (oy0) *oy0 = y0;
    if (ox1) *ox1 = x1;
    if (oy1) *oy1 = y1;
    return 1;
}

static int grid_calc_index_safe(const uint8_t *grid, int32_t raw_line, int32_t lnum)
{
    if (g_grid_calc_idx) {
        return g_grid_calc_idx((void *)grid, raw_line);
    }
    if (lnum > 0) {
        int m = raw_line % lnum;
        return (m < 0) ? (m + lnum) : m;
    }
    return raw_line;
}

/* 读取 Belt 真实选项个数：优先统计 GEN_GridList 非分隔行，Wheel 直接读真实计数 */
static int read_belt_real_cnt(const uint8_t *bp, const uint8_t *grid, const struct belt_desc_s *d)
{
    int32_t lnum = *(volatile int32_t *)(grid + 0x320u);
    if (d->cnt_off != 0u) {
        int32_t direct = *(volatile int32_t *)(bp + d->cnt_off);
        if (direct >= 1 && direct <= 256) return (int)direct;
    }
    if (lnum > 0 && lnum <= 256) {
        uintptr_t sep_ptr = (uintptr_t)*(const volatile uint32_t *)(grid + 0x38cu);
        if (sep_ptr >= 0x100000u) {
            const volatile uint8_t *sep = (const volatile uint8_t *)sep_ptr;
            int real_cnt = 0;
            for (int32_t i = 0; i < lnum; ++i) {
                if (!sep[i]) ++real_cnt;
            }
            if (real_cnt > 0) return real_cnt;
        }
        int32_t pad = *(volatile int32_t *)(bp + d->pad_off);
        if ((pad == 3 || pad == 4) && lnum > pad && lnum - pad <= 2) {
            return (int)(lnum - pad);
        }
        return (int)lnum;
    }
    return 0;
}

/* 读取 Belt 当前高亮选中项索引与总项数、可见行数、是否循环 */
static int read_belt_state(void *belt, uint8_t kind, int *out_cnt, int *out_vis, int *out_loop)
{
    const struct belt_desc_s *d = belt_get_desc(kind);
    if (!belt || !d) return -1;
    const uint8_t *bp = (const uint8_t *)belt;
    const uint8_t *grid = bp + d->grid_off;
    int cnt = read_belt_real_cnt(bp, grid, d);
    int32_t vis = *(volatile int32_t *)(grid + 0x31cu);
    int32_t lnum = *(volatile int32_t *)(grid + 0x320u);
    int is_loop = (*(volatile uint8_t *)(grid + 0x1d4u)) ? 1 : 0;
    if (vis <= 0 || vis > 12) vis = 5;

    int cur = -1;
    if (*(volatile uint8_t *)(bp + d->flg_off)) {
        cur = (int)*(volatile int32_t *)(bp + d->tgt_off);
    } else {
        int32_t sel_raw = *(volatile int32_t *)(grid + 0x340u);
        if (sel_raw >= 0) {
            cur = grid_calc_index_safe(grid, sel_raw, lnum);
        } else {
            /* 初始化尚未设定 singleSelectPos 时，中心格对应 first_line + (vis / 2) */
            int32_t first_line = *(volatile int32_t *)(grid + 0x194u);
            cur = grid_calc_index_safe(grid, first_line + (vis / 2), lnum);
        }
    }
    if (cnt > 0 && (cur < 0 || cur >= cnt)) {
        int m = cur % cnt;
        cur = (m < 0) ? (m + cnt) : m;
    }
    if (out_cnt) *out_cnt = cnt;
    if (out_vis) *out_vis = (int)vis;
    if (out_loop) *out_loop = is_loop;
    return cur;
}

/* 在 UI 线程更新 Belt 屏幕位置与可见格子坐标快照 */
static void belt_capture_snapshot(void *belt, uint8_t kind)
{
    const struct belt_desc_s *d = belt_get_desc(kind);
    if (!belt || !d) return;

    int cnt = 0, vis = 5, is_loop = 0;
    int cur = read_belt_state(belt, kind, &cnt, &vis, &is_loop);
    if (cnt <= 0) {
        if (belt == g_nav_cur_belt) {
            g_nav_belt_open = 0;
            g_nav_cur_belt = 0;
            g_nav_cur_belt_kind = BELT_KIND_NONE;
            g_belt_snap.belt = 0;
            g_belt_snap.slot_cnt = 0;
        }
        return;
    }

    struct belt_snap_s tmp = {0};
    tmp.belt = belt;
    tmp.kind = kind;
    tmp.is_loop = (uint8_t)is_loop;
    tmp.item_cnt = cnt;
    tmp.vis_lines = vis;
    tmp.cur_idx = cur;
    tmp.slot_h = 67;
    tmp.center_y_mid = 219;

    const uint8_t *bp = (const uint8_t *)belt;
    void *grid = (void *)(bp + d->grid_off);
    int has_box = widget_get_screen_rect(grid, &tmp.bx0, &tmp.by0, &tmp.bx1, &tmp.by1);
    int32_t grid_cy = 219;
    int32_t grid_sh = 67;
    if (has_box && tmp.by1 > tmp.by0 + 20) {
        grid_cy = (tmp.by0 + tmp.by1) / 2;
        tmp.center_y_mid = grid_cy;
        if (vis > 0) {
            int32_t gsh = (tmp.by1 - tmp.by0) / vis;
            if (gsh >= 32 && gsh <= 140) {
                grid_sh = gsh;
                tmp.slot_h = gsh;
            }
        }
    } else {
        has_box = 0;
    }

    if (g_grid_get_item && g_widget_world_clip) {
        int probe_limit = (cnt < 64) ? cnt : 64;
        for (int i = 0; i < probe_limit && tmp.slot_cnt < 12; ++i) {
            void *item = g_grid_get_item(grid, i);
            int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
            if (!widget_get_screen_rect(item, &x0, &y0, &x1, &y1)) continue;
            int32_t my = (y0 + y1) / 2;
            if (has_box && (my < tmp.by0 - 8 || my > tmp.by1 + 8)) continue;
            int k = tmp.slot_cnt++;
            tmp.slots[k].idx = i;
            tmp.slots[k].x0 = x0; tmp.slots[k].y0 = y0;
            tmp.slots[k].x1 = x1; tmp.slots[k].y1 = y1;
        }
        /* 若超过 64 项的长列表（如高扩展 ISO），补扫当前选中邻域 */
        if (cnt > 64 && cur >= 0) {
            for (int off = -vis - 2; off <= vis + 2 && tmp.slot_cnt < 12; ++off) {
                int i = (cur + off) % cnt;
                if (i < 0) i += cnt;
                if (i < 64) continue;
                void *item = g_grid_get_item(grid, i);
                int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
                if (!widget_get_screen_rect(item, &x0, &y0, &x1, &y1)) continue;
                int32_t my = (y0 + y1) / 2;
                if (has_box && (my < tmp.by0 - 8 || my > tmp.by1 + 8)) continue;
                int k = tmp.slot_cnt++;
                tmp.slots[k].idx = i;
                tmp.slots[k].x0 = x0; tmp.slots[k].y0 = y0;
                tmp.slots[k].x1 = x1; tmp.slots[k].y1 = y1;
            }
        }
        /* 按屏幕垂直位置 y0 升序排序 */
        for (int a = 0; a < tmp.slot_cnt; ++a) {
            for (int b = a + 1; b < tmp.slot_cnt; ++b) {
                if (tmp.slots[b].y0 < tmp.slots[a].y0) {
                    struct belt_slot_s sw = tmp.slots[a];
                    tmp.slots[a] = tmp.slots[b];
                    tmp.slots[b] = sw;
                }
            }
        }
        /* 去除中点距小于 24px 的动画重叠项，防止同槽多节点拉低 step */
        int uniq = 0;
        for (int a = 0; a < tmp.slot_cnt; ++a) {
            if (uniq > 0) {
                int32_t prev_m = (tmp.slots[uniq - 1].y0 + tmp.slots[uniq - 1].y1) / 2;
                int32_t cur_m = (tmp.slots[a].y0 + tmp.slots[a].y1) / 2;
                if (cur_m - prev_m < 24) {
                    if (tmp.slots[a].idx == cur) tmp.slots[uniq - 1] = tmp.slots[a];
                    continue;
                }
            }
            tmp.slots[uniq++] = tmp.slots[a];
        }
        tmp.slot_cnt = uniq;

        if (tmp.slot_cnt >= 2) {
            int32_t sum_step = 0, pairs = 0;
            int32_t min_d = 0x7fffffff, max_d = 0;
            for (int k = 1; k < tmp.slot_cnt; ++k) {
                int32_t m0 = (tmp.slots[k - 1].y0 + tmp.slots[k - 1].y1) / 2;
                int32_t m1 = (tmp.slots[k].y0 + tmp.slots[k].y1) / 2;
                int32_t diff = m1 - m0;
                if (diff >= 32 && diff <= 110) {
                    sum_step += diff;
                    if (diff < min_d) min_d = diff;
                    if (diff > max_d) max_d = diff;
                    ++pairs;
                }
            }
            if (pairs > 0) {
                int32_t avg = sum_step / pairs;
                /* 有容器尺寸时仅在各槽等距无动画错位且在 grid_sh ±6 范围内才采用实测均值 */
                if (!has_box ||
                    ((max_d - min_d <= 8) && (avg >= grid_sh - 6 && avg <= grid_sh + 6))) {
                    tmp.slot_h = avg;
                }
            }
        }
        /* 仅当当前高亮项实际停驻在容器中心半格内时才微调 center_y_mid，免疫滚动动画帧偏置 */
        for (int k = 0; k < tmp.slot_cnt; ++k) {
            if (tmp.slots[k].idx == cur) {
                int32_t sm = (tmp.slots[k].y0 + tmp.slots[k].y1) / 2;
                int32_t dcy = (sm >= grid_cy) ? (sm - grid_cy) : (grid_cy - sm);
                if (!has_box || dcy <= tmp.slot_h / 2) {
                    tmp.center_y_mid = sm;
                }
                break;
            }
        }
    }

    g_belt_snap = tmp;
    g_nav_cur_belt = belt;
    g_nav_cur_belt_kind = kind;
    g_nav_belt_open = 1;
}

static void mpop_capture_snapshot(void *popup)
{
    if (!popup || !g_vu2_base) return;
    struct mpop_snap_s tmp = {0};
    tmp.popup = popup;

    int (*get_vis_cnt)(void *) = (int (*)(void *))(g_vu2_base + 0x5510c1u);
    int vcnt = get_vis_cnt(popup);
    if (vcnt < 1) vcnt = 1;
    if (vcnt > 6) vcnt = 6;
    tmp.vis_cnt = vcnt;

    if (g_widget_world_clip) {
        (void)widget_get_screen_rect(popup, &tmp.px0, &tmp.py0, &tmp.px1, &tmp.py1);
        for (int s = 0; s < vcnt; ++s) {
            uint8_t *item_w = (uint8_t *)popup + 0x1050u + (uint32_t)s * 0x370u;
            if (*(const volatile uint32_t *)item_w == 0) continue;
            int32_t sx0 = 0, sy0 = 0, sx1 = 0, sy1 = 0;
            if (widget_get_screen_rect(item_w, &sx0, &sy0, &sx1, &sy1)) {
                tmp.slots[s].idx = s;
                tmp.slots[s].x0 = sx0;
                tmp.slots[s].y0 = sy0;
                tmp.slots[s].x1 = sx1;
                tmp.slots[s].y1 = sy1;
            }
        }
    }
    g_mpop_snap = tmp;
}

/* 触摸触发 Belt 滚动时立即结束 GEN_GridList 过渡动画，直接瞬移到位 */
static void belt_finish_scroll_instant(void *belt, uint8_t kind)
{
    if (!g_nav_belt_instant || !belt || !g_grid_set_scroll_pos) return;
    const struct belt_desc_s *d = belt_get_desc(kind);
    if (!d) return;
    uint8_t *grid = (uint8_t *)belt + d->grid_off;
    if (*(volatile int32_t *)(grid + 0x19cu) == 3) {
        int32_t tgt_line = *(volatile int32_t *)(grid + 0x358u);
        if (g_grid_apply_pos) {
            g_grid_apply_pos(grid, tgt_line, 0u, 1);
        }
        g_grid_set_scroll_pos(grid, tgt_line, 0u, 0);
    }
}

static int my_belt_zako_open(void *belt, void *node, int a2, int a3)
{
    int rc = g_orig_belt_zako_open ? g_orig_belt_zako_open(belt, node, a2, a3) : 0;
    belt_capture_snapshot(belt, BELT_KIND_ZAKO);
    return rc;
}

static int my_belt_zako_update(void *belt, void *node)
{
    int rc = g_orig_belt_zako_update ? g_orig_belt_zako_update(belt, node) : 0;
    belt_capture_snapshot(belt, BELT_KIND_ZAKO);
    return rc;
}

static void my_belt_zako_scroll(void *belt, int dir, int bid, int step)
{
    if (g_orig_belt_zako_scroll) g_orig_belt_zako_scroll(belt, dir, bid, step);
    belt_finish_scroll_instant(belt, BELT_KIND_ZAKO);
    belt_capture_snapshot(belt, BELT_KIND_ZAKO);
}

static int my_belt_wheel_open(void *belt, void *node, int a2, int a3)
{
    int rc = g_orig_belt_wheel_open ? g_orig_belt_wheel_open(belt, node, a2, a3) : 0;
    belt_capture_snapshot(belt, BELT_KIND_WHEEL);
    return rc;
}

static int my_belt_wheel_update(void *belt, void *node)
{
    int rc = g_orig_belt_wheel_update ? g_orig_belt_wheel_update(belt, node) : 0;
    belt_capture_snapshot(belt, BELT_KIND_WHEEL);
    return rc;
}

static void my_belt_wheel_scroll(void *belt, int dir, int bid, int step)
{
    if (g_orig_belt_wheel_scroll) g_orig_belt_wheel_scroll(belt, dir, bid, step);
    belt_finish_scroll_instant(belt, BELT_KIND_WHEEL);
    belt_capture_snapshot(belt, BELT_KIND_WHEEL);
}

static int my_belt_data_open(void *belt, void *node, int a2, int a3)
{
    int rc = g_orig_belt_data_open ? g_orig_belt_data_open(belt, node, a2, a3) : 0;
    belt_capture_snapshot(belt, BELT_KIND_DATA);
    return rc;
}

static int my_belt_data_update(void *belt, void *node, int a2, int a3)
{
    int rc = g_orig_belt_data_update ? g_orig_belt_data_update(belt, node, a2, a3) : 0;
    belt_capture_snapshot(belt, BELT_KIND_DATA);
    return rc;
}

static void my_belt_data_scroll(void *belt, int dir, int bid, int step)
{
    if (g_orig_belt_data_scroll) g_orig_belt_data_scroll(belt, dir, bid, step);
    belt_finish_scroll_instant(belt, BELT_KIND_DATA);
    belt_capture_snapshot(belt, BELT_KIND_DATA);
}

static int my_mpop_open(void *popup, void *open_info)
{
    int rc = g_orig_mpop_open ? g_orig_mpop_open(popup, open_info) : 0;
    if (rc && popup) {
        g_nav_cur_mpop = popup;
        g_nav_mpop_open = (*(volatile uint8_t *)((const uint8_t *)popup + 0x630eu)) ? 1u : 0u;
        if (g_nav_mpop_open) mpop_capture_snapshot(popup);
    }
    return rc;
}

static void my_mpop_close(void *popup)
{
    if (g_orig_mpop_close) g_orig_mpop_close(popup);
    if (!popup || popup == g_nav_cur_mpop) {
        g_nav_mpop_open = 0;
        g_nav_cur_mpop = 0;
        g_mpop_snap.popup = 0;
        g_mpop_snap.vis_cnt = 0;
    }
}

static int my_mpop_move_hlt(void *popup, int dir)
{
    int rc = g_orig_mpop_move_hlt ? g_orig_mpop_move_hlt(popup, dir) : 0;
    if (popup && *(volatile uint8_t *)((const uint8_t *)popup + 0x630eu)) {
        g_nav_cur_mpop = popup;
        g_nav_mpop_open = 1u;
        mpop_capture_snapshot(popup);
    }
    return rc;
}

/* 处理主 MENU（PAS_MenuListTab）点击：一步直达瞬移目标 Tab 或目标条目 */
static void handle_menu_tap(int32_t x, int32_t y)
{
    void *tab = g_nav_cur_tab;
    if (!tab || !g_vu2_base) {
        send_key_tap_now(RAW_KEY_CENTER);
        return;
    }

    int cur_tab = 0, total_tabs = 7, in_bar = 0, screen_row = -1, page_cnt = 6;
    read_menu_state(tab, &cur_tab, &total_tabs, &in_bar, &screen_row, &page_cnt);

    /* 1. 顶部 7 个大 Tab 区域: x = 17 + i*86 (宽 91), y = 0..66 */
    if (y <= 66) {
        int target_tab = (x <= 17) ? 0 : (x - 17) / 86;
        if (target_tab >= total_tabs) target_tab = total_tabs - 1;
        if (target_tab == cur_tab) {
            if (in_bar) (void)enter_list_wait(tab, 0);
            return;
        }
        /* 预设 PAS_MenuListTab 待跳转状态为“处于目标 Tab 顶部栏”，仅发 1 次 DOWN 一步直达目标 Tab 列表 */
        struct setting_node_s *root = *(struct setting_node_s **)((uint8_t *)tab + 0x181ac);
        int tgt_sr = target_tab + 1;
        int tgt_pg = 1;
        if (root && root->subnodes && target_tab >= 0 && target_tab < root->sub_cnt) {
            struct setting_node_s *tn = root->subnodes[target_tab];
            if (tn && tn->selected_sr >= 1 && tn->selected_sr <= tn->sub_cnt) {
                tgt_pg = tn->selected_sr;
            }
        }
        uint32_t prev_gen = g_menu_tree_gen;
        *(volatile uint8_t *)((uint8_t *)tab + 0x1bc) = 1u;
        *(volatile int32_t *)((uint8_t *)tab + 0x1d4) = tgt_sr;
        *(volatile int32_t *)((uint8_t *)tab + 0x1d8) = tgt_pg;
        *(volatile int32_t *)((uint8_t *)tab + 0x1dc) = -1;
        *(volatile uint8_t *)((uint8_t *)tab + 0x1e4) = 1u;
        __sync_synchronize();
        send_key_tap_now(RAW_KEY_DOWN);
        for (int w = 0; w < 65; ++w) {
            (void)usleep(4000u);
            if (*(volatile uint8_t *)((uint8_t *)tab + 0x1e4) == 0u &&
                (g_menu_tree_gen != prev_gen || read_cur_tab_sr(tab) == tgt_sr)) {
                int now_in_bar = 0;
                int now_r = read_true_menu_row(tab, 0, &now_in_bar);
                if (!now_in_bar && now_r >= 0) break;
            }
        }
        return;
    }

    /* 2. 子页翻页箭头区: 仅限 y = 67..109 的左右箭头区域，避免误触第 1 行 */
    if (y <= 109) {
        if (x < 160 || x > 480) {
            if (in_bar) (void)enter_list_wait(tab, 0);
            send_key_tap_now(x < 320 ? RAW_KEY_LEFT : RAW_KEY_RIGHT);
        }
        return;
    }

    /* 3. 6 行设置条目区: y = 110..425 (第 0 行放宽至 110..175，其余每行高 50px) */
    if (y <= 425) {
        int target_row = (y < 126) ? 0 : (y - 126) / 50;
        if (target_row < 0) target_row = 0;
        if (target_row > 5) target_row = 5;

        int rows = 6, cur_in_bar = 0;
        int cur_scr = read_true_menu_row(tab, &rows, &cur_in_bar);
        int vis_1d0 = *(volatile int32_t *)((uint8_t *)tab + 0x1d0);
        if (vis_1d0 >= 1 && vis_1d0 <= 6 && vis_1d0 < rows) rows = vis_1d0;
        {
            struct touch_trace_v64 rec = {0};
            rec.kind = 4;
            rec.point_x_arg = cur_scr;
            rec.point_y_arg = target_row;
            rec.out0 = (uint32_t)rows;
            rec.out1 = (uint32_t)cur_in_bar;
            rec.tab = (uint32_t)tab;
            rec.selected_tab = g_menu_tree_gen;
            rec.highlighted = *(volatile int32_t *)((uint8_t *)tab + 0x1dc);
            touch_trace_record(&rec);
        }
        if (rows >= 1 && rows <= 6 && target_row >= rows) return;

        if (!cur_in_bar && cur_scr == target_row) {
            send_key_tap_now(RAW_KEY_CENTER);
            return;
        }

        /* 预设为 target_row 的紧邻前驱，仅发 1 次 RAW_KEY_DOWN 一步瞬移至 target_row（0 帧中间行重绘） */
        int orig_tab = read_cur_tab_sr(tab);
        int orig_pg = read_cur_pg(tab);
        if (orig_tab < 1) orig_tab = *(volatile int32_t *)((uint8_t *)tab + 0x1d4);
        if (orig_pg < 1) orig_pg = *(volatile int32_t *)((uint8_t *)tab + 0x1d8);
        uint32_t prev_gen = g_menu_tree_gen;

        if (target_row == 0) {
            *(volatile uint8_t *)((uint8_t *)tab + 0x1bc) = 1u;
            *(volatile int32_t *)((uint8_t *)tab + 0x1dc) = -1;
        } else {
            *(volatile uint8_t *)((uint8_t *)tab + 0x1bc) = 0u;
            *(volatile int32_t *)((uint8_t *)tab + 0x1dc) = target_row - 1;
        }
        *(volatile int32_t *)((uint8_t *)tab + 0x1d4) = orig_tab;
        *(volatile int32_t *)((uint8_t *)tab + 0x1d8) = orig_pg;
        *(volatile uint8_t *)((uint8_t *)tab + 0x1e4) = 1u;
        __sync_synchronize();

        send_key_tap_now(RAW_KEY_DOWN);
        int nxt = -1, now_in_bar = 0;
        for (int w = 0; w < 55; ++w) {
            (void)usleep(3000u);
            if (*(volatile uint8_t *)((uint8_t *)tab + 0x1e4) == 0u &&
                (g_menu_tree_gen != prev_gen || read_true_menu_row(tab, 0, &now_in_bar) == target_row)) {
                nxt = read_true_menu_row(tab, 0, &now_in_bar);
                break;
            }
        }
        if (nxt < 0) nxt = read_true_menu_row(tab, 0, &now_in_bar);

        if (now_in_bar || nxt < 0) {
            (void)enter_list_wait(tab, 0);
            return;
        }
        if (read_cur_tab_sr(tab) != orig_tab || read_cur_pg(tab) != orig_pg) {
            /* 若目标行是灰行导致原厂自动翻页，立刻退回原页避免误入别处 */
            send_key_tap_now(RAW_KEY_UP);
            return;
        }
        if (nxt == target_row) {
            send_key_tap_now(RAW_KEY_CENTER);
        }
        return;
    }

    /* 4. 底部提示栏（含左下角返回与右下角 MENU 退出按钮）: y >= 426 */
    if (x <= 240 || x >= 440) {
        send_key_tap_now(RAW_KEY_MENU);
    }
}

/* 处理二级弹窗（PAS_MenuListPopup）点击（一步瞬移至目标行并确认） */
static void handle_popup_tap(int32_t x, int32_t y)
{
    /* 点击弹窗外侧遮罩区或底部返回栏(y>=402)取消并关闭弹窗 */
    if (x < 85 || x > 555 || y < 65 || y >= 402) {
        send_key_tap_now(RAW_KEY_MENU);
        return;
    }
    void *popup = g_nav_cur_popup;
    int target_row = (y < 95) ? 0 : (y - 95) / 50;
    if (target_row > 5) target_row = 5;

    if (popup && g_vu2_base) {
        uint8_t vis_rows = *(volatile uint8_t *)((uint8_t *)popup + 0x6300);
        if (vis_rows >= 1 && vis_rows <= 6 && target_row >= (int)vis_rows) return;

        int (*get_hlt)(void *) = (int (*)(void *))(g_vu2_base + 0x53bdf1u);
        int cur_hlt = get_hlt(popup);
        if (cur_hlt >= 0 && cur_hlt <= 5 && cur_hlt != target_row) {
            uint8_t orig_top = *(volatile uint8_t *)((const uint8_t *)popup + 0x630cu);
            int pre = (target_row > cur_hlt) ? (target_row - 1) : (target_row + 1);
            uint32_t key = (target_row > cur_hlt) ? RAW_KEY_DOWN : RAW_KEY_UP;
            *(volatile uint8_t *)((uint8_t *)popup + 0x630du) = (uint8_t)pre;
            __sync_synchronize();
            send_key_tap_now(key);
            int now_hlt = pre;
            for (int w = 0; w < 50; ++w) {
                (void)usleep(3000u);
                now_hlt = get_hlt(popup);
                if (now_hlt != pre) break;
            }
            if (now_hlt != target_row ||
                *(volatile uint8_t *)((const uint8_t *)popup + 0x630cu) != orig_top) {
                return;
            }
        }
    }
    send_key_tap_now(RAW_KEY_CENTER);
}

static int read_fn_view_slot(void *view_fn)
{
    if (!view_fn) return -1;
    int32_t slot = *(volatile int32_t *)((const uint8_t *)view_fn + 0x14c);
    return (slot >= 0 && slot < 12) ? (int)slot : -1;
}

static int fn_slot_is_empty(void *view_fn, int slot)
{
    if (!view_fn || slot < 0 || slot >= 12) return 0;
    int32_t item_id = *(volatile int32_t *)((const uint8_t *)view_fn + slot * 8 + 0x298);
    return (item_id == -225);
}

static int send_fn_step_wait(void *view_fn, uint32_t key)
{
    int prev = read_fn_view_slot(view_fn);
    send_key_tap_now(key);
    for (int w = 0; w < 14; ++w) {
        (void)usleep(10000u);
        int cur = read_fn_view_slot(view_fn);
        if (cur >= 0 && cur != prev) {
            g_nav_fn_cursor = cur;
            return cur;
        }
    }
    return read_fn_view_slot(view_fn);
}

/* 计算 Fn 2x6 环上从 cur 到 dst 在给定步进方向 (dir=+1 右/下一格, dir=-1 左/上一格) 跳过空槽的步数 */
static int fn_ring_steps(void *view_fn, int cur, int dst, int dir)
{
    int p = cur;
    int hops = 0;
    for (int i = 0; i < 12; ++i) {
        if (p == dst) return hops;
        p = (p + (dir > 0 ? 1 : 11)) % 12;
        if (!fn_slot_is_empty(view_fn, p)) {
            ++hops;
        }
    }
    return 99;
}

/* 处理 Fn 菜单 (2x6 网格) 点击：基于 ViewFnMenu +0x14c 与模式字段 +0x360 精确定位 */
static void handle_fn_tap(int32_t x, int32_t y)
{
    void *view_fn = g_nav_cur_fn_view;
    if (y >= 426) {
        /* ViewFnMenu 下 RAW_KEY_FN (case 5 -> closeView) 关闭 Fn 菜单，RAW_KEY_MENU 会被网格忽略 */
        if (x <= 240 || x >= 440) send_key_tap_now(RAW_KEY_FN);
        return;
    }
    /* 仅当 ViewFnMenu 模式字段(+0x360)为 2 或 3（拨轮已展开底部横条）时，才按横条切值 */
    if (view_fn) {
        int32_t fn_mode = *(volatile int32_t *)((const uint8_t *)view_fn + 0x360);
        if (fn_mode == 2 || fn_mode == 3) {
            if (y >= 220) {
                if (x < 220) send_key_tap_now(RAW_KEY_LEFT);
                else if (x > 420) send_key_tap_now(RAW_KEY_RIGHT);
                else send_key_tap_now(RAW_KEY_CENTER);
            }
            return;
        }
    }
    /* 上半屏取景空白区忽略点击，防止误触跳格或退出 */
    if (y < 280) return;

    int target_row = (y < 358) ? 0 : 1;
    int target_col = (x < 20) ? 0 : (x - 20) / 100;
    if (target_col > 5) target_col = 5;
    int target_slot = target_row * 6 + target_col;

    if (view_fn) {
        if (fn_slot_is_empty(view_fn, target_slot)) return;
        int cur = read_fn_view_slot(view_fn);
        if (cur < 0) return;
        if (cur == target_slot) {
            send_key_tap_now(RAW_KEY_CENTER);
            return;
        }
        /* 优先一步直达：通过 my_fn_pre_step 在熄灭旧格后改写前驱槽位，仅发 1 次 RIGHT 瞬移点亮目标格 */
        if (g_orig_fn_pre_step) {
            g_nav_fn_target_slot = target_slot;
            __sync_synchronize();
            send_key_tap_now(RAW_KEY_RIGHT);
            int now = cur;
            for (int w = 0; w < 50; ++w) {
                (void)usleep(3000u);
                now = read_fn_view_slot(view_fn);
                if (now == target_slot || (g_nav_fn_target_slot < 0 && now != cur)) break;
            }
            g_nav_fn_target_slot = -1;
            if (now == target_slot) {
                g_nav_fn_cursor = target_slot;
                send_key_tap_now(RAW_KEY_CENTER);
            }
            return;
        }
        /* 兜底（若 pre_step hook 尚未挂载）：在非空槽位环上最短路径步进 */
        if ((cur / 6) != target_row && !fn_slot_is_empty(view_fn, target_row * 6 + (cur % 6))) {
            uint32_t vkey = (target_row > (cur / 6)) ? RAW_KEY_DOWN : RAW_KEY_UP;
            int next = send_fn_step_wait(view_fn, vkey);
            if (next < 0) return;
            cur = next;
            if (cur == target_slot) {
                send_key_tap_now(RAW_KEY_CENTER);
                return;
            }
        }
        int fwd = fn_ring_steps(view_fn, cur, target_slot, +1);
        int bwd = fn_ring_steps(view_fn, cur, target_slot, -1);
        int steps = (fwd <= bwd) ? fwd : bwd;
        uint32_t hkey = (fwd <= bwd) ? RAW_KEY_RIGHT : RAW_KEY_LEFT;
        if (steps <= 0 || steps > 12) return;
        for (int s = 0; s < steps; ++s) {
            int prev = cur;
            int nxt = send_fn_step_wait(view_fn, hkey);
            if (nxt < 0 || nxt == prev) return;
            if (nxt == target_slot) {
                send_key_tap_now(RAW_KEY_CENTER);
                return;
            }
            cur = nxt;
        }
        return;
    }

    /* 备用保底（仅在 view_fn 尚未捕获时） */
    int cur_idx = g_nav_fn_cursor;
    int cur_row = cur_idx / 6;
    int cur_col = cur_idx % 6;
    if (target_row != cur_row) {
        send_key_step(target_row > cur_row ? RAW_KEY_DOWN : RAW_KEY_UP, 45);
    }
    int dc = target_col - cur_col;
    if (dc > 0) {
        for (int i = 0; i < dc; ++i) send_key_step(RAW_KEY_RIGHT, 45);
    } else if (dc < 0) {
        for (int i = 0; i < -dc; ++i) send_key_step(RAW_KEY_LEFT, 45);
    }
    g_nav_fn_cursor = target_slot;
    send_key_tap_now(RAW_KEY_CENTER);
}

/* 处理 Fn 子页内部二级弹窗（PAS_MenuPopup）点击：匹配各弹窗选项坐标并选定 */
static void handle_mpop_tap(int32_t x, int32_t y)
{
    void *popup = g_nav_cur_mpop;
    if (!popup) {
        send_key_tap_now(RAW_KEY_MENU);
        return;
    }
    if (y >= 426 && (x <= 240 || x >= 440)) {
        send_key_tap_now(RAW_KEY_MENU);
        return;
    }

    struct mpop_snap_s snap = g_mpop_snap;
    if (snap.popup == popup && snap.px1 > snap.px0 + 8 && snap.py1 > snap.py0 + 8) {
        if (x < snap.px0 - 24 || x > snap.px1 + 24 || y < snap.py0 - 24 || y > snap.py1 + 24) {
            send_key_tap_now(RAW_KEY_MENU);
            return;
        }
    } else if (x < 70 || x > 590 || y < 40 || y >= 415) {
        send_key_tap_now(RAW_KEY_MENU);
        return;
    }

    int vcnt = (snap.popup == popup && snap.vis_cnt >= 1 && snap.vis_cnt <= 6) ? snap.vis_cnt : 0;
    if (vcnt == 0 && g_vu2_base) {
        int (*get_vis_cnt)(void *) = (int (*)(void *))(g_vu2_base + 0x5510c1u);
        vcnt = get_vis_cnt(popup);
        if (vcnt < 1) vcnt = 1;
        if (vcnt > 6) vcnt = 6;
    }
    if (vcnt <= 0) vcnt = 3;

    int dst = -1;
    int32_t best_dist = 0x7fffffff;
    if (snap.popup == popup) {
        for (int s = 0; s < vcnt; ++s) {
            int32_t sx0 = snap.slots[s].x0, sy0 = snap.slots[s].y0;
            int32_t sx1 = snap.slots[s].x1, sy1 = snap.slots[s].y1;
            if (sx1 <= sx0 || sy1 <= sy0) continue;
            if (x >= sx0 - 12 && x <= sx1 + 12 && y >= sy0 - 8 && y <= sy1 + 8) {
                dst = s;
                break;
            }
            int32_t mx = (sx0 + sx1) / 2;
            int32_t my = (sy0 + sy1) / 2;
            int32_t dx = x - mx, dy = y - my;
            int32_t dist = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy) * 2;
            if (dist < best_dist) {
                best_dist = dist;
                dst = s;
            }
        }
    }
    if (dst < 0) {
        int32_t top = (snap.py1 > snap.py0 + 20) ? snap.py0 : 95;
        int32_t bot = (snap.py1 > snap.py0 + 20) ? snap.py1 : (top + vcnt * 52);
        int32_t step = (bot - top) / vcnt;
        if (step < 24) step = 50;
        dst = (y <= top) ? 0 : (y - top) / step;
        if (dst >= vcnt) dst = vcnt - 1;
    }

    /* PAS_MenuPopup::getHltPos (0x550fa0) 真实高亮行偏移为 +0x630d，+0x630c 为 scroll_top */
    int cur_hlt = (int)*(volatile uint8_t *)((const uint8_t *)popup + 0x630du);
    if (cur_hlt >= 0 && cur_hlt < vcnt && dst >= 0 && dst < vcnt && dst != cur_hlt) {
        uint8_t orig_top = *(volatile uint8_t *)((const uint8_t *)popup + 0x630cu);
        int pre = (dst > cur_hlt) ? (dst - 1) : (dst + 1);
        uint32_t key = (dst > cur_hlt) ? RAW_KEY_DOWN : RAW_KEY_UP;
        *(volatile uint8_t *)((uint8_t *)popup + 0x630du) = (uint8_t)pre;
        __sync_synchronize();
        send_key_tap_now(key);
        int now_hlt = pre;
        for (int w = 0; w < 50; ++w) {
            (void)usleep(3000u);
            now_hlt = (int)*(volatile uint8_t *)((const uint8_t *)popup + 0x630du);
            if (now_hlt != pre) break;
        }
        if (now_hlt != dst ||
            *(volatile uint8_t *)((const uint8_t *)popup + 0x630cu) != orig_top) {
            return;
        }
    }
    send_key_tap_now(RAW_KEY_CENTER);
}

/* 基于 Belt 快照和实时状态计算点选偏移 (delta: <0=UP步数, 0=点中已高亮项确认, >0=DOWN步数) */
static int belt_calc_delta(const struct belt_snap_s *snap, int cur_idx, int cnt, int is_loop,
                           int32_t y, int *out_delta)
{
    int32_t sh = (snap && snap->slot_h >= 24 && snap->slot_h <= 140) ? snap->slot_h : 67;
    int32_t center_y = (snap && snap->center_y_mid > 0) ? snap->center_y_mid : 219;
    int vis = (snap && snap->vis_lines >= 3 && snap->vis_lines <= 12) ? snap->vis_lines : 5;
    int max_half = vis / 2;
    if (max_half < 1) max_half = 1;
    if (max_half > 4) max_half = 4;

    int32_t diff_y = y - center_y;
    /* Sony Belt 仅在当前槽静止对齐中心且快照未失真时，采用其精确中点作为参考 */
    if (snap && snap->slot_cnt >= 2 && snap->cur_idx == cur_idx) {
        int cur_k = -1;
        int32_t cur_mid = center_y;
        for (int k = 0; k < snap->slot_cnt; ++k) {
            if (snap->slots[k].idx == cur_idx) {
                cur_mid = (snap->slots[k].y0 + snap->slots[k].y1) / 2;
                int32_t dcy = (cur_mid >= center_y) ? (cur_mid - center_y) : (center_y - cur_mid);
                if (dcy <= sh / 2) cur_k = k;
                break;
            }
        }
        if (cur_k >= 0) {
            int best_k = -1;
            int32_t best_dist = 0x7fffffff;
            for (int k = 0; k < snap->slot_cnt; ++k) {
                int32_t mid = (snap->slots[k].y0 + snap->slots[k].y1) / 2;
                int32_t dist = (y >= mid) ? (y - mid) : (mid - y);
                if (dist < best_dist) {
                    best_dist = dist;
                    best_k = k;
                }
            }
            if (best_k >= 0 && best_dist <= sh / 2 + 16) {
                int32_t best_mid = (snap->slots[best_k].y0 + snap->slots[best_k].y1) / 2;
                diff_y = best_mid - cur_mid;
            } else {
                diff_y = y - cur_mid;
            }
        }
    }

    int32_t abs_dy = (diff_y >= 0) ? diff_y : -diff_y;
    if (abs_dy <= sh / 2) {
        *out_delta = 0;
        return 1;
    }

    int steps = (abs_dy + sh / 2) / sh;
    if (steps > max_half) steps = max_half;
    int raw_delta = (diff_y < 0) ? -steps : steps;
    /* 非循环或 pad>0（实项 <=2 时上下填充空白占位行）直接屏蔽空白占位处误点 */
    if ((!is_loop || (cnt > 0 && cnt <= 2)) && cnt > 0 && cur_idx >= 0) {
        int tgt = cur_idx + raw_delta;
        if (tgt < 0 || tgt >= cnt) return 0;
    }
    *out_delta = raw_delta;
    return 1;
}

/* 处理左侧竖条型 Belt（Zako/Wheel/Data）点击：仅点非高亮选项则滚动选中，点已高亮中心才确认退出 */
static void handle_belt_tap(int32_t x, int32_t y)
{
    void *belt = g_nav_cur_belt;
    uint8_t kind = g_nav_cur_belt_kind;
    int cnt = 0, vis = 5, is_loop = 0;
    int cur_idx = read_belt_state(belt, kind, &cnt, &vis, &is_loop);
    struct belt_snap_s snap = g_belt_snap;
    if (snap.belt != belt || snap.kind != kind) snap.slot_cnt = 0;

    int32_t area_x1 = 150;
    if (snap.bx1 > area_x1) area_x1 = snap.bx1;
    for (int k = 0; k < snap.slot_cnt; ++k) {
        if (snap.slots[k].x1 > area_x1) area_x1 = snap.slots[k].x1;
    }

    if (x > area_x1 + 48) {
        /* 右侧参数/第三层微调区域：发 RAW_KEY_RIGHT，避免误点右栏直接退出回拍摄界面 */
        send_key_tap_now(RAW_KEY_RIGHT);
        return;
    }

    int delta = 0;
    int ok = belt_calc_delta(&snap, cur_idx, cnt, is_loop, y, &delta);
    {
        struct touch_trace_v64 rec = {0};
        rec.kind = 5;
        rec.raw_id = (uint32_t)kind;
        rec.mapped_id = (uint32_t)cur_idx;
        rec.point_x_arg = x;
        rec.point_y_arg = y;
        rec.out0 = (uint32_t)cnt;
        rec.out1 = (uint32_t)snap.slot_cnt;
        rec.selected_tab = (uint32_t)snap.center_y_mid;
        rec.highlighted = ok ? delta : -99;
        rec.tab = (uint32_t)belt;
        rec.reserved = (uint32_t)((snap.slot_h & 0xffffu) | ((uint32_t)(snap.by0 & 0xffffu) << 16));
        touch_trace_record(&rec);
    }
    if (!ok) return;

    if (delta == 0) {
        send_key_tap_now(RAW_KEY_CENTER);
        return;
    }

    uint32_t key = (delta < 0) ? RAW_KEY_UP : RAW_KEY_DOWN;
    int steps = (delta < 0) ? -delta : delta;
    if (steps > 4) steps = 4;
    g_nav_belt_instant = 1u;
    __sync_synchronize();
    for (int s = 0; s < steps; ++s) {
        int prev = read_belt_state(belt, kind, 0, 0, 0);
        send_key_tap_now(key);
        int now = prev;
        for (int w = 0; w < 45; ++w) {
            (void)usleep(3000u);
            now = read_belt_state(belt, kind, 0, 0, 0);
            if (now != prev) break;
        }
        if (now == prev) break;
    }
    g_nav_belt_instant = 0u;
    __sync_synchronize();
}

/* 处理 Fn 二级设置页（含 Belt 列表页与 CustomZebra 等定制面板）点击 */
static void handle_fn_subview_tap(int32_t x, int32_t y, int is_fn_sub)
{
    if (y >= 426 && (x <= 240 || x >= 440)) {
        if (is_fn_sub) {
            /* Fn 子设置页优先用 RAW_KEY_FN 返回上一级 Fn 网格，避免直接退出到拍摄界面 */
            send_key_tap_now(RAW_KEY_FN);
            for (int w = 0; w < 15; ++w) {
                (void)usleep(10000u);
                if (g_nav_fn_open || !g_nav_fn_subview || is_shooting_view()) break;
            }
            if (g_nav_fn_subview && !g_nav_fn_open && !is_shooting_view()) {
                send_key_tap_now(RAW_KEY_MENU);
            }
        } else {
            send_key_tap_now(RAW_KEY_MENU);
        }
        return;
    }

    if (g_nav_belt_open && g_nav_cur_belt) {
        handle_belt_tap(x, y);
        return;
    }

    /* 兜底（如 ViewCustomZebra 等非 Belt 定制左栏面板）：上/下移动焦点，仅正中确认，右侧切档 */
    if (x < 220) {
        if (y < 195) send_key_tap_now(RAW_KEY_UP);
        else if (y > 280) send_key_tap_now(RAW_KEY_DOWN);
        else send_key_tap_now(RAW_KEY_CENTER);
    } else {
        send_key_tap_now(RAW_KEY_RIGHT);
    }
}

/* ======================== 照片回放触摸增强模块 ======================== */

/* 采集 PAS_Index 缩略图网格列数(stepNum)、行数(lineNum)与屏幕像素容器框 */
static void pb_capture_index_snapshot(void *idx)
{
    if (!idx) return;
    g_pb_cur_index = idx;
    const uint8_t *grid = (const uint8_t *)idx + 0x2f8u;
    int32_t cols = *(volatile int32_t *)(grid + 0x318u);
    int32_t rows = *(volatile int32_t *)(grid + 0x31cu);
    if (cols >= 2 && cols <= 6) g_pb_index_cols = cols;
    if (rows >= 2 && rows <= 6) g_pb_index_rows = rows;
    int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    if (widget_get_screen_rect((void *)grid, &x0, &y0, &x1, &y1) &&
        x0 >= 50 && x0 <= 160 && (x1 - x0) >= 360 && (y1 - y0) >= 220) {
        g_pb_ix0 = x0;
        g_pb_iy0 = y0;
        g_pb_ix1 = x1;
        g_pb_iy1 = y1;
    }
}

static int my_pas_index_scroll(void *idx, int mode, int dir, int step)
{
    int rc = g_orig_pas_index_scroll ? g_orig_pas_index_scroll(idx, mode, dir, step) : 0;
    pb_capture_index_snapshot(idx);
    return rc;
}

static void my_pas_index_update(void *idx, int flag)
{
    if (g_orig_pas_index_update) g_orig_pas_index_update(idx, flag);
    pb_capture_index_snapshot(idx);
    pb_ensure_tp_raw_enabled();
}

static void my_hlt_get_pos(void *mgr, int view_id, uint32_t *out_grp, uint32_t *out_hlt)
{
    if (g_orig_hlt_get_pos) g_orig_hlt_get_pos(mgr, view_id, out_grp, out_hlt);
    if (!mgr || !out_hlt) return;
    uint32_t pm = pb_classify_vid(view_id);
    if (pm == PB_MODE_NONE) pm = pb_current_mode();
    if (pm == PB_MODE_INDEX) {
        g_pb_hlt_mgr = mgr;
        g_pb_hlt_vid = view_id;
        if (out_grp && *out_grp <= 16u) {
            g_pb_index_grp = (int32_t)*out_grp;
            if (g_pb_index_grid_grp < 0) g_pb_index_grid_grp = (int32_t)*out_grp;
        }
        if (*out_hlt <= 64u) g_pb_index_hlt = (int32_t)*out_hlt;
    } else if (pm == PB_MODE_DELETE) {
        g_pb_del_hlt_mgr = mgr;
        g_pb_del_hlt_vid = view_id;
        if (*out_hlt <= 8u) g_pb_del_hlt = (int32_t)*out_hlt;
    }
}

static void pb_capture_2way_snapshot(void *btn, int focus)
{
    if (!btn) return;
    g_pb_2way_widget = btn;
    g_pb_2way_focus = focus;
    int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    if (widget_get_screen_rect(btn, &x0, &y0, &x1, &y1) &&
        (x1 - x0) >= 80 && (y1 - y0) >= 48) {
        g_pb_2way_x0 = x0;
        g_pb_2way_y0 = y0;
        g_pb_2way_x1 = x1;
        g_pb_2way_y1 = y1;
    }
}

static void my_2way_focus_down(void *btn)
{
    if (g_orig_2way_focus_down) g_orig_2way_focus_down(btn);
    pb_capture_2way_snapshot(btn, 1);
}

static void my_2way_focus_up(void *btn)
{
    if (g_orig_2way_focus_up) g_orig_2way_focus_up(btn);
    pb_capture_2way_snapshot(btn, 0);
}

/* 同步查询 HighlightManager 获取最新组号 (grp) 与高亮序号 (hlt) */
static void pb_sync_index_hlt(void)
{
    if (g_pb_hlt_mgr && g_pb_hlt_vid >= 0 && g_orig_hlt_get_pos) {
        uint32_t grp = 0xffffffffu, cur_h = 0xffffffffu;
        g_orig_hlt_get_pos(g_pb_hlt_mgr, g_pb_hlt_vid, &grp, &cur_h);
        if (grp <= 16u) {
            g_pb_index_grp = (int32_t)grp;
            if (g_pb_index_grid_grp < 0) g_pb_index_grid_grp = (int32_t)grp;
        }
        if (cur_h <= 64u) g_pb_index_hlt = (int32_t)cur_h;
    }
}

/* 判断多图缩略图当前焦点是否位于左侧竖条（实时结合 HighlightManager 组号与软状态） */
static int pb_index_is_in_sidebar(void)
{
    pb_sync_index_hlt();
    if (g_pb_index_grid_grp >= 0 && g_pb_index_grp >= 0) {
        int in_sb = (g_pb_index_grp != g_pb_index_grid_grp) ? 1 : 0;
        g_pb_index_in_sidebar = in_sb;
        return in_sb;
    }
    return g_pb_index_in_sidebar ? 1 : 0;
}

/* 读取多图缩略图当前高亮的屏内格子序号 (0 .. cols*rows - 1) */
static int pb_read_index_disp_no(int cols, int rows)
{
    pb_sync_index_hlt();
    int32_t hlt = g_pb_index_hlt;
    void *idx = g_pb_cur_index;
    if (idx && hlt >= 0 && g_pas_index_hlt_to_disp) {
        int disp = g_pas_index_hlt_to_disp(idx, (uint32_t)hlt);
        if (disp >= 0 && disp < cols * rows) return disp;
    }
    if (hlt >= 0 && hlt < cols * rows) return (int)hlt;
    return -1;
}

/* 将多图缩略图焦点可靠切入左侧竖条（自动跳过中间列，检测到组号切入左栏立即停止） */
static void pb_index_enter_sidebar(int cols, int rows)
{
    if (pb_index_is_in_sidebar()) return;
    int32_t grid_grp = (g_pb_index_grid_grp >= 0) ? g_pb_index_grid_grp : g_pb_index_grp;
    int cur_disp = pb_read_index_disp_no(cols, rows);
    int cur_col = (cur_disp >= 0) ? (cur_disp % cols) : (cols - 1);
    for (int s = 0; s <= cur_col && s <= cols; ++s) {
        send_key_tap_now(RAW_KEY_LEFT);
        for (int w = 0; w < 20; ++w) {
            (void)usleep(2000u);
            pb_sync_index_hlt();
            if (grid_grp >= 0 && g_pb_index_grp >= 0 && g_pb_index_grp != grid_grp) {
                g_pb_index_in_sidebar = 1;
                return;
            }
        }
    }
    g_pb_index_in_sidebar = 1;
}

/* 处理多图缩略图与批量勾选索引 (INDEX_PLAYBACK / *_SELECTED4INDEX) 点击：
 * 严格贴合索尼 A7R3 缩略图界面：左侧竖条(顶部^^上一组 / 中部日期视图 / 底部vv下一组) + 右侧 3x3/5x5 缩略图网格 + 底部信息栏 */
static void handle_pb_index_tap(int32_t x, int32_t y)
{
    int32_t ix0 = g_pb_ix0, iy0 = g_pb_iy0, ix1 = g_pb_ix1, iy1 = g_pb_iy1;
    if (ix0 < 50 || ix0 > 160 || ix1 - ix0 < 360 || iy1 - iy0 < 220) {
        ix0 = 72; iy0 = 50; ix1 = 616; iy1 = 420;
    }
    int cols = (g_pb_index_cols >= 2 && g_pb_index_cols <= 6) ? g_pb_index_cols : 3;
    int rows = (g_pb_index_rows >= 2 && g_pb_index_rows <= 6) ? g_pb_index_rows : 3;

    /* 底部提示栏 (y >= iy1 + 16)：左下打开/确认(CENTER)、正中菜单/执行(MENU)；严禁右下角触摸删除防误删 */
    if (y >= iy1 + 16 && y >= 432) {
        if (x <= 220) send_key_tap_now(RAW_KEY_CENTER);
        else if (x <= 450) send_key_tap_now(RAW_KEY_MENU);
        return;
    }

    /* 左侧竖条（^^ 上一组箭头 / 中部日历切换视图 / vv 下一组箭头）：
     * 点顶部 ^^ 一步切入左栏并立刻发 UP 切到上一组；点底部 vv 一步切入左栏并立刻发 DOWN 切到下一组！ */
    if (x < ix0 - 4 && y >= 20 && y < iy1 + 16) {
        int32_t bar_h = iy1 - iy0;
        int32_t up_end = iy0 + bar_h / 3;
        int32_t dn_beg = iy0 + (bar_h * 2) / 3;
        int was_in = pb_index_is_in_sidebar();
        if (!was_in) {
            pb_index_enter_sidebar(cols, rows);
        }
        if (y < up_end) {
            send_key_tap_now(RAW_KEY_UP);
        } else if (y > dn_beg) {
            send_key_tap_now(RAW_KEY_DOWN);
        } else {
            send_key_tap_now(RAW_KEY_CENTER);
        }
        return;
    }
    if (y < iy0 - 12 || x > ix1 + 16) return;

    /* 若焦点先前停在左侧竖条，点回右侧缩略图前先按 RIGHT 切回网格并等待焦点同步 */
    if (pb_index_is_in_sidebar()) {
        g_pb_index_in_sidebar = 0;
        send_key_tap_now(RAW_KEY_RIGHT);
        for (int w = 0; w < 25; ++w) {
            (void)usleep(2000u);
            pb_sync_index_hlt();
            if (g_pb_index_grid_grp >= 0 && g_pb_index_grp == g_pb_index_grid_grp) break;
        }
    }

    int32_t cell_w = (ix1 - ix0) / cols;
    int32_t cell_h = (iy1 - iy0) / rows;
    if (cell_w < 30 || cell_h < 30) return;

    int dst_col = (x <= ix0) ? 0 : (x - ix0) / cell_w;
    int dst_row = (y <= iy0) ? 0 : (y - iy0) / cell_h;
    if (dst_col >= cols) dst_col = cols - 1;
    if (dst_row >= rows) dst_row = rows - 1;
    int dst_disp = dst_row * cols + dst_col;

    void *idx = g_pb_cur_index;
    if (idx && g_pas_index_disp_to_hlt) {
        int dst_hlt = g_pas_index_disp_to_hlt(idx, (uint32_t)dst_disp);
        if (dst_hlt < 0) return; /* 末尾空白无照片格，直接忽略 */
    }

    int cur_disp = pb_read_index_disp_no(cols, rows);
    if (cur_disp < 0) {
        /* 尚未捕获实时高亮序号时，直接打开当前已选中项，绝不盲目乱移 */
        send_key_tap_now(RAW_KEY_CENTER);
        return;
    }
    if (cur_disp == dst_disp) {
        send_key_tap_now(RAW_KEY_CENTER);
        return;
    }

    int cur_row = cur_disp / cols;
    int cur_col = cur_disp % cols;
    int dr = dst_row - cur_row;
    int dc = dst_col - cur_col;

    uint32_t vkey = (dr > 0) ? RAW_KEY_DOWN : RAW_KEY_UP;
    int vsteps = (dr > 0) ? dr : -dr;
    for (int s = 0; s < vsteps && s < rows; ++s) {
        int prev_hlt = g_pb_index_hlt;
        send_key_tap_now(vkey);
        for (int w = 0; w < 25; ++w) {
            (void)usleep(2000u);
            pb_sync_index_hlt();
            if (g_pb_index_hlt != prev_hlt) break;
        }
    }

    uint32_t hkey = (dc > 0) ? RAW_KEY_RIGHT : RAW_KEY_LEFT;
    int hsteps = (dc > 0) ? dc : -dc;
    for (int s = 0; s < hsteps && s < cols; ++s) {
        int prev_hlt = g_pb_index_hlt;
        send_key_tap_now(hkey);
        for (int w = 0; w < 25; ++w) {
            (void)usleep(2000u);
            pb_sync_index_hlt();
            if (g_pb_index_hlt != prev_hlt) break;
        }
    }

    /* 确认落到目标格（或无实时反馈）后立刻按 CENTER 直接进入全图界面 */
    int now_disp = pb_read_index_disp_no(cols, rows);
    if (now_disp < 0 || now_disp == dst_disp) {
        send_key_tap_now(RAW_KEY_CENTER);
    }
}

/* 整数开方（无 libm 依赖），精确计算两指欧氏距离 */
static uint32_t pb_isqrt(uint32_t v)
{
    uint32_t res = 0u;
    uint32_t bit = 1u << 30;
    while (bit > v) bit >>= 2;
    while (bit != 0u) {
        if (v >= res + bit) {
            v -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return res;
}

static uint32_t pb_dist2(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    int32_t dx = x1 - x0;
    int32_t dy = y1 - y0;
    return (uint32_t)(dx * dx + dy * dy);
}

/* 干净释放已透传给原厂的单指按压态：
 * cancel_tap=1（单张回放转滑动/转双指）：将 UP 发在顶部安全非按钮点 (10,10) 彻底作废单击/双击判定；
 * cancel_tap=0（放大检焦态拖动转双指）：在最后坐标原地抬起，优雅停止平移且画面零跳动。 */
static void pb_orig_release_if_pressed(int cancel_tap)
{
    if (!g_pb_orig_pressed) return;
    g_pb_orig_pressed = 0;
    if (!g_orig_input_servant) return;
    int32_t rx = cancel_tap ? 10 : g_pb_last_x;
    int32_t ry = cancel_tap ? 10 : g_pb_last_y;
    uint32_t up_evt[6] = {
        RAW_TOUCH_EVENT,
        (((uint32_t)(uint16_t)rx) << 16) | ((uint32_t)(uint16_t)ry),
        RAW_TOUCH_UP,
        0u, 0u, 0u
    };
    (void)g_orig_input_servant(up_evt);
}

/* 维护双指触控槽位（全程纯欧氏距离最近邻匹配，彻底免疫 A7R3 MOVE 时 input[3] 恒为 0x80000001 的硬件特性） */
static int pb_mt_update(int32_t x, int32_t y, uint32_t st, uint32_t now_ms, int *out_was_cool)
{
    for (int i = 0; i < 2; ++i) {
        if (g_mt_pts[i].active && now_ms >= g_mt_pts[i].last_ms &&
            (now_ms - g_mt_pts[i].last_ms) > 450u) {
            g_mt_pts[i].active = 0;
        }
    }
    /* 若旧槽位已全部自然超时离屏，必须在录入新 DOWN 前清除冷却锁，彻底杜绝丢 UP 导致的单指永久死锁！ */
    if (!g_mt_pts[0].active && !g_mt_pts[1].active) {
        g_mt_pinch_active = 0;
        g_mt_pinch_cooldown = 0;
        g_mt_seen_zoom = 0;
        g_mt_zoom_sent = 0;
        g_mt_anchor_dist = 0;
        g_mt_start_ms = 0;
        g_mt_last_step_ms = 0;
    }
    if (out_was_cool) *out_was_cool = g_mt_pinch_cooldown;

    if (st == RAW_TOUCH_DOWN) {
        int slot = -1;
        /* 若驱动重复上报近距离同指 DOWN，覆盖原槽 */
        for (int i = 0; i < 2; ++i) {
            if (g_mt_pts[i].active &&
                pb_dist2(g_mt_pts[i].x, g_mt_pts[i].y, x, y) <= 32u * 32u) {
                slot = i;
                break;
            }
        }
        if (slot < 0) {
            for (int i = 0; i < 2; ++i) {
                if (!g_mt_pts[i].active) {
                    slot = i;
                    break;
                }
            }
        }
        if (slot < 0) {
            uint32_t d0 = pb_dist2(g_mt_pts[0].x, g_mt_pts[0].y, x, y);
            uint32_t d1 = pb_dist2(g_mt_pts[1].x, g_mt_pts[1].y, x, y);
            slot = (d0 <= d1) ? 0 : 1;
        }
        g_mt_pts[slot].active = 1;
        g_mt_pts[slot].x = x;
        g_mt_pts[slot].y = y;
        g_mt_pts[slot].last_ms = now_ms;
    } else if (st == RAW_TOUCH_MOVE) {
        int a0 = g_mt_pts[0].active;
        int a1 = g_mt_pts[1].active;
        if (a0 && a1) {
            uint32_t d0 = pb_dist2(g_mt_pts[0].x, g_mt_pts[0].y, x, y);
            uint32_t d1 = pb_dist2(g_mt_pts[1].x, g_mt_pts[1].y, x, y);
            int slot = (d0 <= d1) ? 0 : 1;
            g_mt_pts[slot].x = x;
            g_mt_pts[slot].y = y;
            g_mt_pts[slot].last_ms = now_ms;
        } else if (a0 || a1) {
            int only = a0 ? 0 : 1;
            g_mt_pts[only].x = x;
            g_mt_pts[only].y = y;
            g_mt_pts[only].last_ms = now_ms;
        }
    } else if (st == RAW_TOUCH_UP) {
        int a0 = g_mt_pts[0].active;
        int a1 = g_mt_pts[1].active;
        if (a0 && a1) {
            uint32_t d0 = pb_dist2(g_mt_pts[0].x, g_mt_pts[0].y, x, y);
            uint32_t d1 = pb_dist2(g_mt_pts[1].x, g_mt_pts[1].y, x, y);
            int slot = (d0 <= d1) ? 0 : 1;
            g_mt_pts[slot].active = 0;
        } else if (a0) {
            g_mt_pts[0].active = 0;
        } else if (a1) {
            g_mt_pts[1].active = 0;
        }
    }

    int cnt = (g_mt_pts[0].active ? 1 : 0) + (g_mt_pts[1].active ? 1 : 0);
    if (cnt < 2) {
        g_mt_pinch_active = 0;
    }
    if (cnt == 0) {
        g_mt_pinch_cooldown = 0;
        g_mt_seen_zoom = 0;
        g_mt_zoom_sent = 0;
        g_mt_anchor_dist = 0;
        g_mt_start_ms = 0;
        g_mt_last_step_ms = 0;
    }
    return cnt;
}

/* 统一处理照片/视频回放触摸手势与零阻塞双指捏合缩放（单张与放大态支持双指缩放，放大态单指 100% 透传原厂） */
static uint32_t handle_pb_touch(const uint32_t *input, uint32_t pb_mode)
{
    /* 安全红线：删除/执行确认弹窗 (@V028 等) 彻底禁止触摸，强制只能使用机身物理按键确认，严防误删 */
    if (pb_mode == PB_MODE_DELETE) {
        pb_reset_gesture();
        return 0;
    }

    int32_t x = touch_point_x(input[1]);
    int32_t y = touch_point_y(input[1]);
    uint32_t st = input[2];

    /* 1. 单张回放 (@V0AF) 与放大检焦态 (@V0D3)：运行零阻塞、纯最近邻双指捏合缩放引擎 */
    if (pb_mode == PB_MODE_SINGLE || pb_mode == PB_MODE_ZOOM) {
        uint32_t now_ms = elapsed_ms();
        int was_cool = 0;
        int cnt = pb_mt_update(x, y, st, now_ms, &was_cool);

        if (cnt == 2) {
            int32_t dist = (int32_t)pb_isqrt(
                pb_dist2(g_mt_pts[0].x, g_mt_pts[0].y, g_mt_pts[1].x, g_mt_pts[1].y));

            if (!g_mt_pinch_active) {
                /* 第 2 指刚刚落下：立刻干净释放原厂单指状态，锁定双指缩放模式 */
                pb_orig_release_if_pressed(pb_mode == PB_MODE_SINGLE ? 1 : 0);
                g_pb_active = 0;
                g_pb_swiped = 0;
                g_pb_moved = 0;
                g_mt_pinch_active = 1;
                g_mt_pinch_cooldown = 1;
                g_mt_anchor_dist = dist;
                g_mt_start_ms = now_ms;
                g_mt_last_step_ms = 0;
                if (pb_mode == PB_MODE_ZOOM) g_mt_seen_zoom = 1;
                return 0;
            }

            if (dist < 24) return 0; /* 两指过于贴近时暂停计算，防交叉误判 */

            uint32_t cur_mode = pb_current_mode();
            if (cur_mode == PB_MODE_NONE) cur_mode = pb_mode;
            if (cur_mode == PB_MODE_ZOOM) g_mt_seen_zoom = 1;

            int32_t delta = dist - g_mt_anchor_dist;
            uint32_t since_step = (g_mt_last_step_ms != 0u && now_ms >= g_mt_last_step_ms)
                                      ? (now_ms - g_mt_last_step_ms)
                                      : 9999u;

            if (cur_mode == PB_MODE_SINGLE) {
                if (delta >= 12 && since_step >= 60u) {
                    /* 单张照片双指分开：12px 瞬启，0ms 无阻塞直发 0x150a0530u 秒切入 @V0D3 */
                    if (!pb_is_current_single_movie()) {
                        g_mt_anchor_dist = dist;
                        g_mt_last_step_ms = now_ms;
                        g_mt_seen_zoom = 1;
                        send_key_tap_now(RAW_KEY_ZOOM_IN);
                    }
                } else if (delta <= -46 && !g_mt_seen_zoom && !g_mt_zoom_sent &&
                           now_ms >= g_mt_start_ms + 45u) {
                    /* 单张全图（非放大退回）双指捏合 -> 轻松收进多图缩略图 @V05A */
                    g_mt_zoom_sent = 1;
                    g_mt_anchor_dist = dist;
                    g_mt_last_step_ms = now_ms;
                    send_key_tap_now(RAW_KEY_ZOOM_OUT);
                }
            } else if (cur_mode == PB_MODE_ZOOM) {
                /* 极速跟手步进：每变化 10px 即推进 1 档（放大 18ms / 缩小 24ms 高频零阻塞节拍），
                 * 一把撑开即可高速连放，一把捏合即可一口气快速缩回 1.0x 全图并由铁闸稳停！ */
                const int32_t step_px = 10;

                if (delta >= step_px && since_step >= 18u) {
                    g_mt_anchor_dist += step_px;
                    if (g_mt_anchor_dist < dist - step_px * 2) {
                        g_mt_anchor_dist = dist - step_px * 2;
                    }
                    g_mt_last_step_ms = now_ms;
                    send_key_tap_now(RAW_KEY_ZOOM_IN);
                } else if (delta <= -step_px && since_step >= 24u) {
                    g_mt_anchor_dist -= step_px;
                    if (g_mt_anchor_dist > dist + step_px * 2) {
                        g_mt_anchor_dist = dist + step_px * 2;
                    }
                    g_mt_last_step_ms = now_ms;
                    send_key_tap_now(RAW_KEY_ZOOM_OUT);
                }
            }
            return 0;
        }

        /* 双指松开第 1 根手指后冷却锁定：吞掉残留单指抖动与最后抬指，防松手画面乱飘 */
        if (was_cool || g_mt_pinch_cooldown) {
            g_pb_active = 0;
            g_pb_swiped = 0;
            g_pb_moved = 0;
            pb_orig_release_if_pressed(0);
            return 0;
        }

        /* 放大检焦态纯单指：100% 零延迟原样透传给原厂（60fps 丝滑拖动平移 + 双击退出） */
        if (pb_mode == PB_MODE_ZOOM) {
            g_pb_last_x = x;
            g_pb_last_y = y;
            if (st == RAW_TOUCH_DOWN) g_pb_orig_pressed = 1;
            else if (st == RAW_TOUCH_UP) g_pb_orig_pressed = 0;
            return g_orig_input_servant ? g_orig_input_servant(input) : 0;
        }
    }

    if (st == RAW_TOUCH_DOWN) {
        /* 若已有手指按下（偶发多指碰屏），忽略第 2 指 DOWN 防单指锚点跳飞 */
        if (g_pb_active) return 0;
        for (int i = 0; i < 6; ++i) g_pb_down_evt[i] = input[i];
        g_pb_active = 1;
        g_pb_swiped = 0;
        g_pb_moved = 0;
        g_pb_orig_pressed = 0;
        g_pb_down_x = g_pb_anchor_x = g_pb_last_x = x;
        g_pb_down_y = g_pb_anchor_y = g_pb_last_y = y;

        /* 单张回放中央主体区按下时立即透传 DOWN 给原厂，100% 保真原厂定点双击放大手感；
         * 避开左右翻图边缘与底部中央热区（不再提供触摸删除热区） */
        if (pb_mode == PB_MODE_SINGLE &&
            x > 82 && x < 558 &&
            !(x >= 180 && x <= 460 && y >= 390) &&
            g_orig_input_servant) {
            g_pb_orig_pressed = 1;
            return g_orig_input_servant(input);
        }
        return 0;
    }

    if (st == RAW_TOUCH_MOVE && g_pb_active) {
        /* 仅过滤极端异常单帧跳变 (>280px)，放行正常单指快速甩滑翻图 */
        int32_t step_dx = x - g_pb_last_x;
        int32_t step_dy = y - g_pb_last_y;
        if (step_dx < 0) step_dx = -step_dx;
        if (step_dy < 0) step_dy = -step_dy;
        if (step_dx > 280 || step_dy > 280) return 0;

        g_pb_last_x = x;
        g_pb_last_y = y;
        int32_t total_dx = x - g_pb_down_x;
        int32_t total_dy = y - g_pb_down_y;
        int32_t abs_tdx = (total_dx < 0) ? -total_dx : total_dx;
        int32_t abs_tdy = (total_dy < 0) ? -total_dy : total_dy;
        if (abs_tdx >= 28 || abs_tdy >= 28) {
            g_pb_moved = 1;
            /* 一旦判定为滑动，立刻作废已透传给原厂的中央 DOWN，杜绝快滑翻图误触发双击放大 */
            pb_orig_release_if_pressed(1);
        }

        int32_t dx = x - g_pb_anchor_x;
        int32_t dy = y - g_pb_anchor_y;
        int32_t adx = (dx < 0) ? -dx : dx;
        int32_t ady = (dy < 0) ? -dy : dy;

        if (pb_mode == PB_MODE_SINGLE) {
            if (!g_pb_swiped && adx >= 40 && adx >= ady) {
                /* 手机相册逻辑：40px 轻滑即切且 45° 内自然斜滑全兼容，严格一滑一图绝不滑飞 */
                pb_orig_release_if_pressed(1);
                send_key_tap_now(dx < 0 ? RAW_KEY_RIGHT : RAW_KEY_LEFT);
                g_pb_swiped = 1;
                g_pb_anchor_x = x;
                g_pb_anchor_y = y;
            } else if (!g_pb_swiped && ady >= 56 && ady > adx) {
                pb_orig_release_if_pressed(1);
                g_pb_swiped = 1;
                g_pb_anchor_x = x;
                g_pb_anchor_y = y;
                if (dy < 0) {
                    /* 上滑切换 DISP 信息/直方图/纯净画面 */
                    send_key_tap_now(RAW_KEY_UP);
                } else {
                    /* 下滑进入多图缩略图索引（官方全通用逻辑缩小事件 0x150a0540u） */
                    send_key_tap_now(RAW_KEY_ZOOM_OUT);
                }
            }
        } else if (pb_mode == PB_MODE_INDEX) {
            if (!g_pb_swiped && ady >= 56 && ady * 5 >= adx * 6) {
                /* 缩略图上下滑动一整页翻页（左侧栏内则上下切换上一组/下一组） */
                g_pb_swiped = 1;
                if (pb_index_is_in_sidebar()) {
                    send_key_tap_now(dy < 0 ? RAW_KEY_DOWN : RAW_KEY_UP);
                } else {
                    int rows = (g_pb_index_rows >= 2 && g_pb_index_rows <= 6) ? g_pb_index_rows : 3;
                    uint32_t pkey = (dy < 0) ? RAW_KEY_DOWN : RAW_KEY_UP;
                    for (int r = 0; r < rows; ++r) {
                        send_key_step(pkey, 18u);
                    }
                }
            } else if (!g_pb_swiped && adx >= 64 && adx * 5 >= ady * 6) {
                g_pb_swiped = 1;
                send_key_tap_now(dx < 0 ? RAW_KEY_RIGHT : RAW_KEY_LEFT);
            }
        } else if (pb_mode == PB_MODE_MOVIE) {
            if (!g_pb_swiped && adx >= 52 && adx * 5 >= ady * 6) {
                /* 视频回放左右滑：快退 / 快进（暂停时逐帧前后） */
                g_pb_swiped = 1;
                send_key_tap_now(dx < 0 ? RAW_KEY_RIGHT : RAW_KEY_LEFT);
            } else if (!g_pb_swiped && ady >= 56 && ady * 5 >= adx * 6) {
                g_pb_swiped = 1;
                /* 视频回放上滑切换 DISP，下滑发官方 RAW_KEY_PLAY 停止返回单张回放 */
                send_key_tap_now(dy < 0 ? RAW_KEY_UP : RAW_KEY_PLAY);
            }
        } else if (pb_mode == PB_MODE_SINGLE_ACT) {
            if (!g_pb_swiped && adx >= 52 && adx * 5 >= ady * 6) {
                g_pb_swiped = 1;
                send_key_tap_now(dx < 0 ? RAW_KEY_RIGHT : RAW_KEY_LEFT);
            } else if (!g_pb_swiped && ady >= 56 && ady * 5 >= adx * 6) {
                g_pb_swiped = 1;
                send_key_tap_now(dy < 0 ? RAW_KEY_UP : RAW_KEY_DOWN);
            }
        } else if (pb_mode == PB_MODE_GROUP_SEL) {
            if (!g_pb_swiped && ady >= 52 && ady * 5 >= adx * 6) {
                g_pb_swiped = 1;
                send_key_tap_now(dy < 0 ? RAW_KEY_DOWN : RAW_KEY_UP);
            } else if (!g_pb_swiped && adx >= 56 && adx * 5 >= ady * 6) {
                g_pb_swiped = 1;
                send_key_tap_now(dx < 0 ? RAW_KEY_RIGHT : RAW_KEY_LEFT);
            }
        }
        return 0;
    }

    if (st == RAW_TOUCH_UP && g_pb_active) {
        int was_swiped = g_pb_swiped;
        int was_moved = g_pb_moved;
        int was_orig_pressed = g_pb_orig_pressed;
        int32_t dx0 = g_pb_down_x;
        int32_t dy0 = g_pb_down_y;
        pb_reset_gesture();

        if (was_swiped || was_moved) {
            if (was_orig_pressed && g_orig_input_servant) {
                uint32_t up_evt[6] = {RAW_TOUCH_EVENT, (10u << 16) | 10u, RAW_TOUCH_UP, 0u, 0u, 0u};
                (void)g_orig_input_servant(up_evt);
            }
            return 0;
        }

        if (pb_mode == PB_MODE_SINGLE) {
            if (dx0 >= 180 && dx0 <= 460 && dy0 >= 390) {
                /* 底部中央热区 -> 播放当前视频 / 展开连拍组 (CENTER) */
                send_key_tap_now(RAW_KEY_CENTER);
                return 0;
            }
            if (dx0 <= 82 && dy0 >= 68 && dy0 <= 408) {
                /* 左侧边缘轻点 -> 上一张 */
                send_key_tap_now(RAW_KEY_LEFT);
                return 0;
            }
            if (dx0 >= 558 && dy0 >= 68 && dy0 <= 408) {
                /* 右侧边缘轻点 -> 下一张 */
                send_key_tap_now(RAW_KEY_RIGHT);
                return 0;
            }
            /* 视频封面正中央播放图标区 (200..440, 130..350)：检测到当前为视频时一点即播！ */
            if (dx0 >= 200 && dx0 <= 440 && dy0 >= 130 && dy0 <= 350 &&
                pb_is_current_single_movie()) {
                if (was_orig_pressed && g_orig_input_servant) {
                    uint32_t up_evt[6] = {RAW_TOUCH_EVENT, (10u << 16) | 10u, RAW_TOUCH_UP, 0u, 0u, 0u};
                    (void)g_orig_input_servant(up_evt);
                }
                send_key_tap_now(RAW_KEY_CENTER);
                return 0;
            }
            /* 静态照片中央主体区域轻点/双击：DOWN 已实时透传，此时直接透传 UP，100% 原厂原生双击手感 */
            if (g_orig_input_servant) {
                if (!was_orig_pressed) (void)g_orig_input_servant(g_pb_down_evt);
                return g_orig_input_servant(input);
            }
            return 0;
        } else if (pb_mode == PB_MODE_INDEX) {
            handle_pb_index_tap(dx0, dy0);
            return 0;
        } else if (pb_mode == PB_MODE_MOVIE) {
            /* 严格贴合索尼官方视频回放控制条：
             * 左下角=音量条(DOWN)，右下角=停止返回(PLAY)，左/右边缘=快退/快进，中央=播放/暂停 */
            if (dx0 >= 520 && dy0 >= 408) send_key_tap_now(RAW_KEY_PLAY);
            else if (dx0 <= 140 && dy0 >= 408) send_key_tap_now(RAW_KEY_DOWN);
            else if (dx0 <= 82) send_key_tap_now(RAW_KEY_LEFT);
            else if (dx0 >= 558) send_key_tap_now(RAW_KEY_RIGHT);
            else send_key_tap_now(RAW_KEY_CENTER);
            return 0;
        } else if (pb_mode == PB_MODE_SINGLE_ACT) {
            /* 单张旋转/评级/批量单张选择：底部左右角 MENU 返回，左右边缘切图，中央 CENTER 执行 */
            if (dy0 >= 416 && (dx0 <= 160 || dx0 >= 480)) send_key_tap_now(RAW_KEY_MENU);
            else if (dx0 <= 82) send_key_tap_now(RAW_KEY_LEFT);
            else if (dx0 >= 558) send_key_tap_now(RAW_KEY_RIGHT);
            else send_key_tap_now(RAW_KEY_CENTER);
            return 0;
        } else if (pb_mode == PB_MODE_GROUP_SEL) {
            /* 日期/文件夹筛选：底部或右侧边缘 MENU 取消，上/下半区切换项，中部确认 */
            if (dy0 >= 420 || dx0 >= 540) send_key_tap_now(RAW_KEY_MENU);
            else if (dy0 < 170) send_key_tap_now(RAW_KEY_UP);
            else if (dy0 > 310) send_key_tap_now(RAW_KEY_DOWN);
            else send_key_tap_now(RAW_KEY_CENTER);
            return 0;
        }
    }
    return 0;
}

/* 禁用菜单区滑动翻页/滚动手势，仅记录大幅位移用于防误触点击 */
static void handle_touch_move(int32_t x, int32_t y)
{
    int32_t dx = x - g_tg_down_x;
    int32_t dy = y - g_tg_down_y;
    int32_t adx = dx < 0 ? -dx : dx;
    int32_t ady = dy < 0 ? -dy : dy;

    if (adx >= 38 || ady >= 38) g_tg_moved = 1;
}

static uint32_t my_input_servant(const uint32_t *input)
{
    if (input) {
        struct touch_trace_v64 record = {0};
        record.kind = 1;
        record.raw_id = input[0];
        record.point_x_arg = touch_point_x(input[1]);
        record.point_y_arg = touch_point_y(input[1]);
        record.raw_status = input[2];
        record.out0 = input[3];
        record.menu_state = g_touch_last_menu_state;
        touch_trace_record(&record);

        if (input[0] == RAW_TOUCH_EVENT) {
            g_last_raw_touch_ms = elapsed_ms();
            g_tp150c_pressed = 0;
            g_tp150c_pending = 0;
        }

        /* 实机实证：@V05A 多图缩略图或偶发切回 @V0AF 单张后，可能停发 0x11013001 仅上报 256x256 坐标的 0x150c0000；
         * 对缩略图/视频等非原生触控视图立即响应 0x150c0000；
         * 对 @V0AF 单张采用 25ms 延迟确认（确保不抢占早到 1ms 的 0x11013001，若确实停发则无缝兜底接管单指滑图！） */
        if (input[0] == RAW_TP_EVENT && nav_should_intercept() && !nav_has_menu_overlay()) {
            uint32_t pb_mode = pb_current_mode();
            if (pb_mode != PB_MODE_NONE && pb_mode != PB_MODE_ZOOM) {
                uint32_t now_ms = elapsed_ms();
                if (g_last_raw_touch_ms == 0u || now_ms < g_last_raw_touch_ms ||
                    (now_ms - g_last_raw_touch_ms) >= 120u) {
                    int32_t rx = record.point_x_arg;
                    int32_t ry = record.point_y_arg;
                    uint32_t raw_st = input[2];
                    if (rx == 0 && ry == 0 && raw_st == 0u) return 0;
                    int32_t sx = (rx * 640 + 128) >> 8;
                    int32_t sy = (ry * 480 + 128) >> 8;
                    if (sx < 0) sx = 0; else if (sx > 639) sx = 639;
                    if (sy < 0) sy = 0; else if (sy > 479) sy = 479;
                    uint32_t packed = (((uint32_t)(uint16_t)sx) << 16) | ((uint32_t)(uint16_t)sy);
                    if (pb_mode == PB_MODE_SINGLE) {
                        if (raw_st != 0u) {
                            if (!g_tp150c_pressed && !g_tp150c_pending) {
                                g_tp150c_pending = 1;
                                g_tp150c_pend_ms = now_ms;
                                g_tp150c_pend_evt[0] = RAW_TOUCH_EVENT;
                                g_tp150c_pend_evt[1] = packed;
                                g_tp150c_pend_evt[2] = RAW_TOUCH_DOWN;
                                g_tp150c_pend_evt[3] = g_tp150c_pend_evt[4] = g_tp150c_pend_evt[5] = 0u;
                                return 0;
                            }
                            if (g_tp150c_pending) {
                                if (now_ms >= g_tp150c_pend_ms && (now_ms - g_tp150c_pend_ms) < 25u) {
                                    return 0;
                                }
                                g_tp150c_pending = 0;
                                g_tp150c_pressed = 1;
                                (void)handle_pb_touch(g_tp150c_pend_evt, pb_mode);
                            }
                            uint32_t mv[6] = {RAW_TOUCH_EVENT, packed, RAW_TOUCH_MOVE, 0u, 0u, 0u};
                            return handle_pb_touch(mv, pb_mode);
                        } else {
                            if (g_tp150c_pending) {
                                g_tp150c_pending = 0;
                                if (now_ms >= g_tp150c_pend_ms && (now_ms - g_tp150c_pend_ms) >= 25u) {
                                    (void)handle_pb_touch(g_tp150c_pend_evt, pb_mode);
                                    uint32_t up[6] = {RAW_TOUCH_EVENT, packed, RAW_TOUCH_UP, 0u, 0u, 0u};
                                    return handle_pb_touch(up, pb_mode);
                                }
                                return 0;
                            }
                            if (!g_tp150c_pressed) return 0;
                            g_tp150c_pressed = 0;
                            uint32_t up[6] = {RAW_TOUCH_EVENT, packed, RAW_TOUCH_UP, 0u, 0u, 0u};
                            return handle_pb_touch(up, pb_mode);
                        }
                    }
                    uint32_t synth_st;
                    if (raw_st != 0u) {
                        if (!g_tp150c_pressed) {
                            g_tp150c_pressed = 1;
                            synth_st = RAW_TOUCH_DOWN;
                        } else {
                            synth_st = RAW_TOUCH_MOVE;
                        }
                    } else {
                        if (!g_tp150c_pressed) return 0;
                        g_tp150c_pressed = 0;
                        synth_st = RAW_TOUCH_UP;
                    }
                    uint32_t synth[6] = {RAW_TOUCH_EVENT, packed, synth_st, 0u, 0u, 0u};
                    return handle_pb_touch(synth, pb_mode);
                }
            }
            return g_orig_input_servant(input);
        }

        if (input[0] == RAW_TOUCH_EVENT && nav_should_intercept()) {
            /* 照片/视频回放态（含放大检焦态 PB_MODE_ZOOM）且无主菜单/Fn/弹窗叠加时，进入回放与双指缩放引擎 */
            if (!nav_has_menu_overlay()) {
                uint32_t pb_mode = pb_current_mode();
                if (pb_mode != PB_MODE_NONE) {
                    return handle_pb_touch(input, pb_mode);
                }
            }
            if (g_pb_active || g_mt_pts[0].active || g_mt_pts[1].active || g_mt_pinch_cooldown) {
                pb_reset_gesture();
            }

            int32_t x = record.point_x_arg;
            int32_t y = record.point_y_arg;
            uint32_t st = input[2];

            if (st == RAW_TOUCH_DOWN) {
                g_tg_active = 1;
                g_tg_down_x = x;
                g_tg_down_y = y;
                g_tg_moved = 0;
                g_tg_swiped = 0;
            } else if (st == RAW_TOUCH_MOVE && g_tg_active) {
                handle_touch_move(x, y);
            } else if (st == RAW_TOUCH_UP && g_tg_active) {
                g_tg_active = 0;
                if (!g_tg_moved && !g_tg_swiped) {
                    if (g_nav_mpop_open && g_nav_cur_mpop &&
                        *(volatile uint8_t *)((const uint8_t *)g_nav_cur_mpop + 0x630eu) == 0) {
                        g_nav_mpop_open = 0;
                        g_nav_cur_mpop = 0;
                    }
                    if (g_nav_popup_open) {
                        handle_popup_tap(g_tg_down_x, g_tg_down_y);
                    } else if (g_nav_mpop_open) {
                        handle_mpop_tap(g_tg_down_x, g_tg_down_y);
                    } else if (g_nav_menu_active) {
                        handle_menu_tap(g_tg_down_x, g_tg_down_y);
                    } else if (g_nav_fn_open) {
                        handle_fn_tap(g_tg_down_x, g_tg_down_y);
                    } else if (g_nav_fn_subview || g_nav_belt_open) {
                        handle_fn_subview_tap(g_tg_down_x, g_tg_down_y, g_nav_fn_subview ? 1 : 0);
                    } else {
                        handle_fn_subview_tap(g_tg_down_x, g_tg_down_y, 0);
                    }
                }
            }
            return 0;
        }
        if (input[0] == RAW_TOUCH_EVENT &&
            (g_pb_active || g_mt_pts[0].active || g_mt_pts[1].active || g_mt_pinch_cooldown)) {
            pb_reset_gesture();
        }
    }
    return g_orig_input_servant(input);
}

static uint32_t my_menu_selector(void *view, uint32_t *out0, uint32_t *out1)
{
    struct touch_trace_v64 record = {0};
    record.kind = 2;
    void *event = *(void **)((uint8_t *)view + 0x14);
    record.raw_id = event && g_touch_event_id ? g_touch_event_id(event) : 0;
    record.mapped_id = g_touch_mapped_id ? g_touch_mapped_id(view) : 0;
    record.menu_state = *(uint32_t *)((uint8_t *)view + 4);
    g_touch_last_menu_state = record.menu_state;
    uint32_t result = g_orig_menu_selector(view, out0, out1);
    record.out0 = out0 ? *out0 : 0xffffffffu;
    record.out1 = out1 ? *out1 : 0xffffffffu;
    record.reserved = result;
    touch_trace_record(&record);
    return result;
}

static void touch_probe_tab(void *tab)
{
    static void *last_tab;
    static int last_highlight = -999, last_selected = -999;
    if (!tab || !g_vu2_base) return;
    g_nav_cur_tab = tab;
    g_nav_menu_active = 1;
    g_nav_fn_open = 0;
    if (g_menu_view_name[0] == 0 && !g_nav_popup_open && !g_nav_fn_subview && !is_shooting_view() && g_cur_view[0] != 0) {
        for (int i = 0; i < 63 && g_cur_view[i]; ++i) {
            g_menu_view_name[i] = g_cur_view[i];
            g_menu_view_name[i + 1] = 0;
        }
    }
    __sync_fetch_and_add(&g_menu_tree_gen, 1);
    struct setting_node_s *root = *(struct setting_node_s **)((uint8_t *)tab + 0x181ac);
    int selected = root ? root->selected_sr : -1;
    int highlight = read_true_menu_row(tab, 0, 0);
    if (last_tab != tab || last_highlight != highlight || last_selected != selected) {
        last_tab = tab; last_highlight = highlight; last_selected = selected;
        struct touch_trace_v64 record = {0};
        record.kind = 3; record.tab = (uint32_t)tab;
        record.selected_tab = (uint32_t)selected; record.highlighted = highlight;
        record.menu_state = g_touch_last_menu_state;
        touch_trace_record(&record);
    }
}

static unsigned install_touch_probe(uint8_t *tramp)
{
    void *servant = dlsym(0, "snd_InfraInputEvent_to_InputServant");
    g_fn_callback_convert = (void (*)(int, const uint32_t *))dlsym(0, "_ZN12InputService16callback_convertEiP16_InfraInputEvent");
    g_touch_event_id = (uint32_t (*)(const void *))dlsym(0, "_ZNK5Event5getIdEv");
    g_touch_mapped_id = (uint32_t (*)(const void *))dlsym(0, "_ZNK8ViewBase10GetEventIdEv");
    if (!servant || !g_fn_callback_convert || !g_touch_event_id || !g_touch_mapped_id || !g_vu2_base) return 0;

    if (g_libobj_base) {
        g_grid_get_item = (void *(*)(void *, int))(g_libobj_base + 0x3d96c1u);
        g_grid_calc_idx = (int (*)(void *, int))(g_libobj_base + 0x3d8d43u);
        g_widget_world_clip = (int (*)(void *, float *, float *, float *, float *))(g_libobj_base + 0x5c9749u);
        g_grid_set_scroll_pos = (void (*)(void *, int, uint32_t, int))(g_libobj_base + 0x3d756du);
        g_grid_apply_pos = (void (*)(void *, int, uint32_t, int))(g_libobj_base + 0x3d9405u);
    }

    static const uint8_t selector_original[8] = {0x2d,0xe9,0xf0,0x41,0x00,0xaf,0x04,0x46};
    static const uint8_t open_popup_orig[8]   = {0x2d,0xe9,0xf0,0x43,0x2d,0xed,0x02,0x8b};
    static const uint8_t close_popup_orig[8]  = {0x2d,0xe9,0xf8,0x43,0x03,0x21,0x00,0xaf};
    static const uint8_t fn_update_orig[8]    = {0x2d,0xe9,0xf0,0x4f,0x87,0xb0,0x04,0x46};
    static const uint8_t row_draw_orig[8]     = {0x2d,0xe9,0xf0,0x4f,0x87,0xb0,0x00,0xaf};

    unsigned result = 0;
    if (hook_thumb8((void *)(g_vu2_base + 0x210b31u), selector_original,
                    my_menu_selector, (void **)&g_orig_menu_selector, tramp)) result |= 2;
    if (hook_thumb8((void *)(g_vu2_base + 0x53c8c5u), open_popup_orig,
                    my_open_popup, (void **)&g_orig_open_popup, tramp + 32)) result |= 4;
    if (hook_thumb8((void *)(g_vu2_base + 0x53b52du), close_popup_orig,
                    my_close_popup, (void **)&g_orig_close_popup, tramp + 64)) result |= 8;
    if (hook_thumb8((void *)(g_vu2_base + 0x555395u), fn_update_orig,
                    my_belt_fn_update, (void **)&g_orig_fn_update, tramp + 96)) result |= 16;
    if (hook_thumb8((void *)(g_vu2_base + 0x56e7c9u), row_draw_orig,
                    my_row_draw, (void **)&g_orig_row_draw, tramp + 128)) result |= 32;

    g_vu4_tramp = tramp + 160;
    ensure_vu4_fn_hook();

    /* 表驱动批量挂载 Belt(Zako/Wheel/Data) 与 PAS_MenuPopup 钩子 */
    struct vu2_sub_hook_s {
        uint32_t off;
        void *fn;
        void **orig;
        uint8_t exp[8];
    };
    const struct vu2_sub_hook_s sub_hooks[12] = {
        {0x590a79u, (void *)my_belt_zako_open,    (void **)&g_orig_belt_zako_open,    {0x2d,0xe9,0xf0,0x43,0x8b,0xb0,0x04,0x46}},
        {0x590c61u, (void *)my_belt_zako_update,  (void **)&g_orig_belt_zako_update,  {0x2d,0xe9,0xf0,0x43,0x89,0xb0,0x04,0x46}},
        {0x590809u, (void *)my_belt_zako_scroll,  (void **)&g_orig_belt_zako_scroll,  {0x2d,0xe9,0xf0,0x41,0x0c,0x46,0x00,0xaf}},
        {0x568885u, (void *)my_belt_wheel_open,   (void **)&g_orig_belt_wheel_open,   {0x2d,0xe9,0xf0,0x47,0x86,0xb0,0x04,0x46}},
        {0x568735u, (void *)my_belt_wheel_update, (void **)&g_orig_belt_wheel_update, {0x2d,0xe9,0xf0,0x47,0x86,0xb0,0x04,0x46}},
        {0x5689f5u, (void *)my_belt_wheel_scroll, (void **)&g_orig_belt_wheel_scroll, {0x2d,0xe9,0xf0,0x47,0x04,0x46,0x00,0xaf}},
        {0x5339ddu, (void *)my_belt_data_open,    (void **)&g_orig_belt_data_open,    {0x2d,0xe9,0xf0,0x41,0x84,0xb0,0x04,0x46}},
        {0x533acdu, (void *)my_belt_data_update,  (void **)&g_orig_belt_data_update,  {0x2d,0xe9,0xf0,0x41,0x82,0xb0,0x04,0x46}},
        {0x533be1u, (void *)my_belt_data_scroll,  (void **)&g_orig_belt_data_scroll,  {0x2d,0xe9,0xf0,0x41,0x0c,0x46,0x00,0xaf}},
        {0x552211u, (void *)my_mpop_open,         (void **)&g_orig_mpop_open,         {0x2d,0xe9,0xf0,0x41,0x2d,0xed,0x02,0x8b}},
        {0x5506adu, (void *)my_mpop_close,        (void **)&g_orig_mpop_close,        {0x2d,0xe9,0xf8,0x43,0x03,0x21,0x00,0xaf}},
        {0x55233du, (void *)my_mpop_move_hlt,     (void **)&g_orig_mpop_move_hlt,     {0xf8,0xb5,0x00,0xaf,0x04,0x46,0x0e,0x46}},
    };
    uint32_t belt_ok = 0, mpop_ok = 0;
    for (int i = 0; i < 12; ++i) {
        if (hook_thumb8((void *)(g_vu2_base + sub_hooks[i].off), sub_hooks[i].exp,
                        sub_hooks[i].fn, sub_hooks[i].orig, tramp + 192 + (uint32_t)i * 32u)) {
            if (i < 9) ++belt_ok;
            else ++mpop_ok;
        }
    }
    g_belt_hooks_ok = belt_ok;
    g_mpop_hooks_ok = mpop_ok;

    /* 绑定原厂全局 pViewManager 指针（实时读取顶层真实 ViewID，彻底防止弹窗关闭后视图名过期） */
    g_pview_mgr_ptr = (void * volatile *)dlsym(0, "pViewManager");
    if (!g_pview_mgr_ptr && g_libobj_base) {
        g_pview_mgr_ptr = (void * volatile *)(g_libobj_base + 0x12d4c04u);
    }

    /* 通过原厂 IdGenerator::Get 动态解析全部回放与拍摄视图官方整数 ID（彻底兼容 @V0xx 与 view/XXX） */
    g_idgen_get = (int (*)(const char *))dlsym(0, "_ZN11IdGenerator3GetEPKc");
    if (g_idgen_get) {
        g_vid_stlrec       = g_idgen_get("view/STLREC");
        g_vid_singlepb     = g_idgen_get("view/SINGLEPB");
        g_vid_singlepb4k   = g_idgen_get("view/SINGLEPB_4K");
        g_vid_panoramapb   = g_idgen_get("view/PANORAMAPB");
        g_vid_contpbgrp    = g_idgen_get("view/CONTPBGROUP");
        g_vid_zoompb       = g_idgen_get("view/ZOOM_PB");
        g_vid_indexpb      = g_idgen_get("view/INDEX_PLAYBACK");
        g_vid_del_sel_idx  = g_idgen_get("view/DELETE_SELECTED4INDEX");
        g_vid_prot_sel_idx = g_idgen_get("view/PROTECT_SELECTED4INDEX");
        g_vid_dpof_sel_idx = g_idgen_get("view/DPOF_SELECTED4INDEX");
        g_vid_send_sel_idx = g_idgen_get("view/SEND_SELECTED_4_INDEX");
        g_vid_send_sel_ftp = g_idgen_get("view/SENDSELECTED4INDEXFTP");
        g_vid_moviepb      = g_idgen_get("view/MOVIEPB");
        g_vid_demomovpb    = g_idgen_get("view/DEMO_MOVIE_PB");
        g_vid_movpreview   = g_idgen_get("view/MOVIEPREVIEW");
        g_vid_del_single   = g_idgen_get("view/DELETE_THIS4SINGLE");
        g_vid_del_index    = g_idgen_get("view/DELETE_THIS4INDEX");
        g_vid_del_conf     = g_idgen_get("view/DELETE_THISCONFIRM4INDEX");
        g_vid_del_all_sgl  = g_idgen_get("view/DELETE_ALL_IN4SINGLE");
        g_vid_prot_all     = g_idgen_get("view/PROTECT_ALL");
        g_vid_dpof_cancel  = g_idgen_get("view/DPOF_CANCEL_ALL");
        g_vid_exec_conf    = g_idgen_get("view/EXECUTECONFIRMDLG");
        g_vid_rotate       = g_idgen_get("view/ROTATE_IMAGE");
        g_vid_rating       = g_idgen_get("view/RATING");
        g_vid_del_sel_sgl  = g_idgen_get("view/DELETE_SELECTED4SINGLE");
        g_vid_prot_sel_sgl = g_idgen_get("view/PROTECT_SELECTED4SINGLE");
        g_vid_dpof_sel_sgl = g_idgen_get("view/DPOF_SELECTED4SINGLE");
        g_vid_send_sel_sgl = g_idgen_get("view/SEND_SELECTED_4_SINGLE");
        g_vid_grp_cal      = g_idgen_get("view/GROUP_SELECTION_CALENDAR");
        g_vid_grp_fld      = g_idgen_get("view/GROUP_SELECTION_FOLDER");
        g_vid_caution      = g_idgen_get("view/CAUTION");
    }

    /* 挂载照片回放控件（PAS_Index 缩略图 / HighlightManager 高亮 / PAS_2WayButton 确认框）钩子，
     * 全部 5 处均为严格 4 字节对齐入口，槽位 tramp + 608 .. 768（预算上限 832B，零冲突） */
    g_pas_index_hlt_to_disp = (int (*)(void *, uint32_t))(g_vu2_base + 0x54228du);
    g_pas_index_disp_to_hlt = (int (*)(void *, uint32_t))(g_vu2_base + 0x542339u);
    g_singlepb_get_content_type = (int (*)(void *))(g_vu2_base + 0x1f1a8du);
    const struct vu2_sub_hook_s pb_vu2_hooks[4] = {
        {0x542001u, (void *)my_pas_index_scroll, (void **)&g_orig_pas_index_scroll, {0x98,0xb5,0x04,0x46,0x08,0x46,0x00,0xaf}},
        {0x543a65u, (void *)my_pas_index_update, (void **)&g_orig_pas_index_update, {0xb0,0xb5,0x00,0xaf,0x05,0x46,0x0c,0x46}},
        {0x5799bdu, (void *)my_2way_focus_down,  (void **)&g_orig_2way_focus_down,  {0x2d,0xe9,0xf0,0x41,0x00,0xf5,0xb5,0x56}},
        {0x579a4du, (void *)my_2way_focus_up,    (void **)&g_orig_2way_focus_up,    {0x2d,0xe9,0xf0,0x41,0x00,0xf5,0xf5,0x58}},
    };
    uint32_t pb_ok = 0;
    for (int i = 0; i < 4; ++i) {
        if (hook_thumb8((void *)(g_vu2_base + pb_vu2_hooks[i].off), pb_vu2_hooks[i].exp,
                        pb_vu2_hooks[i].fn, pb_vu2_hooks[i].orig, tramp + 608 + (uint32_t)i * 32u)) {
            ++pb_ok;
        }
    }
    if (g_libobj_base) {
        static const uint8_t hlt_get_orig[8] = {0x80,0x69,0x49,0x01,0x80,0xb5,0x41,0x18};
        if (hook_thumb8((void *)(g_libobj_base + 0x3f7969u), hlt_get_orig,
                        (void *)my_hlt_get_pos, (void **)&g_orig_hlt_get_pos, tramp + 736u)) {
            ++pb_ok;
        }
    }
    g_pb_hooks_ok = pb_ok;

    g_orig_input_servant = (uint32_t (*)(const uint32_t *))servant;
    patch_got(g_libobj_base + 0x121c454u, my_input_servant);

    /* GOT 挂接 InfraTp::SetTpRawEvent (libObj.so GOT 0x0121b9e0)：
     * 彻底阻止 ModelTouchPanel 在进入 @V05A 缩略图 / @V073 视频回放时关闭 /dev/tp 原始触控事件！ */
    if (g_libobj_base) {
        void *fn_raw = dlsym(0, "_ZN7InfraTp13SetTpRawEventEb");
        void *fn_get = dlsym(0, "_ZN7InfraTp11GetInstanceEv");
        void *fn_rel = dlsym(0, "_ZN7InfraTp15ReleaseInstanceEv");
        g_orig_set_tp_raw_event = (void (*)(void *, int))(fn_raw ? fn_raw : (void *)(g_libobj_base + 0x841865u));
        g_fn_infra_tp_get = (void *(*)(void))(fn_get ? fn_get : (void *)(g_libobj_base + 0x843b39u));
        g_fn_infra_tp_rel = (void (*)(void))(fn_rel ? fn_rel : (void *)(g_libobj_base + 0x840eedu));
        patch_got(g_libobj_base + 0x121b9e0u, my_set_tp_raw_event);
    }

    result |= 1;
    return result;
}

#endif
