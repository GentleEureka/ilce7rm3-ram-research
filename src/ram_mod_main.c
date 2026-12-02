/* 纯内存电子快门音效 + 原厂菜单第7栏“附加功能”集成版 v54（绝不写入相机 Flash）：
 * 1) 在原厂主菜单顶部 ★“我的菜单”右侧预留栏位（x=533..624）扩展第 7 个大 Tab“附加功能”；
 *    支持 1/6 .. 6/6 分页（“附加功能1”..“附加功能6”），完全复用索尼原厂 PAS_MenuListTab / PAS_MenuListPopup；
 * 2) 在“附加功能1”下植入“快门音效”一级条目与“刷新SD卡音频”条目，按 OK 弹出原厂二级选择列表：
 *    “关闭” / “默认音效” / 自动读取 SD 卡（B:/C:... 下的 /SHUTTER/ 与根目录 .wav/.bin）；
 * 3) 通过拦截 GEN_Label::setText(uint32_t) 并将自定义魔法资源 ID 转发至 GEN_Label::setTextDirect(const char*)，
 *    直接使用原厂矢量字体清晰渲染简体中文与动态文件名；
 * v62 OFFLINE CANDIDATE: immutable builtin sound IDs; no DSP status writes.
 * Fast requests are coalesced, SD selections deferred. Installation gated OFF.
 */
#include <stddef.h>
#include <stdint.h>

extern int open(const char *, int, ...);
extern ptrdiff_t read(int, void *, size_t);
extern ptrdiff_t write(int, const void *, size_t);
extern int close(int);
extern int snprintf(char *, size_t, const char *, ...);
extern void *dlsym(void *, const char *);
extern void *mmap(void *, size_t, int, int, int, long);
extern int mprotect(void *, size_t, int);

#define SOUND_BIN_SIZE 29760u
#define MAX_SOUNDS     16
#define MAX_WAV_READ   (512u * 1024u)

#define MAGIC_PREFIX   0x7F000000u
#define MAGIC_TAB7     0x7F000001u
#define MAGIC_PAGE_BASE 0x7F000010u /* +0..5: 附加功能1..6 */
#define MAGIC_ITEM_SND 0x7F000020u  /* 快门音效 */
#define MAGIC_ITEM_SCN 0x7F000021u  /* 刷新SD卡音频 */
#define MAGIC_ITEM_RSV 0x7F000022u  /* 功能预留 */
#define MAGIC_GUIDE_DEF 0x7F000030u
#define MAGIC_OPT_OFF  0x7F000100u  /* 关闭 */
#define MAGIC_OPT_DEF  0x7F000101u  /* 默认音效 */
#define MAGIC_OPT_SND0 0x7F000102u  /* +0..14: 导入音频文件名 */
#define MAGIC_OPT_SCN  0x7F000180u  /* 立即扫描 SD 卡 */
#define MAGIC_OPT_SCN_BACK 0x7F000182u /* 返回 */
#define MAGIC_OPT_RSV  0x7F000181u  /* 待接入 */

struct tv_s {
    long tv_sec;
    long tv_usec;
};

struct sound_slot_s {
    char name[48];
    uint32_t src_bytes;
    uint8_t data[SOUND_BIN_SIZE];
};

/* 原厂属性表条目（每条 12 字节） */
struct prop_entry_s {
    uint32_t prop_id;
    uint32_t kind; /* 0=资源ID, 1=整数 */
    uint32_t val;
};

struct prop_list_s {
    const struct prop_entry_s *entries;
    uint32_t count;
};

/* 原厂 CmnViewSettingNode 标准内存布局（40 字节） */
struct setting_node_s {
    void *vptr;
    struct setting_node_s **subnodes;
    int32_t sub_cnt;
    struct prop_list_s *props;
    struct setting_node_s *parent;
    int32_t depth;
    int32_t selected_sr;
    int32_t sel_idx;
    int32_t idx;
    int32_t state; /* 1=未选中, 2=当前已选中 */
};

static uint32_t g_libobj_base = 0;
static uint32_t g_vu2_base = 0;
static uint32_t g_vu4_base = 0;
static uint32_t g_caution_base = 0;

static void *(*g_orig_create_evt)(void *, uint32_t, uint8_t) = 0;
static uint32_t (*g_orig_issue_async)(void *, void *) = 0;
static uint32_t (*g_orig_issue_sync)(void *, void *, void *) = 0;
static uint32_t (*g_fn_get_mid)(const void *) = 0;
static uint32_t (*g_fn_get_cid)(const void *) = 0;
static const void *(*g_fn_get_param)(const void *, uint32_t) = 0;
static int (*g_fn_prm_get_int)(const void *) = 0;
static int (*g_fn_get_drive_act)(void) = 0;
static int (*g_fn_is_silent_shutter)(void) = 0;
static void (*g_orig_vb_open)(void *, const char *, int, int) = 0;
static void (*g_orig_vm_open)(const char *, int) = 0;
#ifdef ENABLE_OFFLINE_TEST
static uint32_t (*g_orig_slot_query)(void *, uint32_t, uint32_t) = 0;
#endif
static void (*g_orig_update_tree)(void *tab) = 0;
static void (*g_orig_label_settext)(void *lbl, uint32_t res_id) = 0;
static void (*g_fn_label_settext_direct)(void *lbl, const char *s) = 0;
static int (*g_orig_apply_setting)(void *view, void *item, void *opt) = 0;
static int (*g_orig_node_init)(void *node, void *a1, int a2, int a3) = 0;

/* Fsys 文件系统函数指针 */
static uint32_t (*g_fs_get_drives)(void) = 0;
static int (*g_fs_find_first)(const char *, int, void *) = 0;
static int (*g_fs_find_next)(void *) = 0;
static int (*g_fs_open)(const char *, void **, int) = 0;
static int (*g_fs_read)(void *, void *, uint32_t) = 0;
static int (*g_fs_close)(void *) = 0;

static struct tv_s g_t0 = {0, 0};
static char g_cur_view[64] = "@V0B9";
static volatile int g_is_mech = 0;
static volatile int g_s2_held = 0;
static volatile int g_cur_dm = 0;
static volatile uint32_t g_s2_down_ms = 0;
static volatile uint32_t g_last_play_ms = 0;
static volatile int g_reload_sound = 0;
#ifdef ENABLE_LIVE_RAM
static volatile uint32_t g_v62_install_authorized = 1; /* Explicit user-authorized RAM build. */
#else
static volatile uint32_t g_v62_install_authorized = 0;
#endif
static volatile uint32_t g_play_gate = 0;
static volatile uint32_t g_submit_count = 0, g_drop_count = 0;
static volatile uint32_t g_last_submit_rc = 0xffffffffu;
static volatile uint32_t g_selected_sound_id = 0x33u;
struct v62_diag_s { uint32_t seq, ms, event, flags, sound_id, rc; char view[64]; };
static volatile struct v62_diag_s g_v62_diag[128];
static volatile uint32_t g_v62_diag_seq = 0;
static int g_hooked = 0;
static volatile int g_in = 0;
static int g_shutter_on = 1;
static int g_sd_scanned = 0;

/* 音效库与工作区（mmap 分配） */
static struct sound_slot_s *g_sounds = 0;
static int g_sound_cnt = 0;
static int g_builtin_cnt = 0;
static int g_sound_idx = 0;
static uint8_t *g_work_buf = 0;

/* 原厂菜单第 7 栏节点树对象 */
static uint32_t g_protect_vt[70];
static void *g_base_node_vptr = 0;
static int g_menu_tree_patched = 0;
static struct setting_node_s *g_root_subs[8];
static struct setting_node_s g_tab7;
static struct setting_node_s *g_tab7_pages[6];
static struct setting_node_s g_pages[6];

#ifdef ENABLE_COLOR_LUT
static struct setting_node_s *g_page0_items[4];
#else
static struct setting_node_s *g_page0_items[2];
#endif
static struct setting_node_s g_item_sound;
static struct setting_node_s g_item_scan;
static struct setting_node_s *g_page_rsv_items[5][1];
static struct setting_node_s g_item_rsv[5];

/* “快门音效”选项节点池：0=关闭，1=默认音效，2..MAX_SOUNDS=SD卡音效 */
#define MAX_SND_OPTS (MAX_SOUNDS + 1)
static struct setting_node_s *g_snd_opt_ptrs[MAX_SND_OPTS];
static struct setting_node_s g_snd_opts[MAX_SND_OPTS];
static struct prop_entry_s g_snd_opt_props_arr[MAX_SND_OPTS][3];
static struct prop_list_s g_snd_opt_pl[MAX_SND_OPTS];

static struct setting_node_s *g_scan_opt_ptrs[2];
static struct setting_node_s g_scan_opts[2];
static struct setting_node_s *g_rsv_opt_ptrs[5][1];
static struct setting_node_s g_rsv_opt[5];

/* 常量属性定义 */
static const struct prop_entry_s g_tab7_entries[6] = {
    {0x00u, 0u, MAGIC_TAB7},
    {0x06u, 0u, 0xFFFFFFFFu},
    {0x13u, 1u, 6u},
    {0x1du, 0u, 0x020cc11bu}, /* 未选中图标：工具/扩展图标 */
    {0x1eu, 0u, 0x020cc0fdu}, /* 选中图标 */
    {0x1fu, 0u, 0x020cc0fcu}, /* 失焦选中图标 */
};
static struct prop_list_s g_tab7_pl = {g_tab7_entries, 6};

static struct prop_entry_s g_page_entries[6][6];
static struct prop_list_s g_page_pl[6];

static const struct prop_entry_s g_item_snd_entries[7] = {
    {0x00u, 0u, MAGIC_ITEM_SND},
    {0x02u, 0u, 0xFFFFFFFFu},
    {0x06u, 0u, MAGIC_GUIDE_DEF},
    {0x0bu, 1u, 2u}, /* 右侧显示当前选择文本 */
    {0x0cu, 1u, 0u},
    {0x0eu, 1u, 0u},
    {0x20u, 1u, 0u},
};
static struct prop_list_s g_item_snd_pl = {g_item_snd_entries, 7};

static const struct prop_entry_s g_item_scn_entries[7] = {
    {0x00u, 0u, MAGIC_ITEM_SCN},
    {0x02u, 0u, 0xFFFFFFFFu},
    {0x06u, 0u, MAGIC_GUIDE_DEF},
    {0x0bu, 1u, 2u},
    {0x0cu, 1u, 0u},
    {0x0eu, 1u, 0u},
    {0x20u, 1u, 0u},
};
static struct prop_list_s g_item_scn_pl = {g_item_scn_entries, 7};

static const struct prop_entry_s g_item_rsv_entries[7] = {
    {0x00u, 0u, MAGIC_ITEM_RSV},
    {0x02u, 0u, 0xFFFFFFFFu},
    {0x06u, 0u, MAGIC_GUIDE_DEF},
    {0x0bu, 1u, 2u},
    {0x0cu, 1u, 0u},
    {0x0eu, 1u, 0u},
    {0x20u, 1u, 0u},
};
static struct prop_list_s g_item_rsv_pl = {g_item_rsv_entries, 7};

static const struct prop_entry_s g_scan_opt_entries[2][3] = {
    {
        {0x00u, 0u, MAGIC_OPT_SCN},
        {0x0bu, 1u, 0u},
        {0x0cu, 1u, 1u},
    },
    {
        {0x00u, 0u, MAGIC_OPT_SCN_BACK},
        {0x0bu, 1u, 0u},
        {0x0cu, 1u, 1u},
    },
};
static struct prop_list_s g_scan_opt_pl[2] = {
    {g_scan_opt_entries[0], 3},
    {g_scan_opt_entries[1], 3},
};

static const struct prop_entry_s g_rsv_opt_entries[3] = {
    {0x00u, 0u, MAGIC_OPT_RSV},
    {0x0bu, 1u, 0u},
    {0x0cu, 1u, 1u},
};
static struct prop_list_s g_rsv_opt_pl = {g_rsv_opt_entries, 3};

static void cache_flush(uint32_t start, uint32_t end)
{
    register uint32_t r0 __asm__("r0") = start;
    register uint32_t r1 __asm__("r1") = end;
    register uint32_t r2 __asm__("r2") = 0;
    register uint32_t r7 __asm__("r7") = 0x0f0002u;
    __asm__ volatile("svc #0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory");
}

static void sys_gettimeofday(struct tv_s *tv)
{
    register uint32_t r0 __asm__("r0") = (uint32_t)tv;
    register uint32_t r1 __asm__("r1") = 0;
    register uint32_t r7 __asm__("r7") = 78u;
    __asm__ volatile("svc #0" : "+r"(r0) : "r"(r1), "r"(r7) : "memory");
}

static uint32_t elapsed_ms(void)
{
    struct tv_s tv;
    sys_gettimeofday(&tv);
    long ds = tv.tv_sec - g_t0.tv_sec;
    long du = tv.tv_usec - g_t0.tv_usec;
    return (uint32_t)(ds * 1000L + du / 1000L);
}

static int str_eq(const char *a, const char *b)
{
    while (*a && *b && *a == *b) { ++a; ++b; }
    return *a == *b;
}

static int str_contains(const char *hay, const char *needle)
{
    for (; *hay; ++hay) {
        const char *h = hay, *n = needle;
        while (*h && *n && *h == *n) { ++h; ++n; }
        if (!*n) return 1;
    }
    return 0;
}

static int ends_with_ci(const char *s, const char *suf)
{
    size_t ls = 0, lx = 0;
    while (s[ls]) ++ls;
    while (suf[lx]) ++lx;
    if (ls < lx) return 0;
    for (size_t i = 0; i < lx; ++i) {
        char c1 = s[ls - lx + i], c2 = suf[i];
        if (c1 >= 'A' && c1 <= 'Z') c1 += 32;
        if (c2 >= 'A' && c2 <= 'Z') c2 += 32;
        if (c1 != c2) return 0;
    }
    return 1;
}

static void copy_str(char *dst, const char *src, size_t cap)
{
    size_t i = 0;
    for (; i + 1 < cap && src[i]; ++i) dst[i] = src[i];
    dst[i] = 0;
}

static uint32_t hex_to_u32(const char *s)
{
    uint32_t v = 0;
    for (; *s; ++s) {
        char c = *s;
        uint32_t d;
        if (c >= '0' && c <= '9') d = (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (uint32_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (uint32_t)(c - 'A' + 10);
        else break;
        v = (v << 4) | d;
    }
    return v;
}

static int is_shooting_view(void)
{
    return str_eq(g_cur_view, "@V0B9") || str_eq(g_cur_view, "@V0AF");
}

static uint32_t find_mod_rx_base(const char *modname);

#include "touch_nav_engine.h"

static uint32_t find_mod_rx_base(const char *modname)
{
    int fd = open("/proc/self/maps", 0);
    if (fd < 0) return 0;
    char line[512];
    size_t pos = 0;
    uint32_t found = 0;
    for (;;) {
        char c;
        if (read(fd, &c, 1) <= 0) break;
        if (c == '\n') {
            line[pos] = 0;
            if (str_contains(line, "r-xp") && str_contains(line, modname)) {
                found = hex_to_u32(line);
                break;
            }
            pos = 0;
        } else if (pos + 1 < sizeof(line)) {
            line[pos++] = c;
        }
    }
    close(fd);
    return found;
}

static int hook_thumb8(void *sym, const uint8_t exp[8], void *hook_fn, void **orig_out, uint8_t *tramp_slot);

static void log_msg(const char *s, int trunc)
{
    int flags = trunc ? 01101 : 02101;
    int fd = open("/mnt/ram-mod/ram_mod.log", flags, 0644);
    if (fd >= 0) {
        size_t n = 0;
        while (s[n]) ++n;
        (void)write(fd, s, n);
        close(fd);
    }
}

#ifdef ENABLE_COLOR_LUT
#include "color_lut_engine.h"
#endif

static void write_shutter_enable(int on)
{
    g_shutter_on = on ? 1 : 0;
    int fd = open("/mnt/ram-mod/shutter.enable", 01101, 0644);
    if (fd >= 0) {
        char ch = on ? '1' : '0';
        (void)write(fd, &ch, 1);
        close(fd);
    }
}

static void sync_shutter_enable_from_file(void)
{
    int fd = open("/mnt/ram-mod/shutter.enable", 0);
    if (fd < 0) {
        g_shutter_on = 0;
        return;
    }
    char ch = '0';
    ptrdiff_t r = read(fd, &ch, 1);
    close(fd);
    g_shutter_on = (r == 1 && ch != '0') ? 1 : 0;
}

static void diag_event(uint32_t event, uint32_t rc)
{
    static volatile uint32_t lock;
    if (__sync_lock_test_and_set(&lock, 1)) return; /* Drop diagnostics, never wait. */
    uint32_t seq = g_v62_diag_seq + 1;
    volatile struct v62_diag_s *d = &g_v62_diag[(seq - 1) & 127];
    d->seq = 0;
    d->ms = elapsed_ms(); d->event = event; d->rc = rc;
    d->flags = (g_shutter_on ? 1u : 0u) | (g_is_mech ? 2u : 0u) |
               (is_shooting_view() ? 4u : 0u) | ((uint32_t)g_cur_dm << 8);
    d->sound_id = g_selected_sound_id;
    size_t view_i = 0;
    for (; view_i + 1 < sizeof(d->view) && g_cur_view[view_i]; ++view_i)
        d->view[view_i] = g_cur_view[view_i];
    d->view[view_i] = 0;
    __sync_synchronize(); d->seq = seq; g_v62_diag_seq = seq;
    __sync_lock_release(&lock);
}

static int v62_admit(uint32_t now)
{
    (void)now;
    if (__sync_lock_test_and_set(&g_play_gate, 1)) { __sync_fetch_and_add(&g_drop_count, 1); return 0; }
    return 1; /* v63: only protect overlapping submit calls; NO elapsed-time throttle. */
}

static uint32_t play_sound_id(uint32_t sound_id)
{
    uint32_t now = elapsed_ms();
    if (!v62_admit(now)) { diag_event(3, 0xfffffffdu); return 0xfffffffdu; }
    if (!g_libobj_base || !g_orig_issue_async) {
        __sync_lock_release(&g_play_gate); return 0xffffffffu;
    }

    void *(*fn_get_id)(uint32_t) = (void *(*)(uint32_t))(g_libobj_base + 0x34d7c0u + 1u);
    void (*fn_msg_ctor)(void *, uint32_t, uint32_t) = (void (*)(void *, uint32_t, uint32_t))(g_libobj_base + 0xff744u);
    void (*fn_msg_dtor)(void *) = (void (*)(void *))(g_libobj_base + 0xfef58u);
    void (*fn_prm_ctor)(void *, uint32_t) = (void (*)(void *, uint32_t))(g_libobj_base + 0x102ac0u);
    void (*fn_prm_dtor)(void *) = (void (*)(void *))(g_libobj_base + 0xfd280u);
    void (*fn_add_prm)(void *, uint32_t, const void *) = (void (*)(void *, uint32_t, const void *))(g_libobj_base + 0x102770u);

    void *obj_if = fn_get_id(7);
    if (!obj_if) { __sync_lock_release(&g_play_gate); return 0xfffffffeu; }

    uint8_t msg[64] __attribute__((aligned(8)));
    uint8_t p0[32] __attribute__((aligned(8)));
    uint8_t p1[32] __attribute__((aligned(8)));
    uint8_t p2[32] __attribute__((aligned(8)));

    fn_msg_ctor(msg, 0x3410u, 0x1120u);
    fn_prm_ctor(p0, sound_id);
    fn_prm_ctor(p1, 0u);
    fn_prm_ctor(p2, 0u);
    fn_add_prm(msg, 0x1000u, p0);
    fn_add_prm(msg, 0x1001u, p1);
    fn_add_prm(msg, 0x1002u, p2);
    uint32_t ret = g_orig_issue_async(obj_if, msg);
    fn_prm_dtor(p2);
    fn_prm_dtor(p1);
    fn_prm_dtor(p0);
    fn_msg_dtor(msg);
    g_last_submit_rc = ret;
    ++g_submit_count;
    if (ret == 0) g_last_play_ms = now; /* Queue acceptance, not audible success. */
    __sync_lock_release(&g_play_gate);
    diag_event(4, ret);
    return ret;
}

/* ==================== 音频编码与 SD 卡安全导入 ==================== */

static uint32_t rd_u32_le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t rd_u16_le(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static int convert_audio_to_bin(const uint8_t *raw, uint32_t raw_len, uint8_t out[SOUND_BIN_SIZE])
{
    for (uint32_t i = 0; i < SOUND_BIN_SIZE; ++i)
        out[i] = ((i & 31u) == 0) ? 0x10u : 0x00u;

    if (raw_len >= 44 && raw[0] == 'R' && raw[1] == 'I' && raw[2] == 'F' && raw[3] == 'F' &&
        raw[8] == 'W' && raw[9] == 'A' && raw[10] == 'V' && raw[11] == 'E') {
        uint16_t fmt_tag = 0, ch = 0, bps = 0;
        uint32_t rate = 0;
        const uint8_t *pcm_ptr = 0;
        uint32_t pcm_bytes = 0;

        uint32_t off = 12;
        while (off + 8 <= raw_len) {
            uint32_t cid = rd_u32_le(raw + off);
            uint32_t csz = rd_u32_le(raw + off + 4);
            const uint8_t *body = raw + off + 8;
            if (off + 8 + csz > raw_len) csz = raw_len - (off + 8);
            if (cid == 0x20746d66u && csz >= 16) {
                fmt_tag = rd_u16_le(body + 0);
                ch = rd_u16_le(body + 2);
                rate = rd_u32_le(body + 4);
                bps = rd_u16_le(body + 14);
            } else if (cid == 0x61746164u) {
                pcm_ptr = body;
                pcm_bytes = csz;
            }
            off += 8 + ((csz + 1u) & ~1u);
        }
        if (fmt_tag != 1 || bps != 16 || ch == 0 || ch > 2 || rate == 0 || !pcm_ptr)
            return -1;

        uint32_t frame_bytes = (uint32_t)ch * 2u;
        uint32_t src_frames = pcm_bytes / frame_bytes;
        if (src_frames == 0) return -2;

        const uint32_t max_dst = (SOUND_BIN_SIZE / 32u) * 31u;
        uint32_t dst_frames = (uint32_t)(((uint64_t)src_frames * 24000ull) / rate);
        if (dst_frames == 0) dst_frames = 1;
        if (dst_frames > max_dst) dst_frames = max_dst;

        int32_t last = 0;
        uint32_t out_off = 0;
        for (uint32_t blk = 0; blk < SOUND_BIN_SIZE / 32u; ++blk) {
            int32_t samp[31];
            for (uint32_t k = 0; k < 31; ++k) {
                uint32_t di = blk * 31u + k;
                if (di >= dst_frames) {
                    samp[k] = 0;
                    continue;
                }
                uint64_t num = (uint64_t)di * (uint64_t)rate;
                uint32_t si = (uint32_t)(num / 24000ull);
                uint32_t rem = (uint32_t)(num % 24000ull);
                if (si >= src_frames) si = src_frames - 1;
                uint32_t si2 = (si + 1 < src_frames) ? (si + 1) : si;
                int32_t v1, v2;
                if (ch == 1) {
                    v1 = (int16_t)rd_u16_le(pcm_ptr + si * 2u);
                    v2 = (int16_t)rd_u16_le(pcm_ptr + si2 * 2u);
                } else {
                    int32_t l1 = (int16_t)rd_u16_le(pcm_ptr + si * 4u);
                    int32_t r1 = (int16_t)rd_u16_le(pcm_ptr + si * 4u + 2u);
                    int32_t l2 = (int16_t)rd_u16_le(pcm_ptr + si2 * 4u);
                    int32_t r2 = (int16_t)rd_u16_le(pcm_ptr + si2 * 4u + 2u);
                    v1 = (l1 + r1) / 2;
                    v2 = (l2 + r2) / 2;
                }
                samp[k] = v1 + (int32_t)(((int64_t)(v2 - v1) * (int64_t)rem) / 24000ll);
            }

            int best_exp = 9;
            int8_t best_res[31];
            int32_t best_last = last;
            for (int m = 0; m < 31; ++m) best_res[m] = 0;

            for (int exp = 0; exp < 10; ++exp) {
                int32_t step = 1 << exp;
                int32_t pl = last;
                int8_t res[31];
                int ok = 1;
                for (int k = 0; k < 31; ++k) {
                    int32_t pred = (pl * 60) / 64;
                    int32_t diff = samp[k] - pred;
                    int32_t r = (diff >= 0) ? ((diff + step / 2) / step) : -(((-diff) + step / 2) / step);
                    if (r < -128 || r > 127) {
                        ok = 0;
                        break;
                    }
                    res[k] = (int8_t)r;
                    pl = r * step + pred;
                }
                if (ok) {
                    best_exp = exp;
                    for (int k = 0; k < 31; ++k) best_res[k] = res[k];
                    best_last = pl;
                    break;
                }
            }
            out[out_off] = (uint8_t)(0x10 | best_exp);
            for (int k = 0; k < 31; ++k)
                out[out_off + 1u + (uint32_t)k] = (uint8_t)best_res[k];
            last = best_last;
            out_off += 32u;
        }
        return 0;
    }

    uint32_t n = raw_len < SOUND_BIN_SIZE ? raw_len : SOUND_BIN_SIZE;
    for (uint32_t i = 0; i < n; ++i) out[i] = raw[i];
    return 0;
}

static void load_builtin_file(const char *path, const char *fallback_path, const char *label)
{
    if (!g_sounds || g_sound_cnt >= MAX_SOUNDS) return;
    int fd = open(path, 0);
    if (fd < 0 && fallback_path) fd = open(fallback_path, 0);
    if (fd < 0) return;
    ptrdiff_t r = read(fd, g_sounds[g_sound_cnt].data, SOUND_BIN_SIZE);
    close(fd);
    if (r > 0) {
        copy_str(g_sounds[g_sound_cnt].name, label, sizeof(g_sounds[g_sound_cnt].name));
        g_sounds[g_sound_cnt].src_bytes = (uint32_t)r;
        ++g_sound_cnt;
    }
}

static void load_builtin_sounds(void)
{
    if (!g_sounds) return;
    g_sound_cnt = 0;
    load_builtin_file("/mnt/ram-mod/custom_sound_1.bin",
                      "/mnt/ram-mod/custom_sound_1_alt.bin", "Custom 1");
    load_builtin_file("/mnt/ram-mod/custom_sound_2.bin", 0, "Custom 2");
    if (g_sound_cnt != 2) {
        /* Do not let a missing first bank silently renumber the remaining ID. */
        g_sound_cnt = 0; g_builtin_cnt = 0; g_shutter_on = 0;
        return;
    }
    g_builtin_cnt = g_sound_cnt;
    if (g_sound_idx >= g_sound_cnt) g_sound_idx = 0;
}

static int apply_sound_slot(int idx)
{
    /* Immutable startup bank: slot 0 (Custom 1) -> 0x33, slot 1 (Custom 2) -> 0x32.
     * Native allocator owns registration/unregistration. Never rewrite a live asset.
     * Additional SD sounds need their own validated lifecycle; reject for now. */
    if (!g_sounds || idx < 0 || idx >= g_builtin_cnt || idx >= 2) return -1;
    g_selected_sound_id = idx ? 0x32u : 0x33u;
    g_sound_idx = idx;
    g_reload_sound = 0;
    return 0;
}

static void import_one_file(const char *full_path, const char *short_name)
{
    if (!g_fs_open || !g_fs_read || !g_fs_close || !g_work_buf || g_sound_cnt >= MAX_SOUNDS)
        return;
    void *fh = 0;
    if (g_fs_open(full_path, &fh, 1) != 0 || !fh) return;
    uint32_t tot = 0;
    while (tot < MAX_WAV_READ) {
        int n = g_fs_read(fh, g_work_buf + tot, MAX_WAV_READ - tot);
        if (n <= 0) break;
        tot += (uint32_t)n;
    }
    g_fs_close(fh);
    if (tot < 64) return;

    struct sound_slot_s *slot = &g_sounds[g_sound_cnt];
    if (convert_audio_to_bin(g_work_buf, tot, slot->data) == 0) {
        copy_str(slot->name, short_name, sizeof(slot->name));
        slot->src_bytes = tot;
        ++g_sound_cnt;
    }
}

static void scan_sd_dir(char drive_ch, const char *sub_pat, const char *dir_prefix)
{
    if (!g_fs_find_first || !g_fs_find_next || !g_work_buf) return;
    uint8_t *fbuf = g_work_buf + MAX_WAV_READ;
    char pat[48];
    snprintf(pat, sizeof(pat), "%c:%s", drive_ch, sub_pat);
    for (int k = 0; k < 2560; ++k) fbuf[k] = 0;
    int ff = g_fs_find_first(pat, 0x3f, fbuf);
    {
        char l[96];
        snprintf(l, sizeof(l), "SD ff('%s')=0x%x first='%s'\n", pat, ff, (const char *)(fbuf + 0x4a2));
        log_msg(l, 0);
    }
    if (ff != 0) return;

    for (int iter = 0; iter < 128; ++iter) {
        if (g_sound_cnt < MAX_SOUNDS) {
            const char *nm = (const char *)(fbuf + 0x4a2);
            if (nm[0] && nm[0] != '.' &&
                (ends_with_ci(nm, ".wav") || ends_with_ci(nm, ".bin"))) {
                char full[96];
                snprintf(full, sizeof(full), "%c:%s%s", drive_ch, dir_prefix, nm);
                import_one_file(full, nm);
            }
        }
        if (g_fs_find_next(fbuf) != 0) break;
    }
}

static void rebuild_sound_option_nodes(void);
static void sync_sound_menu_selection(void);

static void run_sd_import(void)
{
    load_builtin_sounds();
    g_sound_cnt = g_builtin_cnt; /* 保留内置槽位音效（Custom 1、Custom 2） */
    uint32_t drives = g_fs_get_drives ? g_fs_get_drives() : 0;
    /* 跳过 bit0 (A: 为系统虚拟 PMHOME 区)，从 B: 开始扫描 SD 卡槽 */
    for (int b = 1; b < 26; ++b) {
        if ((drives & (1u << b)) == 0) continue;
        char ch = (char)('A' + b);
        scan_sd_dir(ch, "\\SHUTTER\\*", "\\SHUTTER\\");
        scan_sd_dir(ch, "\\*", "\\");
    }
    if (g_sound_idx >= g_sound_cnt) g_sound_idx = 0;
    g_sd_scanned = 1;
    rebuild_sound_option_nodes();

    char buf[96];
    snprintf(buf, sizeof(buf), "SD scan drives=0x%x total_sounds=%d\n", drives, g_sound_cnt);
    log_msg(buf, 0);
}

/* ==================== 原厂菜单节点树构造与中文文本拦截 ==================== */

static void rebuild_sound_option_nodes(void)
{
    int opt_cnt = 1 + g_builtin_cnt; /* v62: only two immutable builtins. */
    if (opt_cnt > (int)MAX_SND_OPTS) opt_cnt = (int)MAX_SND_OPTS;

    int cur_sel_sr = g_shutter_on ? (2 + g_sound_idx) : 1;
    if (cur_sel_sr < 1 || cur_sel_sr > opt_cnt) cur_sel_sr = 1;

    for (int i = 0; i < opt_cnt; ++i) {
        struct setting_node_s *opt = &g_snd_opts[i];
        uint32_t rid = (i == 0) ? MAGIC_OPT_OFF : (uint32_t)(MAGIC_OPT_DEF + (i - 1));
        g_snd_opt_props_arr[i][0] = (struct prop_entry_s){0x00u, 0u, rid};
        g_snd_opt_props_arr[i][1] = (struct prop_entry_s){0x0bu, 1u, 0u};
        g_snd_opt_props_arr[i][2] = (struct prop_entry_s){0x0cu, 1u, 1u};
        g_snd_opt_pl[i].entries = g_snd_opt_props_arr[i];
        g_snd_opt_pl[i].count = 3;

        opt->vptr = g_base_node_vptr;
        opt->subnodes = 0;
        opt->sub_cnt = 0;
        opt->props = &g_snd_opt_pl[i];
        opt->parent = &g_item_sound;
        opt->depth = 5;
        opt->selected_sr = -1;
        opt->sel_idx = i + 1;
        opt->idx = i + 1;
        opt->state = ((i + 1) == cur_sel_sr) ? 2 : 1;
        g_snd_opt_ptrs[i] = opt;
    }
    g_item_sound.subnodes = g_snd_opt_ptrs;
    g_item_sound.sub_cnt = opt_cnt;
    g_item_sound.selected_sr = cur_sel_sr;
}

static void apply_sound_choice(struct setting_node_s *opt)
{
    if (opt >= &g_snd_opts[0] && opt < &g_snd_opts[MAX_SND_OPTS]) {
        int i = (int)(opt - &g_snd_opts[0]);
        int opt_cnt = g_item_sound.sub_cnt;
        if (i == 0) {
            write_shutter_enable(0);
            log_msg("MENU: Shutter Sound -> OFF\n", 0);
        } else {
            int sidx = i - 1;
            if (sidx >= 0 && sidx < g_sound_cnt) {
                if (apply_sound_slot(sidx) != 0) {
                    log_msg("v62 REJECT: unassigned SD sound; selection unchanged\n", 0);
                    sync_sound_menu_selection();
                    return;
                }
                write_shutter_enable(1);
                (void)play_sound_id(g_selected_sound_id);
                char l[96];
                snprintf(l, sizeof(l), "MENU: Shutter Sound -> [%d] %s\n", sidx, g_sounds[sidx].name);
                log_msg(l, 0);
            }
        }
        g_item_sound.selected_sr = i + 1;
        for (int k = 0; k < opt_cnt && k < (int)MAX_SND_OPTS; ++k) {
            g_snd_opts[k].state = (k == i) ? 2 : 1;
        }
    } else if (opt == &g_scan_opts[0]) {
        run_sd_import();
        /* Scanning changes the library, not the playing bank. No unsolicited play. */
        g_item_scan.selected_sr = 1;
        g_scan_opts[0].state = 2;
        g_scan_opts[1].state = 1;
    }
#ifdef ENABLE_COLOR_LUT
    else {
        (void)clut_apply_menu_choice(opt);
    }
#endif
}

/* 禁止原厂 SettingsMgr::0x20ea12 / 0x20e93c 对自定义无 MenuID 节点执行置灰或禁用，
 * 并在退出/重进 MENU 触发 CmnViewSettingNode::init 时自动恢复当前选中项 */
static void sync_sound_menu_selection(void)
{
    int opt_cnt = 1 + g_builtin_cnt;
    if (opt_cnt > (int)MAX_SND_OPTS) opt_cnt = (int)MAX_SND_OPTS;
    if (opt_cnt < 1) opt_cnt = 1;
    int cur_sel_sr = g_shutter_on ? (2 + g_sound_idx) : 1;
    if (cur_sel_sr < 1 || cur_sel_sr > opt_cnt) cur_sel_sr = 1;
    g_item_sound.selected_sr = cur_sel_sr;
    for (int k = 0; k < opt_cnt && k < (int)MAX_SND_OPTS; ++k) {
        g_snd_opts[k].state = ((k + 1) == cur_sel_sr) ? 2 : 1;
    }
    g_item_scan.selected_sr = 1;
    g_scan_opts[0].state = 2;
    g_scan_opts[1].state = 1;
#ifdef ENABLE_COLOR_LUT
    clut_sync_menu_selection();
#endif
}

static int my_node_init(void *node, void *a1, int a2, int a3)
{
    int rc = g_orig_node_init ? g_orig_node_init(node, a1, a2, a3) : 1;
    if (node == &g_item_sound || node == &g_item_scan
#ifdef ENABLE_COLOR_LUT
        || node == &g_item_clut || node == &g_item_lutscn
#endif
       ) {
        sync_sound_menu_selection();
    }
    return rc;
}

static int my_node_noop_grayout(void *node, int a, int b)
{
    (void)node; (void)a; (void)b;
    return 1;
}

static int my_node_noop_disable(void *node, int a)
{
    (void)node; (void)a;
    return 1;
}

static void init_addon_menu_tree(void *base_vptr)
{
    uint32_t *src_vt = (uint32_t *)base_vptr;
    for (int i = 0; i < 66; ++i) g_protect_vt[i] = src_vt[i];
    g_orig_node_init = (int (*)(void *, void *, int, int))src_vt[0xf8 / 4];
    g_protect_vt[0xc8 / 4] = (uint32_t)my_node_noop_grayout;
    g_protect_vt[0xd4 / 4] = (uint32_t)my_node_noop_disable;
    g_protect_vt[0xf8 / 4] = (uint32_t)my_node_init;
    g_base_node_vptr = (void *)g_protect_vt;

    /* 初始化顶部 Tab7：“附加功能” */
    g_tab7.vptr = base_vptr;
    g_tab7.subnodes = g_tab7_pages;
    g_tab7.sub_cnt = 6;
    g_tab7.props = &g_tab7_pl;
    g_tab7.depth = 2;
    g_tab7.selected_sr = 1;
    g_tab7.sel_idx = 7;
    g_tab7.idx = 7;
    g_tab7.state = 1;

    /* 6 页：附加功能1 .. 附加功能6 */
    for (int p = 0; p < 6; ++p) {
        g_page_entries[p][0] = (struct prop_entry_s){0x00u, 0u, (uint32_t)(MAGIC_PAGE_BASE + p)};
        g_page_entries[p][1] = (struct prop_entry_s){0x06u, 0u, 0x0204e003u};
        g_page_entries[p][2] = (struct prop_entry_s){0x0bu, 1u, 1u};
        g_page_entries[p][3] = (struct prop_entry_s){0x1du, 0u, 0u};
        g_page_entries[p][4] = (struct prop_entry_s){0x1eu, 0u, 0u};
        g_page_entries[p][5] = (struct prop_entry_s){0x1fu, 0u, 0u};
        g_page_pl[p].entries = g_page_entries[p];
        g_page_pl[p].count = 6;

        struct setting_node_s *pg = &g_pages[p];
        pg->vptr = base_vptr;
        pg->props = &g_page_pl[p];
        pg->parent = &g_tab7;
        pg->depth = 3;
        pg->selected_sr = 1;
        pg->sel_idx = p + 1;
        pg->idx = p + 1;
        pg->state = (p == 0) ? 2 : 1;
        g_tab7_pages[p] = pg;

        if (p == 0) {
            pg->subnodes = g_page0_items;
#ifdef ENABLE_COLOR_LUT
            pg->sub_cnt = 4;
#else
            pg->sub_cnt = 2;
#endif

            g_item_sound.vptr = g_base_node_vptr;
            g_item_sound.props = &g_item_snd_pl;
            g_item_sound.parent = pg;
            g_item_sound.depth = 4;
            g_item_sound.sel_idx = 1;
            g_item_sound.idx = 1;
            g_item_sound.state = 2;
            g_page0_items[0] = &g_item_sound;

            for (int k = 0; k < 2; ++k) {
                g_scan_opts[k].vptr = g_base_node_vptr;
                g_scan_opts[k].subnodes = 0;
                g_scan_opts[k].sub_cnt = 0;
                g_scan_opts[k].props = &g_scan_opt_pl[k];
                g_scan_opts[k].parent = &g_item_scan;
                g_scan_opts[k].depth = 5;
                g_scan_opts[k].selected_sr = -1;
                g_scan_opts[k].sel_idx = k + 1;
                g_scan_opts[k].idx = k + 1;
                g_scan_opts[k].state = (k == 0) ? 2 : 1;
                g_scan_opt_ptrs[k] = &g_scan_opts[k];
            }

            g_item_scan.vptr = g_base_node_vptr;
            g_item_scan.subnodes = g_scan_opt_ptrs;
            g_item_scan.sub_cnt = 2;
            g_item_scan.props = &g_item_scn_pl;
            g_item_scan.parent = pg;
            g_item_scan.depth = 4;
            g_item_scan.selected_sr = 1;
            g_item_scan.sel_idx = 2;
            g_item_scan.idx = 2;
            g_item_scan.state = 1;
            g_page0_items[1] = &g_item_scan;
#ifdef ENABLE_COLOR_LUT
            clut_init_menu_item(g_base_node_vptr, pg, g_page0_items, 2);
#endif
        } else {
            int r = p - 1;
            {
                g_rsv_opt[r].vptr = g_base_node_vptr;
                g_rsv_opt[r].props = &g_rsv_opt_pl;
                g_rsv_opt[r].parent = &g_item_rsv[r];
                g_rsv_opt[r].depth = 5;
                g_rsv_opt[r].selected_sr = -1;
                g_rsv_opt[r].sel_idx = 1;
                g_rsv_opt[r].idx = 1;
                g_rsv_opt[r].state = 2;
                g_rsv_opt_ptrs[r][0] = &g_rsv_opt[r];

                g_item_rsv[r].vptr = g_base_node_vptr;
                g_item_rsv[r].subnodes = g_rsv_opt_ptrs[r];
                g_item_rsv[r].sub_cnt = 1;
                g_item_rsv[r].props = &g_item_rsv_pl;
                g_item_rsv[r].parent = pg;
                g_item_rsv[r].depth = 4;
                g_item_rsv[r].selected_sr = 1;
                g_item_rsv[r].sel_idx = 1;
                g_item_rsv[r].idx = 1;
                g_item_rsv[r].state = 2;
                g_page_rsv_items[r][0] = &g_item_rsv[r];

                pg->subnodes = g_page_rsv_items[r];
                pg->sub_cnt = 1;
            }
        }
    }
    rebuild_sound_option_nodes();
}

static void patch_menu_tables_once(void)
{
    if (!g_vu2_base) return;
    /* 启用 PAS_MenuListTab 顶部栏第 7 格 [6] 位置（x=533, y=0, w=91, h=66） */
    int16_t *tbl1 = (int16_t *)(g_vu2_base + 0x77c57cu);
    int16_t *tbl2 = (int16_t *)(g_vu2_base + 0x77c5fcu);
    uint32_t *tbl3 = (uint32_t *)(g_vu2_base + 0x77c2f0u);
    (void)mprotect((void *)((uint32_t)tbl1 & ~0xfffu), 4096, 7);
    (void)mprotect((void *)((uint32_t)tbl3 & ~0xfffu), 4096, 7);

    tbl1[6 * 4 + 0] = 533;
    tbl1[6 * 4 + 1] = 0;
    tbl1[6 * 4 + 2] = 91;
    tbl1[6 * 4 + 3] = 66;

    tbl2[6 * 4 + 0] = 533;
    tbl2[6 * 4 + 1] = 0;
    tbl2[6 * 4 + 2] = 91;
    tbl2[6 * 4 + 3] = 66;

    tbl3[7] = tbl3[6]; /* 暂用 6-tab 背景条观察右侧高亮 */
}

static const char *lookup_magic_utf8(uint32_t res_id)
{
    switch (res_id) {
    case MAGIC_TAB7:       return "附加功能";
    case MAGIC_PAGE_BASE + 0: return "附加功能1";
    case MAGIC_PAGE_BASE + 1: return "附加功能2";
    case MAGIC_PAGE_BASE + 2: return "附加功能3";
    case MAGIC_PAGE_BASE + 3: return "附加功能4";
    case MAGIC_PAGE_BASE + 4: return "附加功能5";
    case MAGIC_PAGE_BASE + 5: return "附加功能6";
    case MAGIC_ITEM_SND:   return "快门音效";
    case MAGIC_ITEM_SCN:   return "刷新SD卡音频";
    case MAGIC_ITEM_RSV:   return "功能预留";
    case MAGIC_GUIDE_DEF:  return "自定义附加功能设置";
    case MAGIC_OPT_OFF:    return "关闭";
    case MAGIC_OPT_SCN:    return "立即扫描 /SHUTTER";
    case MAGIC_OPT_SCN_BACK: return "返回";
    case MAGIC_OPT_RSV:    return "待后续扩展";
    default: break;
    }
#ifdef ENABLE_COLOR_LUT
    {
        const char *clut_txt = clut_lookup_utf8(res_id);
        if (clut_txt) return clut_txt;
    }
#endif
    if (res_id >= MAGIC_OPT_DEF && res_id < MAGIC_OPT_DEF + MAX_SOUNDS) {
        int idx = (int)(res_id - MAGIC_OPT_DEF);
        if (g_sounds && idx < g_sound_cnt) return g_sounds[idx].name;
        return "Custom 1";
    }
    return "附加功能";
}

/* ==================== 钩子函数 ==================== */

/* 拦截二级弹窗确认提交（viewUnified2.so + 0x215cf4）：
 * 对自定义节点直接应用到纯内存逻辑，不调用 SettingsWriter 写入系统 Flash */
static int my_apply_setting(void *view, void *item, void *opt)
{
    if (item == &g_item_sound || item == &g_item_scan
#ifdef ENABLE_COLOR_LUT
        || item == &g_item_clut || item == &g_item_lutscn
#endif
       ) {
        apply_sound_choice((struct setting_node_s *)opt);
        return 1;
    }
    return g_orig_apply_setting ? g_orig_apply_setting(view, item, opt) : 0;
}

static void my_update_tree(void *tab)
{
    if (tab) {
        struct setting_node_s *root = *(struct setting_node_s **)((uint8_t *)tab + 0x181ac);
        if (root && !g_menu_tree_patched && root->sub_cnt == 6 && root->subnodes) {
            patch_menu_tables_once();
            init_addon_menu_tree(root->vptr);
            for (int i = 0; i < 6; ++i) g_root_subs[i] = root->subnodes[i];
            g_tab7.parent = root;
            g_root_subs[6] = &g_tab7;
            root->subnodes = g_root_subs;
            root->sub_cnt = 7;
            g_menu_tree_patched = 1;
            log_msg("Injected Tab7 Addon Menu into root!\n", 0);
        }
        /* 若已切到 Tab7，首次自动从 SD 卡扫描一遍 /SHUTTER 与 /LUT */
        if (root && !g_sd_scanned && root->selected_sr == 7) {
            run_sd_import();
        }
#ifdef ENABLE_COLOR_LUT
        if (root && !g_clut_sd_scanned && root->selected_sr == 7) {
            clut_scan_sd_luts();
        }
#endif
        if (g_menu_tree_patched) {
            sync_sound_menu_selection();
        }
    }
    nav_before_tree_update(tab);
    g_orig_update_tree(tab);
    touch_probe_tab(tab);
}

static void my_label_settext(void *lbl, uint32_t res_id)
{
    if (lbl && (res_id & 0xFFFF0000u) == MAGIC_PREFIX && g_fn_label_settext_direct) {
        const char *txt = lookup_magic_utf8(res_id);
        g_fn_label_settext_direct(lbl, txt);
        *(uint32_t *)((uint8_t *)lbl + 0x2dc) = res_id;
        return;
    }
    g_orig_label_settext(lbl, res_id);
}

static void save_view_name(const char *name)
{
    if (name) {
        size_t i = 0;
        for (; i < sizeof(g_cur_view) - 1 && name[i]; ++i) g_cur_view[i] = name[i];
        g_cur_view[i] = 0;
    }
}

static void my_vb_open(void *self, const char *name, int a2, int a3)
{
    save_view_name(name);
    nav_on_view_open(name);
    g_orig_vb_open(self, name, a2, a3);
}

static void my_vm_open(const char *name, int a2)
{
    save_view_name(name);
    nav_on_view_open(name);
    g_orig_vm_open(name, a2);
}

#ifdef ENABLE_OFFLINE_TEST
static uint32_t my_slot_query(void *sound_mgr, uint32_t sound_id, uint32_t cat)
{
    /* Kept for offline regression only; v62 does not install this hook. */
    return g_orig_slot_query(sound_mgr, sound_id, cat);
}
#endif

static uint32_t my_issue_async(void *obj_if, void *msg)
{
    if (!g_in && msg && g_fn_get_cid && g_fn_get_mid) {
        uint32_t cid = g_fn_get_cid(msg);
        uint32_t mid = g_fn_get_mid(msg);
        if (cid == 0x3100u && mid == 0x768eu && g_fn_get_param && g_fn_prm_get_int) {
            const void *prm = g_fn_get_param(msg, 0x9983u);
            if (prm) {
                int val = g_fn_prm_get_int(prm);
                if (val == 0x450) g_is_mech = 1;
                else if (val == 0x451) g_is_mech = 0;
            }
        }
    }
    return g_orig_issue_async(obj_if, msg);
}

static void sync_shutter_mech_state(void)
{
    if (g_fn_is_silent_shutter) {
        g_is_mech = g_fn_is_silent_shutter() ? 0 : 1;
    }
}

static uint32_t my_issue_sync(void *obj_if, void *msg, void *reply)
{
    if (!g_in && g_s2_held && g_cur_dm != 0 && msg && g_fn_get_cid && g_fn_get_mid) {
        sync_shutter_mech_state();
        if (!g_is_mech) {
            uint32_t cid = g_fn_get_cid(msg);
            uint32_t mid = g_fn_get_mid(msg);
            if (cid == 0x3200u && mid == 0x204au && is_shooting_view() && g_shutter_on) {
                uint32_t now = elapsed_ms();
                if ((uint32_t)(now - g_s2_down_ms) >= 260u &&
                    (uint32_t)(now - g_last_play_ms) >= 105u) {
                    g_in = 1;
                    diag_event(2, 0);
                    (void)play_sound_id(g_selected_sound_id);
                    g_in = 0;
                }
            }
        }
    }
    return g_orig_issue_sync(obj_if, msg, reply);
}

static void *my_create_evt(void *self, uint32_t evt_id, uint8_t param)
{
    if (!g_in && (evt_id == 0x15010032u || evt_id == 0x15010031u)) {
        g_in = 1;
        uint32_t now = elapsed_ms();
        if (evt_id == 0x15010032u) {
            sync_shutter_mech_state();
            g_s2_held = 1;
            g_s2_down_ms = now;
            g_cur_dm = g_fn_get_drive_act ? g_fn_get_drive_act() : 0;
            diag_event(1, 0); /* Includes rejected views; do not broaden view allowlist. */
            if (!g_is_mech && is_shooting_view() && g_shutter_on) {
                (void)play_sound_id(g_selected_sound_id);
            }
        } else {
            g_s2_held = 0;
        }
        g_in = 0;
    }
    return g_orig_create_evt(self, evt_id, param);
}

static void patch_got(uint32_t got_addr, void *new_fn)
{
    (void)mprotect((void *)(got_addr & ~0xfffu), 4096, 3);
    *(uint32_t *)got_addr = (uint32_t)new_fn;
}

static int hook_thumb8(void *sym, const uint8_t exp[8], void *hook_fn, void **orig_out, uint8_t *tramp_slot)
{
    if (!sym || !tramp_slot) return 0;
    uint32_t addr = ((uint32_t)sym) & ~1u;
    if ((addr & 3u) != 0) return 0;
    const uint8_t *p = (const uint8_t *)addr;
    for (int i = 0; i < 8; ++i) {
        if (p[i] != exp[i]) return 0;
    }
    for (int i = 0; i < 8; ++i) tramp_slot[i] = p[i];
    tramp_slot[8] = 0xdf; tramp_slot[9] = 0xf8; tramp_slot[10] = 0x00; tramp_slot[11] = 0xf0;
    *(uint32_t *)(tramp_slot + 12) = (addr + 8u) | 1u;
    cache_flush((uint32_t)tramp_slot, (uint32_t)(tramp_slot + 16));
    *orig_out = (void *)((uint32_t)tramp_slot | 1u);

    (void)mprotect((void *)(addr & ~0xfffu), 4096, 7);
    uint8_t *dst = (uint8_t *)addr;
    dst[0] = 0xdf; dst[1] = 0xf8; dst[2] = 0x00; dst[3] = 0xf0;
    *(uint32_t *)(dst + 4) = (uint32_t)hook_fn;
    cache_flush(addr, addr + 8u);
    return 1;
}

int hook_entry(void)
{
    /* Offline artifact remains gated; dedicated live RAM build is explicit. */
    if (!g_v62_install_authorized) return -62;
    if (g_hooked) return 0;
    g_libobj_base = find_mod_rx_base("/libObj.so");
    if (!g_libobj_base) return -1;
    g_vu2_base = find_mod_rx_base("/viewUnified2.so");
    g_vu4_base = find_mod_rx_base("/viewUnified4.so");
    g_caution_base = find_mod_rx_base("/CautionConfig.so");

    void *real_async = dlsym(0, "_ZN3MWF5ObjIf17IssueCommandAsyncEPvPNS_6ObjMsgE");
    void *real_sync = dlsym(0, "_ZN3MWF5ObjIf16IssueCommandSyncEPvPNS_6ObjMsgES3_");
    g_fn_get_mid = (uint32_t (*)(const void *))dlsym(0, "_ZNK3MWF6ObjMsg12GetMessageIdEv");
    g_fn_get_cid = (uint32_t (*)(const void *))dlsym(0, "_ZNK3MWF6ObjMsg13GetCategoryIdEv");
    g_fn_get_param = (const void *(*)(const void *, uint32_t))dlsym(0, "_ZNK3MWF6ObjMsg8GetParamEj");
    g_fn_prm_get_int = (int (*)(const void *))dlsym(0, "_ZNK3MWF17ParamStd_TemplateIiLNS_5Param4TypeE7EE8GetValueEv");
    if (!real_async || !real_sync) return -2;

    if (g_vu2_base) {
        g_fn_get_drive_act = (int (*)(void))(g_vu2_base + 0x003c15d1u);
        /* CmnViewModelIfWrapper::getModelInfo(stillModelId, 0x6c, &p) -> key 0x293 == 2 (静音拍摄开=1, 机械快门=0) */
        g_fn_is_silent_shutter = (int (*)(void))(g_vu2_base + 0x004071e9u);
        sync_shutter_mech_state();
    }

    g_fs_get_drives = (uint32_t (*)(void))dlsym(0, "Fsys_GetMountDrives");
    g_fs_find_first = (int (*)(const char *, int, void *))dlsym(0, "Fsys_FindFirst");
    g_fs_find_next  = (int (*)(void *))dlsym(0, "Fsys_FindNext");
    g_fs_open       = (int (*)(const char *, void **, int))dlsym(0, "Fsys_Open");
    g_fs_read       = (int (*)(void *, void *, uint32_t))dlsym(0, "Fsys_Read");
    g_fs_close      = (int (*)(void *))dlsym(0, "Fsys_Close");

    g_fn_label_settext_direct = (void (*)(void *, const char *))(g_libobj_base + 0x3b9717u);

    sys_gettimeofday(&g_t0);
    sync_shutter_enable_from_file();

    g_sounds = (struct sound_slot_s *)mmap(0, MAX_SOUNDS * sizeof(struct sound_slot_s), 3, 0x22, -1, 0);
    if (g_sounds == (struct sound_slot_s *)-1) g_sounds = 0;
    g_work_buf = (uint8_t *)mmap(0, MAX_WAV_READ + 4096u, 3, 0x22, -1, 0);
    if (g_work_buf == (uint8_t *)-1) g_work_buf = 0;
    if (!g_sounds || !g_work_buf) return -4;
    load_builtin_sounds();
    /* Allow running touch & color LUT modules even when no optional custom audio banks are staged. */

    uint8_t *tramp = (uint8_t *)mmap(0, 4096, 7, 0x22, -1, 0);
    if (tramp == (uint8_t *)-1) return -3;

    g_orig_issue_async = (uint32_t (*)(void *, void *))real_async;
    g_orig_issue_sync = (uint32_t (*)(void *, void *, void *))real_sync;
    *(uint32_t *)(g_libobj_base + 0x121a844u) = (uint32_t)my_issue_async;
    *(uint32_t *)(g_libobj_base + 0x121b648u) = (uint32_t)my_issue_sync;

    void *real_vb = dlsym(0, "_ZN8ViewBase8openViewEPKcib");
    void *real_vm = dlsym(0, "_ZN13viewManagerIf8openViewEPKci");
    if (g_vu2_base && real_vb) {
        g_orig_vb_open = (void (*)(void *, const char *, int, int))real_vb;
        patch_got(g_vu2_base + 0x8cb090u, my_vb_open);
    }
    if (g_vu2_base && real_vm) {
        g_orig_vm_open = (void (*)(const char *, int))real_vm;
        patch_got(g_vu2_base + 0x8cc64cu, my_vm_open);
    }

    /* Hook 声音缓存槽位查询 */
    static const uint8_t exp_slot[8] = {0x2d, 0xe9, 0xf0, 0x41, 0x82, 0xb0, 0x0e, 0x46};
    int slot_ok = 0; /* No interception or writes to native sound slot state. */
    (void)exp_slot;

    /* Hook PAS_MenuListTab::updateTreeState 植入第 7 栏“附加功能” */
    static const uint8_t exp_ut[8] = {0xb0, 0xb5, 0x00, 0xf5, 0xc0, 0x35, 0x8a, 0xb0};
    int ut_ok = g_vu2_base ? hook_thumb8((void *)(g_vu2_base + 0x56e511u), exp_ut,
                                         my_update_tree, (void **)&g_orig_update_tree, tramp + 96) : 0;

    /* Hook GEN_Label::setText 拦截魔法资源 ID 转 UTF-8 直显 */
    static const uint8_t exp_lb[8] = {0xd0, 0xf8, 0xdc, 0x32, 0x2d, 0xe9, 0xf0, 0x41};
    int lb_ok = hook_thumb8((void *)(g_libobj_base + 0x3ba171u), exp_lb,
                            my_label_settext, (void **)&g_orig_label_settext, tramp + 128);

    /* Hook 二级选项确认提交（跳过不存在的 Flash SettingsWriter） */
    static const uint8_t exp_app[8] = {0xf8, 0xb5, 0x04, 0x46, 0x00, 0xaf, 0x15, 0x46};
    int app_ok = g_vu2_base ? hook_thumb8((void *)(g_vu2_base + 0x215cf5u), exp_app,
                                          my_apply_setting, (void **)&g_orig_apply_setting, tramp + 160) : 0;

    /* Hook InputService::createEvent 监听电子快门 S2 按下 */
    static const uint8_t orig_create_evt[10] = {
        0xf8, 0xb5, 0x10, 0x20, 0x00, 0xaf, 0x0e, 0x46, 0x15, 0x46
    };
    uint32_t target = g_libobj_base + 0x3c031eu;
    for (int i = 0; i < 10; ++i) tramp[i] = orig_create_evt[i];
    tramp[10] = 0x00; tramp[11] = 0xbf;
    tramp[12] = 0xdf; tramp[13] = 0xf8; tramp[14] = 0x00; tramp[15] = 0xf0;
    *(uint32_t *)(tramp + 16) = (target + 10u) | 1u;
    cache_flush((uint32_t)tramp, (uint32_t)(tramp + 20));
    g_orig_create_evt = (void *(*)(void *, uint32_t, uint8_t))((uint32_t)tramp | 1u);

    (void)mprotect((void *)(target & ~0xfffu), 4096, 7);
    uint8_t *dst = (uint8_t *)target;
    dst[0] = 0x00; dst[1] = 0xbf;
    dst[2] = 0xdf; dst[3] = 0xf8; dst[4] = 0x00; dst[5] = 0xf0;
    *(uint32_t *)(dst + 6) = (uint32_t)my_create_evt;
    cache_flush(target, target + 10);

    unsigned touch_probe_ok = install_touch_probe(tramp + 192);
#ifdef ENABLE_COLOR_LUT
    unsigned clut_ok = clut_lut_install(tramp + 1024u);
#endif
    g_hooked = 1;
    {
        char init_line[192];
#ifdef ENABLE_COLOR_LUT
        snprintf(init_line, sizeof(init_line),
                 "ram_mod ok bank=immutable slot_hook=%d ut=%d lb=%d app=%d tp=%u sel=%u pop=%u/%u belt=%u/9 mpop=%u/3 pb=%u/5 clut=%u vid=%x/%x/%x/%x/%x/%x\n",
                 slot_ok, ut_ok, lb_ok, app_ok, touch_probe_ok & 1, (touch_probe_ok >> 1) & 1,
                 (touch_probe_ok >> 2) & 1, (touch_probe_ok >> 3) & 1,
                 (unsigned)g_belt_hooks_ok, (unsigned)g_mpop_hooks_ok, (unsigned)g_pb_hooks_ok, clut_ok,
                 (unsigned)g_vid_singlepb, (unsigned)g_vid_zoompb, (unsigned)g_vid_indexpb,
                 (unsigned)g_vid_moviepb, (unsigned)g_vid_del_single, (unsigned)g_vid_stlrec);
#else
        snprintf(init_line, sizeof(init_line),
                 "ram_mod ok bank=immutable slot_hook=%d ut=%d lb=%d app=%d tp=%u sel=%u pop=%u/%u belt=%u/9 mpop=%u/3\n",
                 slot_ok, ut_ok, lb_ok, app_ok, touch_probe_ok & 1, (touch_probe_ok >> 1) & 1,
                 (touch_probe_ok >> 2) & 1, (touch_probe_ok >> 3) & 1,
                 (unsigned)g_belt_hooks_ok, (unsigned)g_mpop_hooks_ok);
#endif
        log_msg(init_line, 1);
    }
    return 0;
}

#ifdef ENABLE_OFFLINE_TEST
int32_t v64_test_x(uint32_t packed) { return touch_point_x(packed); }
int32_t v64_test_y(uint32_t packed) { return touch_point_y(packed); }
int v62_test_admit(uint32_t now) { return v62_admit(now); }
void v62_test_release(void) { __sync_lock_release(&g_play_gate); }
int v62_test_select(int idx) {
    g_sounds = (struct sound_slot_s *)1; g_builtin_cnt = 2;
    return apply_sound_slot(idx);
}
uint32_t v62_test_id(void) { return g_selected_sound_id; }
static uint32_t test_query(void *p, uint32_t id, uint32_t cat) {
    (void)p; (void)id; (void)cat; return 7;
}
uint32_t v62_test_query(void *p) {
    g_orig_slot_query = test_query; g_reload_sound = 1;
    return my_slot_query(p, 0x33, 0);
}
#ifdef ENABLE_COLOR_LUT
static uint8_t g_test_cap_pkts[256];
static uint32_t g_test_cap_total = 0;
static uint32_t g_test_cap_cnt = 0;
static int clut_test_liro_orig(void *ipc, const void *buf, uint32_t len, const void *p, uint32_t pl) {
    (void)ipc; (void)p; (void)pl;
    const uint8_t *src = (const uint8_t *)buf;
    for (uint32_t i = 0; i < len && g_test_cap_total < sizeof(g_test_cap_pkts); ++i) {
        g_test_cap_pkts[g_test_cap_total++] = src[i];
    }
    ++g_test_cap_cnt;
    return 0;
}
void clut_test_pkt(int lut_id, uint8_t out_64[64]) {
    struct clut_rgb_pkt_s rgb;
    struct clut_cd_pkt_s cd;
    struct clut_cc_pkt_s cc;
    clut_build_pkts(lut_id, &rgb, &cd, &cc);
    for (int i = 0; i < 64; ++i) out_64[i] = 0;
    const uint8_t *b1 = (const uint8_t *)&rgb;
    const uint8_t *b2 = (const uint8_t *)&cd;
    const uint8_t *b3 = (const uint8_t *)&cc;
    for (int i = 0; i < 27; ++i) out_64[i] = b1[i];
    for (int i = 0; i < 14; ++i) out_64[27 + i] = b2[i];
    for (int i = 0; i < 22; ++i) out_64[41 + i] = b3[i];
}
struct clut_test_mem_s {
    const uint8_t *buf;
    uint32_t len;
    uint32_t pos;
};
static int clut_test_mem_read(void *ctx, uint8_t *dst, uint32_t max_len) {
    struct clut_test_mem_s *m = (struct clut_test_mem_s *)ctx;
    if (!m || m->pos >= m->len) return 0;
    uint32_t rem = m->len - m->pos;
    uint32_t n = rem < max_len ? rem : max_len;
    for (uint32_t i = 0; i < n; ++i) dst[i] = m->buf[m->pos + i];
    m->pos += n;
    return (int)n;
}
int clut_test_compile_cube(const uint8_t *buf, uint32_t len, const char *name, uint8_t out_vals[64]) {
    struct clut_test_mem_s m = {buf, len, 0};
    struct clut_recipe_vals_s v;
    if (!clut_compile_cube_stream(clut_test_mem_read, &m, &v)) return -1;
    if (out_vals) {
        const uint8_t *src = (const uint8_t *)&v;
        for (size_t i = 0; i < 64; ++i) out_vals[i] = (i < sizeof(v)) ? src[i] : 0;
    }
    if (g_clut_sd_cnt < CLUT_SD_MAX) {
        int slot = 1 + CLUT_LUT_COUNT + g_clut_sd_cnt;
        g_clut_recipes[slot].v = v;
        clut_format_sd_title(g_clut_recipes[slot].title, sizeof(g_clut_recipes[slot].title), name ? name : "test.cube");
        ++g_clut_sd_cnt;
        clut_rebuild_menu_options();
        return slot;
    }
    return 0;
}
int clut_test_apply(void *ipc, int lut_id, uint8_t out_128[128]) {
    if (lut_id < 0 || lut_id >= clut_total_opt_cnt()) return -1;
    g_liro_ipc = ipc;
    g_orig_liro_send = clut_test_liro_orig;
    g_test_cap_cnt = 0;
    g_test_cap_total = 0;
    int rc = clut_apply_menu_choice(&g_clut_opts[lut_id]);
    for (uint32_t i = 0; i < 128u; ++i) out_128[i] = (i < g_test_cap_total) ? g_test_cap_pkts[i] : 0;
    return rc ? (int)g_test_cap_cnt : -2;
}
uint32_t clut_test_liro_guard(void *ipc, const uint8_t *buf, uint32_t len, uint8_t out_128[128]) {
    g_orig_liro_send = clut_test_liro_orig;
    g_test_cap_cnt = 0;
    g_test_cap_total = 0;
    (void)my_liro_send(ipc, buf, len, 0, 0);
    for (uint32_t i = 0; i < 128u; ++i) out_128[i] = (i < g_test_cap_total) ? g_test_cap_pkts[i] : 0;
    return g_test_cap_cnt | (g_test_cap_total << 8);
}
const char *clut_test_label(uint32_t res_id) {
    return lookup_magic_utf8(res_id);
}
#endif
#endif
