/* ILCE-7RM3 (V3.10) 纯内存非-PP DSP 色彩矩阵 + SD 卡 .cube 3D LUT 实时编译引擎
 * 约束：严禁写入任何机身 Flash 分区；仅运行于进程 RAM 与 /mnt/ram-mod tmpfs；断电自动恢复原厂。
 * 架构（零 PP 干涉、零创意风格类型干涉、原厂设置无损还原）：
 *   1) 挂载于 MENU 第 7 栏「附加功能」第 1 页：
 *      - 第 3 行「色彩/LUT引擎」：关闭(原厂直出) + 10 款中性色彩矩阵预设 + 最多 16 款 SD 卡导入 .cube LUT；
 *      - 第 4 行「导入SD卡LUT」：一键扫描 SD 卡 \LUT\*.cube 与 \PRIVATE\LUT\*.cube，机内最小二乘实时编译为硬件参数；
 *   2) 绝不发送、读取或拦截任何 0x4066 (Picture Profile) 或 0x4039 (创意风格类型)；
 *   3) 经由常驻主 DSP IPC (mbx=0x30001) 下发 7 条无副作用非-PP Liro 命令：
 *      - 0x40f3 SetRGBMatrixForLiro   (27B Q10=1024 3x3 混色矩阵 + enable)
 *      - 0x40f2 SetColorDepthForLiro  (14B R/G/B/C/M/Y 6色深度 -7..+7)
 *      - 0x40c8 SetColorCorrectForLiro(22B 双区色相/饱和精修 -127..+127)
 *      - 0x403a SetContrastForLiro    (9B  对比度 -3..+3)
 *      - 0x403b SetSaturationForLiro  (9B  全局饱和度 -3..+3)
 *      - 0x403c SetSharpnessForLiro   (9B  锐度 -3..+3)
 *      - 0x400d SetWBShiftForLiro     (10B 白平衡 A-B / G-M 偏移 -7..+7)
 *   4) 自动记录原厂基线 (contrast/sat/sharp/wb_ab/wb_gm)，选「关闭(原厂直出)」时精确归位恢复原厂；
 *   5) 拦截 0x4074 批量初始化并在 0x401b / 0x4055 / 0x4033 / 0x4090(1) 后自动重注当前激活预设。
 */
#ifndef COLOR_LUT_ENGINE_H
#define COLOR_LUT_ENGINE_H

#include <stddef.h>
#include <stdint.h>

#define CLUT_LUT_COUNT    10
#define CLUT_SD_MAX       16
#define CLUT_MAX_LUTS     (CLUT_LUT_COUNT + CLUT_SD_MAX)
#define CLUT_OPT_CNT      (CLUT_LUT_COUNT + 1)
#define CLUT_MAX_OPT_CNT  (CLUT_MAX_LUTS + 1)

#define MAGIC_ITEM_CLUT    0x7F000300u /* 列表主项：色彩/LUT引擎 */
#define MAGIC_CLUT_GUIDE   0x7F000301u /* 底部说明栏 */
#define MAGIC_ITEM_LUTSCN  0x7F000302u /* 列表主项：导入SD卡LUT */
#define MAGIC_OPT_LUTSCN   0x7F000303u /* 立即扫描 /LUT */
#define MAGIC_OPT_LUTBACK  0x7F000304u /* 返回 */
#define MAGIC_OPT_CLUT0    0x7F000310u /* +0..26: 关闭 + 10 款内置中性预设 + 16 款 SD 卡 .cube LUT */

#pragma pack(push, 1)
/* 27 字节 Liro 0x40f3 SetRGBMatrixForLiro 数据包 */
struct clut_rgb_pkt_s {
    uint8_t  tag;     /* 0x05 */
    uint8_t  pad01;   /* 0x00 */
    uint8_t  cmd_lo;  /* 0xf3 */
    uint8_t  cmd_hi;  /* 0x40 */
    uint8_t  tok[4];
    int16_t  m[9];    /* 3x3 有符号矩阵系数 (Q10=1024) */
    uint8_t  enable;  /* 0=关闭, 1=开启 */
};

/* 14 字节 Liro 0x40f2 SetColorDepthForLiro 数据包 */
struct clut_cd_pkt_s {
    uint8_t  tag;     /* 0x05 */
    uint8_t  pad01;   /* 0x00 */
    uint8_t  cmd_lo;  /* 0xf2 */
    uint8_t  cmd_hi;  /* 0x40 */
    uint8_t  tok[4];
    int8_t   cd[6];   /* R, G, B, C, M, Y (-7..+7) */
};

/* 22 字节 Liro 0x40c8 SetColorCorrectForLiro 数据包 */
struct clut_cc_pkt_s {
    uint8_t  tag;     /* 0x05 */
    uint8_t  pad01;   /* 0x00 */
    uint8_t  cmd_lo;  /* 0xc8 */
    uint8_t  cmd_hi;  /* 0x40 */
    uint8_t  tok[4];
    uint8_t  type;    /* 0=Off, 1=Revision, 2=Extract */
    uint8_t  ch;      /* 0=CH1, 1=CH2, 2=CH1+2 */
    uint16_t p1;      /* Phase1 (0..359) */
    uint8_t  r1;      /* Range1 (0..90) */
    uint8_t  s1;      /* Sat1   (0..127) */
    int8_t   rs1;     /* RevSat1 (-127..+127) */
    int8_t   rh1;     /* RevHue1 (-127..+127) */
    uint16_t p2;
    uint8_t  r2;
    uint8_t  s2;
    int8_t   rs2;
    int8_t   rh2;
};

/* 9 字节 Liro 0x403a(对比度) / 0x403b(饱和度) / 0x403c(锐度) 数据包 */
struct clut_u8_pkt_s {
    uint8_t  tag;     /* 0x05 */
    uint8_t  pad01;   /* 0x00 */
    uint8_t  cmd_lo;
    uint8_t  cmd_hi;  /* 0x40 */
    uint8_t  tok[4];
    int8_t   val;
};

/* 10 字节 Liro 0x400d SetWBShiftForLiro 数据包 */
struct clut_wb_pkt_s {
    uint8_t  tag;     /* 0x05 */
    uint8_t  pad01;   /* 0x00 */
    uint8_t  cmd_lo;  /* 0x0d */
    uint8_t  cmd_hi;  /* 0x40 */
    uint8_t  tok[4];
    int8_t   ab;      /* WB_SHIFT_LB: 正=A(琥珀暖), 负=B(蓝冷) */
    int8_t   gm;      /* WB_SHIFT_CC: 负=G(绿), 正=M(品红) */
};

/* 完整单款配方数值体（46 字节 packed，包含矩阵 + 6色深 + 双区校色 + 对比/饱和/锐度/WB偏移） */
struct clut_recipe_vals_s {
    int16_t  m[9];
    uint8_t  rgb_en;
    int8_t   cd[6];
    uint8_t  cc_type;
    uint8_t  cc_ch;
    uint16_t cc_p1;
    uint8_t  cc_r1;
    uint8_t  cc_s1;
    int8_t   cc_rs1;
    int8_t   cc_rh1;
    uint16_t cc_p2;
    uint8_t  cc_r2;
    uint8_t  cc_s2;
    int8_t   cc_rs2;
    int8_t   cc_rh2;
    int8_t   contrast; /* -3..+3 */
    int8_t   sat;      /* -3..+3 */
    int8_t   sharp;    /* -3..+3 */
    int8_t   wb_ab;    /* -7..+7 */
    int8_t   wb_gm;    /* -7..+7 */
    uint8_t  flags;    /* bit0=1: 强黑白 */
    uint8_t  pad;
};

/* 旧版 v1 热更新文件结构（40 字节/项，保持向后兼容） */
struct clut_recipe_v1_s {
    int16_t  m[9];
    uint8_t  rgb_en;
    int8_t   cd[6];
    uint8_t  cc_type;
    uint8_t  cc_ch;
    uint16_t cc_p1;
    uint8_t  cc_r1;
    uint8_t  cc_s1;
    int8_t   cc_rs1;
    int8_t   cc_rh1;
    uint16_t cc_p2;
    uint8_t  cc_r2;
    uint8_t  cc_s2;
    int8_t   cc_rs2;
    int8_t   cc_rh2;
    uint8_t  pad;
};

struct clut_tune_file_v2_s {
    char magic[4];    /* "CLUT" */
    uint32_t ver;     /* 2 */
    struct clut_recipe_vals_s items[CLUT_LUT_COUNT];
};
#pragma pack(pop)

struct clut_lut_recipe_s {
    char title[48];
    struct clut_recipe_vals_s v;
};

/* 10 款中性风格 DSP 色彩矩阵内置参数表（下标 0 为原厂关闭，1..10 为原创参数化风格矩阵，
 * 11..26 为从 SD 卡 \LUT\*.cube 动态导入编译的自定义 3D LUT） */
static struct clut_lut_recipe_s g_clut_recipes[CLUT_MAX_OPT_CNT] = {
    [0] = {
        .title = "关闭 (原厂直出)",
        .v = { .m = {0,0,0, 0,0,0, 0,0,0}, .rgb_en = 0u, .cd = {0,0,0,0,0,0}, .cc_type = 0u },
    },
    [1] = {
        /* 1. 冷青纪实：低饱和青蓝高光 + 纪实微反差 */
        .title = "01 冷青纪实",
        .v = {
            .m = {985, 87, -58,  64, 909, 59,  44, 101, 858}, .rgb_en = 1u,
            .cd = {2, 5, 1, 2, 2, 2},
            .cc_type = 1u, .cc_ch = 2u,
            .cc_p1 = 215u, .cc_r1 = 55u, .cc_s1 = 0u, .cc_rs1 = -42, .cc_rh1 = 18,
            .cc_p2 = 135u, .cc_r2 = 50u, .cc_s2 = 0u, .cc_rs2 = -18, .cc_rh2 = -12,
            .contrast = 1, .sat = -1, .sharp = -1, .wb_ab = 2, .wb_gm = -1, .flags = 0u,
        },
    },
    [2] = {
        /* 2. 复古负片：蓝通道混入约+40%绿、暖红高光、青绿暗部、强反差 */
        .title = "02 复古负片",
        .v = {
            .m = {868, 88, 134,  43, 868, 93,  -106, 411, 650}, .rgb_en = 1u,
            .cd = {-1, 4, 3, 4, 2, 2},
            .cc_type = 1u, .cc_ch = 2u,
            .cc_p1 = 155u, .cc_r1 = 55u, .cc_s1 = 0u, .cc_rs1 = -20, .cc_rh1 = 18,
            .cc_p2 = 15u,  .cc_r2 = 45u, .cc_s2 = 0u, .cc_rs2 = 16,  .cc_rh2 = -12,
            .contrast = 2, .sat = -1, .sharp = -1, .wb_ab = 2, .wb_gm = -1, .flags = 0u,
        },
    },
    [3] = {
        /* 3. 暖金怀旧：琥珀暖金高光、复古蓝青阴影 */
        .title = "03 暖金怀旧",
        .v = {
            .m = {894, 233, -33,  78, 822, 101,  -95, 272, 783}, .rgb_en = 1u,
            .cd = {1, 6, 1, 4, 2, 5},
            .cc_type = 1u, .cc_ch = 2u,
            .cc_p1 = 45u,  .cc_r1 = 55u, .cc_s1 = 0u, .cc_rs1 = 24,  .cc_rh1 = -10,
            .cc_p2 = 195u, .cc_r2 = 55u, .cc_s2 = 0u, .cc_rs2 = -16, .cc_rh2 = -14,
            .contrast = 1, .sat = 0, .sharp = -1, .wb_ab = 3, .wb_gm = 1, .flags = 0u,
        },
    },
    [4] = {
        /* 4. 写实通透：均衡立体还原与中性肤色过渡 */
        .title = "04 写实通透",
        .v = {
            .m = {862, 303, -75,  114, 881, 6,  44, 230, 695}, .rgb_en = 1u,
            .cd = {3, 5, 1, 3, 2, 5},
            .cc_type = 1u, .cc_ch = 2u,
            .cc_p1 = 135u, .cc_r1 = 50u, .cc_s1 = 0u, .cc_rs1 = 16, .cc_rh1 = 14,
            .cc_p2 = 60u,  .cc_r2 = 45u, .cc_s2 = 0u, .cc_rs2 = 18, .cc_rh2 = 8,
            .contrast = 1, .sat = 0, .sharp = 0, .wb_ab = 1, .wb_gm = 0, .flags = 0u,
        },
    },
    [5] = {
        /* 5. 鲜艳风光：高饱和高纯度高反差风光矩阵 */
        .title = "05 鲜艳风光",
        .v = {
            .m = {1180, -95, -55,  -55, 1175, -90,  -40, -85, 1185}, .rgb_en = 1u,
            .cd = {6, 5, 6, 4, 5, 4},
            .cc_type = 1u, .cc_ch = 0u,
            .cc_p1 = 300u, .cc_r1 = 45u, .cc_s1 = 0u, .cc_rs1 = 20, .cc_rh1 = -10,
            .contrast = 2, .sat = 2, .sharp = 1, .wb_ab = 0, .wb_gm = 1, .flags = 0u,
        },
    },
    [6] = {
        /* 6. 柔和人像：低反差温润肤色与淡雅明快色彩 */
        .title = "06 柔和人像",
        .v = {
            .m = {1046, 65, -94,  1, 1029, -13,  -23, 37, 1067}, .rgb_en = 1u,
            .cd = {-2, 3, -1, 0, -1, 1},
            .cc_type = 1u, .cc_ch = 0u,
            .cc_p1 = 25u, .cc_r1 = 45u, .cc_s1 = 0u, .cc_rs1 = 10, .cc_rh1 = -8,
            .contrast = -1, .sat = 0, .sharp = -1, .wb_ab = 1, .wb_gm = 1, .flags = 0u,
        },
    },
    [7] = {
        /* 7. 柔和电影：低反差低饱和电影宽容度风格 */
        .title = "07 柔和电影",
        .v = {
            .m = {944, 112, -21,  20, 970, 30,  11, 85, 921}, .rgb_en = 1u,
            .cd = {1, 4, 0, 2, 0, 1},
            .cc_type = 1u, .cc_ch = 2u,
            .cc_p1 = 200u, .cc_r1 = 65u, .cc_s1 = 0u, .cc_rs1 = -28, .cc_rh1 = 8,
            .cc_p2 = 135u, .cc_r2 = 50u, .cc_s2 = 0u, .cc_rs2 = -14, .cc_rh2 = 10,
            .contrast = -2, .sat = -2, .sharp = -2, .wb_ab = -1, .wb_gm = -1, .flags = 0u,
        },
    },
    [8] = {
        /* 8. 留银高反差：强银盐质感高反差大幅抽色 */
        .title = "08 留银高反差",
        .v = {
            .m = {602, 322, 91,  120, 841, 74,  92, 392, 504}, .rgb_en = 1u,
            .cd = {3, 5, 2, 1, 2, 1},
            .cc_type = 1u, .cc_ch = 0u,
            .cc_p1 = 220u, .cc_r1 = 75u, .cc_s1 = 0u, .cc_rs1 = -45, .cc_rh1 = 0,
            .contrast = 3, .sat = -2, .sharp = 1, .wb_ab = -1, .wb_gm = 0, .flags = 0u,
        },
    },
    [9] = {
        /* 9. 干练棚拍：干练通透棚拍与人文中性矩阵 */
        .title = "09 干练棚拍",
        .v = {
            .m = {973, 77, -24,  8, 1020, -8,  30, 7, 1002}, .rgb_en = 1u,
            .cd = {1, 2, 0, 2, 0, 1},
            .cc_type = 1u, .cc_ch = 0u,
            .cc_p1 = 150u, .cc_r1 = 45u, .cc_s1 = 0u, .cc_rs1 = -10, .cc_rh1 = 8,
            .contrast = 1, .sat = 0, .sharp = -1, .wb_ab = 1, .wb_gm = 0, .flags = 0u,
        },
    },
    [10] = {
        /* 10. 高反差黑白：Q10 灰度矩阵 + 6色深-7 + Extract 全消色 + 全局饱和-3 + 高反差+2 */
        .title = "10 高反差黑白",
        .v = {
            .m = {306, 604, 114,  306, 604, 114,  306, 604, 114}, .rgb_en = 1u,
            .cd = {-7, -7, -7, -7, -7, -7},
            .cc_type = 2u, .cc_ch = 0u,
            .cc_p1 = 0u, .cc_r1 = 0u, .cc_s1 = 0u, .cc_rs1 = -127, .cc_rh1 = 0,
            .contrast = 2, .sat = -3, .sharp = 1, .wb_ab = 0, .wb_gm = 0, .flags = 1u,
        },
    },
};

/* 运行态状态（100% 纯内存） */
static volatile int g_clut_lut_id = 0;       /* 0=关闭原厂, 1..10=内置预设, 11..26=SD卡.cube */
static volatile int g_clut_sd_cnt = 0;       /* 已从 SD 卡导入的 .cube 数量 (0..CLUT_SD_MAX) */
static volatile int g_clut_sd_scanned = 0;
static volatile int g_clut_reapply_pending = 0;
static volatile int g_in_clut_send = 0;
static void *volatile g_liro_ipc = 0;
static volatile uint32_t g_liro_last_token = 0x80000100u;
static volatile uint32_t g_liro_cap_cnt = 0;

/* 原厂基线快照（关闭 LUT 时精确恢复用户原始对比度/饱和度/锐度/白平衡偏移） */
static volatile int8_t g_clut_orig_contrast = 0;
static volatile int8_t g_clut_orig_sat = 0;
static volatile int8_t g_clut_orig_sharp = 0;
static volatile int8_t g_clut_orig_wb_ab = 0;
static volatile int8_t g_clut_orig_wb_gm = 0;

/* 永不被释放的主 Liro 通道 IPC 结构体：libObj+0xa1eeb2 实证 mbx_id=0x30001, hdr=0x20002 */
static uint32_t g_clut_static_ipc[6] = {
    0u, 0x00030001u, 0x00020002u, 0u, 0u, 0u
};

static int (*g_orig_liro_send)(void *, const void *, uint32_t, const void *, uint32_t) = 0;

/* 第 7 栏 第 1 页 第 3 行「色彩/LUT引擎」与 第 4 行「导入SD卡LUT」原厂设置节点池 */
static struct setting_node_s g_item_clut;
static struct setting_node_s g_clut_opts[CLUT_MAX_OPT_CNT];
static struct setting_node_s *g_clut_opt_ptrs[CLUT_MAX_OPT_CNT];
static struct prop_entry_s g_clut_opt_props[CLUT_MAX_OPT_CNT][3];
static struct prop_list_s g_clut_opt_pl[CLUT_MAX_OPT_CNT];
static struct prop_list_s g_clut_item_pl;
static const struct prop_entry_s g_clut_item_entries[7] = {
    {0x00u, 0u, MAGIC_ITEM_CLUT},
    {0x02u, 0u, 0xFFFFFFFFu},
    {0x06u, 0u, MAGIC_CLUT_GUIDE},
    {0x0bu, 1u, 2u},
    {0x0cu, 1u, 0u},
    {0x0eu, 1u, 0u},
    {0x20u, 1u, 0u},
};

static struct setting_node_s g_item_lutscn;
static struct setting_node_s g_lutscn_opts[2];
static struct setting_node_s *g_lutscn_opt_ptrs[2];
static const struct prop_entry_s g_lutscn_item_entries[7] = {
    {0x00u, 0u, MAGIC_ITEM_LUTSCN},
    {0x02u, 0u, 0xFFFFFFFFu},
    {0x06u, 0u, MAGIC_CLUT_GUIDE},
    {0x0bu, 1u, 2u},
    {0x0cu, 1u, 0u},
    {0x0eu, 1u, 0u},
    {0x20u, 1u, 0u},
};
static const struct prop_list_s g_lutscn_item_pl = { g_lutscn_item_entries, 7 };
static const struct prop_entry_s g_lutscn_opt0_entries[3] = {
    {0x00u, 0u, MAGIC_OPT_LUTSCN}, {0x0bu, 1u, 0u}, {0x0cu, 1u, 1u}
};
static const struct prop_entry_s g_lutscn_opt1_entries[3] = {
    {0x00u, 0u, MAGIC_OPT_LUTBACK}, {0x0bu, 1u, 0u}, {0x0cu, 1u, 1u}
};
static const struct prop_list_s g_lutscn_opt_pl[2] = {
    { g_lutscn_opt0_entries, 3 }, { g_lutscn_opt1_entries, 3 }
};

/* ==================== 零 libm 依赖浮点数学与 .cube 3D LUT 实时编译引擎 ==================== */

static int clamp_i(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static float clut_clampf(float v, float lo, float hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static float clut_fabsf(float v) { return v < 0.0f ? -v : v; }

static float clut_sqrtf(float x)
{
    if (x <= 0.0f) return 0.0f;
    float g = (x > 1.0f) ? x * 0.5f : 0.5f + x * 0.5f;
    for (int i = 0; i < 7; ++i) {
        if (g <= 1e-7f) return 0.0f;
        g = 0.5f * (g + x / g);
    }
    return g;
}

static int clut_roundi(float v)
{
    return (v >= 0.0f) ? (int)(v + 0.5f) : (int)(v - 0.5f);
}

static void clut_rgb_to_hsv(float r, float g, float b, float *oh, float *os, float *ov)
{
    float mx = r;
    if (g > mx) mx = g;
    if (b > mx) mx = b;
    float mn = r;
    if (g < mn) mn = g;
    if (b < mn) mn = b;
    float d = mx - mn;
    float h = 0.0f;
    if (d > 1e-5f) {
        if (mx == r) {
            h = 60.0f * ((g - b) / d);
            if (h < 0.0f) h += 360.0f;
        } else if (mx == g) {
            h = 60.0f * ((b - r) / d) + 120.0f;
        } else {
            h = 60.0f * ((r - g) / d) + 240.0f;
        }
    }
    if (h >= 360.0f) h -= 360.0f;
    if (h < 0.0f) h += 360.0f;
    *oh = h;
    *os = (mx > 1e-5f) ? (d / mx) : 0.0f;
    *ov = mx;
}

static float clut_ang_diff(float a, float b)
{
    float d = a - b;
    while (d > 180.0f) d -= 360.0f;
    while (d < -180.0f) d += 360.0f;
    return d;
}

/* 零 locale 依赖快速 ASCII 浮点解析，返回解析后的指针（失败返回 0） */
static const char *clut_parse_f32(const char *p, float *out)
{
    while (*p == ' ' || *p == '\t' || *p == '\r') ++p;
    int neg = 0;
    if (*p == '-') { neg = 1; ++p; }
    else if (*p == '+') { ++p; }
    int digits = 0;
    float val = 0.0f;
    while (*p >= '0' && *p <= '9') {
        val = val * 10.0f + (float)(*p - '0');
        ++p; ++digits;
    }
    if (*p == '.') {
        ++p;
        float frac = 0.1f;
        while (*p >= '0' && *p <= '9') {
            val += (float)(*p - '0') * frac;
            frac *= 0.1f;
            ++p; ++digits;
        }
    }
    if (!digits) return 0;
    if (*p == 'e' || *p == 'E') {
        ++p;
        int eneg = 0;
        if (*p == '-') { eneg = 1; ++p; }
        else if (*p == '+') { ++p; }
        int exp = 0;
        while (*p >= '0' && *p <= '9') {
            if (exp < 30) exp = exp * 10 + (*p - '0');
            ++p;
        }
        float scale = 1.0f;
        while (exp-- > 0) scale *= 10.0f;
        val = eneg ? (val / scale) : (val * scale);
    }
    *out = neg ? -val : val;
    return p;
}

/* 求解 3x3 对称正定系统 A * X = B（X、B 均为 3x3，列主元显式伴随求逆） */
static int clut_solve_3x3(const float A[3][3], const float B[3][3], float M_out[3][3])
{
    float c00 = A[1][1] * A[2][2] - A[1][2] * A[2][1];
    float c01 = A[1][2] * A[2][0] - A[1][0] * A[2][2];
    float c02 = A[1][0] * A[2][1] - A[1][1] * A[2][0];
    float det = A[0][0] * c00 + A[0][1] * c01 + A[0][2] * c02;
    if (clut_fabsf(det) < 1e-6f) return 0;
    float inv_det = 1.0f / det;
    float invA[3][3];
    invA[0][0] = c00 * inv_det;
    invA[0][1] = (A[0][2] * A[2][1] - A[0][1] * A[2][2]) * inv_det;
    invA[0][2] = (A[0][1] * A[1][2] - A[0][2] * A[1][1]) * inv_det;
    invA[1][0] = c01 * inv_det;
    invA[1][1] = (A[0][0] * A[2][2] - A[0][2] * A[2][0]) * inv_det;
    invA[1][2] = (A[0][2] * A[1][0] - A[0][0] * A[1][2]) * inv_det;
    invA[2][0] = c02 * inv_det;
    invA[2][1] = (A[0][1] * A[2][0] - A[0][0] * A[2][1]) * inv_det;
    invA[2][2] = (A[0][0] * A[1][1] - A[0][1] * A[1][0]) * inv_det;
    /* M_out = (invA * B)^T -> M_out[out_c][in_c] */
    for (int oc = 0; oc < 3; ++oc) {
        for (int ic = 0; ic < 3; ++ic) {
            float s = 0.0f;
            for (int k = 0; k < 3; ++k) s += invA[ic][k] * B[k][oc];
            M_out[oc][ic] = s;
        }
    }
    return 1;
}

/* 静态采样缓存（729 个均匀格点 x 6 float = 17.5KB）与流式读取缓冲（4KB），零 malloc */
#define CUBE_MAX_SAMPLES 729
static float g_cube_samp[CUBE_MAX_SAMPLES][6];
static uint8_t g_cube_io_buf[4096];

/* 流式编译任意标准 .cube 3D LUT (支持 5..65 尺寸) 为 7 通道 DSP 硬件配方 */
static int clut_compile_cube_stream(int (*read_cb)(void *ctx, uint8_t *dst, uint32_t max_len),
                                    void *ctx, struct clut_recipe_vals_s *out)
{
    if (!read_cb || !out) return 0;
    uint8_t *ob = (uint8_t *)out;
    for (size_t i = 0; i < sizeof(*out); ++i) ob[i] = 0;

    int lut_size = 0;
    int total_pts = 0;
    int idx = 0;
    int samp_cnt = 0;
    int samp_stride = 1;

    float XtX[3][3] = {{0}};
    float XtY[3][3] = {{0}};
    float w_sum = 0.0f;

    /* 灰阶轴线性回归统计 & 饱和度统计 */
    float g_cnt = 0.0f, g_sx = 0.0f, g_sy = 0.0f, g_sxx = 0.0f, g_sxy = 0.0f;
    float g_rb_sum = 0.0f, g_gm_sum = 0.0f;
    float chr_in_s = 0.0f, chr_out_s = 0.0f, chr_cnt = 0.0f;

    char line[160];
    int lpos = 0;
    int eof = 0;
    uint32_t bpos = 0, blen = 0;

    while (!eof) {
        if (bpos >= blen) {
            int n = read_cb(ctx, g_cube_io_buf, sizeof(g_cube_io_buf));
            if (n <= 0) {
                eof = 1;
            } else {
                bpos = 0;
                blen = (uint32_t)n;
            }
        }
        while (bpos < blen || (eof && lpos > 0)) {
            char c = (bpos < blen) ? (char)g_cube_io_buf[bpos++] : '\n';
            if (c == '\r') continue;
            if (c != '\n') {
                if (lpos < (int)sizeof(line) - 1) line[lpos++] = c;
                continue;
            }
            line[lpos] = '\0';
            lpos = 0;

            const char *p = line;
            while (*p == ' ' || *p == '\t') ++p;
            if (*p == '\0' || *p == '#') continue;

            if (p[0] == 'L' && p[1] == 'U' && p[2] == 'T' && p[3] == '_' &&
                p[4] == '3' && p[5] == 'D' && p[6] == '_' && p[7] == 'S' &&
                p[8] == 'I' && p[9] == 'Z' && p[10] == 'E') {
                float szf = 0.0f;
                if (clut_parse_f32(p + 11, &szf)) {
                    int sz = clut_roundi(szf);
                    if (sz >= 5 && sz <= 65) {
                        lut_size = sz;
                        total_pts = sz * sz * sz;
                        samp_stride = (sz > 9) ? ((sz - 1) / 8) : 1;
                        if (samp_stride < 1) samp_stride = 1;
                    }
                }
                continue;
            }
            if ((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) continue;
            if (lut_size <= 0 || idx >= total_pts) continue;
            if (!((p[0] >= '0' && p[0] <= '9') || p[0] == '-' || p[0] == '+' || p[0] == '.')) continue;

            int sz = lut_size;
            int ri = idx % sz;
            int gi = (idx / sz) % sz;
            int bi = idx / (sz * sz);
            ++idx;

            int is_gray = (ri == gi && gi == bi);
            int on_grid = ((ri % samp_stride) == 0 || ri == sz - 1) &&
                          ((gi % samp_stride) == 0 || gi == sz - 1) &&
                          ((bi % samp_stride) == 0 || bi == sz - 1);
            if (!on_grid && !is_gray) continue;

            float yr = 0.0f, yg = 0.0f, yb = 0.0f;
            const char *p1 = clut_parse_f32(p, &yr);
            const char *p2 = p1 ? clut_parse_f32(p1, &yg) : 0;
            const char *p3 = p2 ? clut_parse_f32(p2, &yb) : 0;
            if (!p3) continue;

            float inv_n = 1.0f / (float)(sz - 1);
            float xr = (float)ri * inv_n;
            float xg = (float)gi * inv_n;
            float xb = (float)bi * inv_n;
            yr = clut_clampf(yr, 0.0f, 1.0f);
            yg = clut_clampf(yg, 0.0f, 1.0f);
            yb = clut_clampf(yb, 0.0f, 1.0f);

            if (on_grid) {
                float lum_x = 0.2126f * xr + 0.7152f * xg + 0.0722f * xb;
                float w = (lum_x > 0.08f && lum_x < 0.92f) ? 1.0f : 0.15f;
                float xl[3] = { xr * xr, xg * xg, xb * xb };
                float yl[3] = { yr * yr, yg * yg, yb * yb };

                for (int i = 0; i < 3; ++i) {
                    float wxi = w * xl[i];
                    for (int j = 0; j < 3; ++j) {
                        XtX[i][j] += wxi * xl[j];
                        XtY[i][j] += wxi * yl[j];
                    }
                }
                w_sum += w;
                if (samp_cnt < CUBE_MAX_SAMPLES) {
                    g_cube_samp[samp_cnt][0] = xr;
                    g_cube_samp[samp_cnt][1] = xg;
                    g_cube_samp[samp_cnt][2] = xb;
                    g_cube_samp[samp_cnt][3] = yr;
                    g_cube_samp[samp_cnt][4] = yg;
                    g_cube_samp[samp_cnt][5] = yb;
                    ++samp_cnt;
                }
            }

            /* 灰阶对角线统计（对比度斜率与灰平衡暖冷/绿品偏移） */
            if (is_gray && xr > 0.14f && xr < 0.86f) {
                float lum_y = 0.2126f * yr + 0.7152f * yg + 0.0722f * yb;
                g_cnt += 1.0f;
                g_sx += xr;
                g_sy += lum_y;
                g_sxx += xr * xr;
                g_sxy += xr * lum_y;
                g_rb_sum += (yr - yb);
                g_gm_sum += (yg - 0.5f * (yr + yb));
            }
        }
        if (eof) break;
    }

    if (lut_size <= 0 || idx < total_pts / 2 || w_sum < 1.0f) return 0;

    /* 1. 岭正则化最小二乘求解最优 3x3 线性混色矩阵 M */
    float lam = 0.0015f * w_sum;
    for (int i = 0; i < 3; ++i) {
        XtX[i][i] += lam;
        XtY[i][i] += lam;
    }
    float M[3][3] = {{1,0,0},{0,1,0},{0,0,1}};
    if (!clut_solve_3x3(XtX, XtY, M)) return 0;

    float rs0 = M[0][0] + M[0][1] + M[0][2];
    float rs1 = M[1][0] + M[1][1] + M[1][2];
    float rs2 = M[2][0] + M[2][1] + M[2][2];
    float mean_gain = 0.299f * rs0 + 0.587f * rs1 + 0.114f * rs2;
    if (mean_gain > 0.25f) {
        float inv_g = 1.0f / mean_gain;
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                M[r][c] *= inv_g;
    }

    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            out->m[r * 3 + c] = (int16_t)clamp_i(clut_roundi(M[r][c] * 1024.0f), -1800, 2200);
        }
    }
    out->rgb_en = 1u;

    /* 2. 基于抽样点计算饱和度、黑白判定、6 色深残差与 12 桶双主色偏区 */
    static const float cd_angles[6] = { 0.0f, 120.0f, 240.0f, 180.0f, 300.0f, 60.0f };
    float cd_ds[6] = {0}, cd_dv[6] = {0};
    int cd_n[6] = {0};

    float bk_dh[12] = {0}, bk_ds[12] = {0};
    int bk_n[12] = {0};

    for (int k = 0; k < samp_cnt; ++k) {
        float xr = g_cube_samp[k][0], xg = g_cube_samp[k][1], xb = g_cube_samp[k][2];
        float yr = g_cube_samp[k][3], yg = g_cube_samp[k][4], yb = g_cube_samp[k][5];

        float hx, sx, vx, hy, sy, vy;
        clut_rgb_to_hsv(xr, xg, xb, &hx, &sx, &vx);
        clut_rgb_to_hsv(yr, yg, yb, &hy, &sy, &vy);

        if (sx > 0.25f && vx > 0.20f && vx < 0.88f) {
            chr_in_s += sx;
            chr_out_s += sy;
            chr_cnt += 1.0f;
        }
        if (sx < 0.30f || vx < 0.20f || vx > 0.90f) continue;

        /* 矩阵预测值 */
        float xl0 = xr * xr, xl1 = xg * xg, xl2 = xb * xb;
        float pr = clut_sqrtf(clut_clampf(M[0][0]*xl0 + M[0][1]*xl1 + M[0][2]*xl2, 0.0f, 1.0f));
        float pg = clut_sqrtf(clut_clampf(M[1][0]*xl0 + M[1][1]*xl1 + M[1][2]*xl2, 0.0f, 1.0f));
        float pb = clut_sqrtf(clut_clampf(M[2][0]*xl0 + M[2][1]*xl1 + M[2][2]*xl2, 0.0f, 1.0f));
        float hp, sp, vp;
        clut_rgb_to_hsv(pr, pg, pb, &hp, &sp, &vp);

        float ds = sy - sp;
        float dv = vy - vp;
        float dh = clut_ang_diff(hy, hp);

        for (int a = 0; a < 6; ++a) {
            if (clut_fabsf(clut_ang_diff(hx, cd_angles[a])) < 28.0f) {
                cd_ds[a] += ds;
                cd_dv[a] += dv;
                ++cd_n[a];
            }
        }
        int bi = ((int)(hx + 15.0f) / 30) % 12;
        if (bi < 0) bi += 12;
        bk_dh[bi] += dh;
        bk_ds[bi] += ds;
        ++bk_n[bi];
    }

    /* 3. 灰阶对比度斜率与白平衡偏移 */
    if (g_cnt >= 3.0f) {
        float denom = g_cnt * g_sxx - g_sx * g_sx;
        if (denom > 1e-5f) {
            float slope = (g_cnt * g_sxy - g_sx * g_sy) / denom;
            out->contrast = (int8_t)clamp_i(clut_roundi((slope - 1.0f) * 7.5f), -3, 3);
        }
        float avg_rb = g_rb_sum / g_cnt;
        float avg_gm = g_gm_sum / g_cnt;
        out->wb_ab = (int8_t)clamp_i(clut_roundi(avg_rb * 45.0f), -5, 5);
        out->wb_gm = (int8_t)clamp_i(clut_roundi(-avg_gm * 55.0f), -5, 5);
    }

    float avg_out_s = (chr_cnt > 1.0f) ? (chr_out_s / chr_cnt) : 0.5f;
    float avg_in_s  = (chr_cnt > 1.0f) ? (chr_in_s / chr_cnt) : 0.5f;

    /* 判定是否为纯黑白 LUT */
    if (chr_cnt >= 10.0f && avg_out_s < 0.035f) {
        out->flags = 1u;
        out->sat = -3;
        for (int i = 0; i < 6; ++i) out->cd[i] = -7;
        out->cc_type = 2u; /* Extract 零范围强消色 */
        out->cc_ch = 0u;
        out->cc_p1 = 0u; out->cc_r1 = 0u; out->cc_s1 = 0u; out->cc_rs1 = -127; out->cc_rh1 = 0;
        return 1;
    }

    float sat_ratio = avg_out_s / (avg_in_s > 0.05f ? avg_in_s : 0.5f);
    out->sat = (int8_t)clamp_i(clut_roundi((sat_ratio - 1.0f) * 6.0f), -3, 3);
    out->sharp = (out->contrast < 0) ? -1 : 0;

    for (int a = 0; a < 6; ++a) {
        if (cd_n[a] >= 3) {
            float mds = cd_ds[a] / (float)cd_n[a];
            float mdv = cd_dv[a] / (float)cd_n[a];
            out->cd[a] = (int8_t)clamp_i(clut_roundi(mds * 16.0f - mdv * 12.0f), -7, 7);
        }
    }

    /* 挑出残差能量最大的 2 个独立色相扇区 (间隔 >= 60 度) 写入 0x40c8 */
    int best1 = -1, best2 = -1;
    float sc1 = 8.0f, sc2 = 8.0f;
    float b_dh[12] = {0}, b_ds[12] = {0}, b_sc[12] = {0};
    for (int i = 0; i < 12; ++i) {
        if (bk_n[i] >= 3) {
            b_dh[i] = bk_dh[i] / (float)bk_n[i];
            b_ds[i] = bk_ds[i] / (float)bk_n[i];
            b_sc[i] = clut_fabsf(b_dh[i]) * 1.4f + clut_fabsf(b_ds[i]) * 95.0f;
            if (b_sc[i] > sc1) { sc1 = b_sc[i]; best1 = i; }
        }
    }
    if (best1 >= 0) {
        for (int i = 0; i < 12; ++i) {
            if (bk_n[i] >= 3 && clut_fabsf(clut_ang_diff((float)(i * 30), (float)(best1 * 30))) >= 60.0f) {
                if (b_sc[i] > sc2) { sc2 = b_sc[i]; best2 = i; }
            }
        }
        out->cc_type = 1u;
        out->cc_ch = (best2 >= 0) ? 2u : 0u;
        out->cc_p1 = (uint16_t)(best1 * 30);
        out->cc_r1 = 50u;
        out->cc_s1 = 0u;
        out->cc_rs1 = (int8_t)clamp_i(clut_roundi(b_ds[best1] * 120.0f), -64, 64);
        out->cc_rh1 = (int8_t)clamp_i(clut_roundi(b_dh[best1] * 1.6f), -48, 48);
        if (best2 >= 0) {
            out->cc_p2 = (uint16_t)(best2 * 30);
            out->cc_r2 = 50u;
            out->cc_s2 = 0u;
            out->cc_rs2 = (int8_t)clamp_i(clut_roundi(b_ds[best2] * 120.0f), -64, 64);
            out->cc_rh2 = (int8_t)clamp_i(clut_roundi(b_dh[best2] * 1.6f), -48, 48);
        }
    }
    return 1;
}

/* ==================== Liro 7 通道打包与安全下发 ==================== */

static int is_main_pipe_cmd(uint16_t cmd)
{
    return cmd == 0x4074u || cmd == 0x4055u || cmd == 0x401bu ||
           cmd == 0x4033u || cmd == 0x40f3u || cmd == 0x40f2u ||
           cmd == 0x40c8u || cmd == 0x4090u || cmd == 0x4102u ||
           cmd == 0x400du || cmd == 0x403au || cmd == 0x403bu || cmd == 0x403cu;
}

static int clut_total_opt_cnt(void)
{
    int n = 1 + CLUT_LUT_COUNT + g_clut_sd_cnt;
    if (n > CLUT_MAX_OPT_CNT) n = CLUT_MAX_OPT_CNT;
    return n;
}

/* 可选：若存在 /mnt/ram-mod/color_tune.bin 则热更新内置 10 款配方参数（仅 RAM tmpfs，不写 Flash） */
static void clut_try_reload_tune_file(void)
{
#ifndef ENABLE_OFFLINE_TEST
    int fd = open("/mnt/ram-mod/color_tune.bin", 0, 0);
    if (fd < 0) return;
    struct clut_tune_file_v2_s tf;
    ptrdiff_t n = read(fd, &tf, sizeof(tf));
    close(fd);
    if (n == (ptrdiff_t)sizeof(tf) &&
        tf.magic[0] == 'C' && tf.magic[1] == 'L' &&
        tf.magic[2] == 'U' && tf.magic[3] == 'T' &&
        tf.ver == 2u) {
        for (int i = 0; i < CLUT_LUT_COUNT; ++i) {
            g_clut_recipes[i + 1].v = tf.items[i];
        }
    }
#endif
}

static void clut_stamp_token(uint8_t *pkt)
{
    uint32_t t = (g_liro_last_token + 1u) | 0x80000000u;
    g_liro_last_token = t;
    pkt[4] = (uint8_t)(t & 0xffu);
    pkt[5] = (uint8_t)((t >> 8) & 0xffu);
    pkt[6] = (uint8_t)((t >> 16) & 0xffu);
    pkt[7] = (uint8_t)((t >> 24) & 0xffu);
}

static void clut_build_pkts(int lut_id, struct clut_rgb_pkt_s *rgb,
                            struct clut_cd_pkt_s *cd, struct clut_cc_pkt_s *cc)
{
    uint8_t *p1 = (uint8_t *)rgb;
    uint8_t *p2 = (uint8_t *)cd;
    uint8_t *p3 = (uint8_t *)cc;
    for (size_t i = 0; i < sizeof(*rgb); ++i) p1[i] = 0;
    for (size_t i = 0; i < sizeof(*cd); ++i) p2[i] = 0;
    for (size_t i = 0; i < sizeof(*cc); ++i) p3[i] = 0;

    rgb->tag = 0x05u; rgb->cmd_lo = 0xf3u; rgb->cmd_hi = 0x40u;
    cd->tag  = 0x05u; cd->cmd_lo  = 0xf2u; cd->cmd_hi  = 0x40u;
    cc->tag  = 0x05u; cc->cmd_lo  = 0xc8u; cc->cmd_hi  = 0x40u;

    if (lut_id <= 0 || lut_id >= clut_total_opt_cnt()) return;

    const struct clut_recipe_vals_s *v = &g_clut_recipes[lut_id].v;
    for (int i = 0; i < 9; ++i) rgb->m[i] = v->m[i];
    rgb->enable = v->rgb_en ? 1u : 0u;
    for (int i = 0; i < 6; ++i) cd->cd[i] = (int8_t)clamp_i(v->cd[i], -7, 7);
    cc->type = v->cc_type <= 2u ? v->cc_type : 0u;
    cc->ch   = v->cc_ch <= 2u ? v->cc_ch : 0u;
    cc->p1   = (uint16_t)clamp_i((int)v->cc_p1, 0, 359);
    cc->r1   = (uint8_t)clamp_i((int)v->cc_r1, 0, 90);
    cc->s1   = (uint8_t)clamp_i((int)v->cc_s1, 0, 127);
    cc->rs1  = (int8_t)clamp_i((int)v->cc_rs1, -127, 127);
    cc->rh1  = (int8_t)clamp_i((int)v->cc_rh1, -127, 127);
    cc->p2   = (uint16_t)clamp_i((int)v->cc_p2, 0, 359);
    cc->r2   = (uint8_t)clamp_i((int)v->cc_r2, 0, 90);
    cc->s2   = (uint8_t)clamp_i((int)v->cc_s2, 0, 127);
    cc->rs2  = (int8_t)clamp_i((int)v->cc_rs2, -127, 127);
    cc->rh2  = (int8_t)clamp_i((int)v->cc_rh2, -127, 127);
}

static int clut_send_active_on(void *ipc, int lut_id)
{
    if (!ipc || !g_orig_liro_send) return -1;
    struct clut_rgb_pkt_s rgb;
    struct clut_cd_pkt_s cd;
    struct clut_cc_pkt_s cc;
    clut_build_pkts(lut_id, &rgb, &cd, &cc);

    struct clut_u8_pkt_s p_ct = {0x05u, 0u, 0x3au, 0x40u, {0}, g_clut_orig_contrast};
    struct clut_u8_pkt_s p_sa = {0x05u, 0u, 0x3bu, 0x40u, {0}, g_clut_orig_sat};
    struct clut_u8_pkt_s p_sh = {0x05u, 0u, 0x3cu, 0x40u, {0}, g_clut_orig_sharp};
    struct clut_wb_pkt_s p_wb = {0x05u, 0u, 0x0du, 0x40u, {0}, g_clut_orig_wb_ab, g_clut_orig_wb_gm};

    if (lut_id > 0 && lut_id < clut_total_opt_cnt()) {
        const struct clut_recipe_vals_s *v = &g_clut_recipes[lut_id].v;
        p_ct.val = (int8_t)clamp_i((int)g_clut_orig_contrast + (int)v->contrast, -3, 3);
        p_sa.val = (v->flags & 1u) ? -3 : (int8_t)clamp_i((int)g_clut_orig_sat + (int)v->sat, -3, 3);
        p_sh.val = (int8_t)clamp_i((int)g_clut_orig_sharp + (int)v->sharp, -3, 3);
        p_wb.ab  = (int8_t)clamp_i((int)g_clut_orig_wb_ab + (int)v->wb_ab, -7, 7);
        p_wb.gm  = (int8_t)clamp_i((int)g_clut_orig_wb_gm + (int)v->wb_gm, -7, 7);
    }

    g_in_clut_send = 1;
    clut_stamp_token((uint8_t *)&rgb);
    int rc1 = g_orig_liro_send(ipc, &rgb, (uint32_t)sizeof(rgb), 0, 0);
    clut_stamp_token((uint8_t *)&cd);
    int rc2 = g_orig_liro_send(ipc, &cd, (uint32_t)sizeof(cd), 0, 0);
    clut_stamp_token((uint8_t *)&cc);
    int rc3 = g_orig_liro_send(ipc, &cc, (uint32_t)sizeof(cc), 0, 0);
    clut_stamp_token((uint8_t *)&p_ct);
    int rc4 = g_orig_liro_send(ipc, &p_ct, (uint32_t)sizeof(p_ct), 0, 0);
    clut_stamp_token((uint8_t *)&p_sa);
    int rc5 = g_orig_liro_send(ipc, &p_sa, (uint32_t)sizeof(p_sa), 0, 0);
    clut_stamp_token((uint8_t *)&p_sh);
    int rc6 = g_orig_liro_send(ipc, &p_sh, (uint32_t)sizeof(p_sh), 0, 0);
    clut_stamp_token((uint8_t *)&p_wb);
    int rc7 = g_orig_liro_send(ipc, &p_wb, (uint32_t)sizeof(p_wb), 0, 0);
    g_in_clut_send = 0;
    return rc1 | rc2 | rc3 | rc4 | rc5 | rc6 | rc7;
}

/* 当且仅当用户处于 PP=关 (pp[0x35]==0) 但残留了早期探针 TestB 的 color_mode=8(BW) 时，原地净化为原厂 PP=关 标准彩色 */
static int clut_clean_pp_off_bw_pkt(uint8_t *pp)
{
    if (pp[0] == 0x05u && pp[2] == 0x66u && pp[3] == 0x40u &&
        pp[0x35] == 0u && pp[8] == 8u) {
        for (uint32_t k = 8u; k <= 0x35u; ++k) pp[k] = 0u;
        pp[8]    = 6u; /* 0x502 VALUEID_PP_COLOR_STD_STL (拍照标准彩色) */
        pp[9]    = 8u; /* color_lvl = 8 */
        pp[0x18] = 1u; /* 0x1b5 bg_rng = Mid */
        pp[0x1a] = 5u; /* 0x50b VALUEID_PP_GAMMA_STD_STL (拍照标准伽马) */
        pp[0x1c] = 4u; /* knee_max = 4 */
        pp[0x1d] = 1u; /* 0x1be knee_sense = Mid */
        pp[0x1e] = 8u; /* knee_pt = 8 */
        pp[0x24] = 7u; /* det_lim = 7 */
        pp[0x35] = 0u; /* 0x50c pp_mode = OFF */
        return 1;
    }
    return 0;
}

#ifndef ENABLE_OFFLINE_TEST
static uint32_t *clut_get_objcam_param_ptr(uint32_t db_ptr, uint32_t pid)
{
    if (db_ptr < 0x00010000u || pid < 0x9500u || pid >= 0xa0f0u) return 0;
    uint32_t pobj = *(uint32_t *)(db_ptr + (pid - 0x9500u) * 4u);
    if (pobj < 0x00010000u) return 0;
    return (uint32_t *)pobj;
}

static void clut_set_objcam_param(uint32_t db_ptr, uint32_t pid, uint32_t val)
{
    uint32_t *p = clut_get_objcam_param_ptr(db_ptr, pid);
    if (p) *p = val;
}

/* 纯 RAM 复原早期探针 TestB 在 PP=关 槽位残留的 0x504(BW) 黑白值，绝不改任何已开启的 PP1..PP10 或创意风格 */
static void clut_repair_pp_off_bw_in_ram(void)
{
    if (!g_libobj_base || !g_orig_liro_send) return;
    uint32_t db_ptr = *(uint32_t *)(g_libobj_base + 0x012d56d8u + 0x18c4u);
    uint32_t *p_en = clut_get_objcam_param_ptr(db_ptr, 0x9a53u);
    uint32_t *p_cm = clut_get_objcam_param_ptr(db_ptr, 0x9673u);
    if (p_en && *p_en == 0x50cu && p_cm && *p_cm == 0x504u) {
        static const uint16_t k_offs[14] = {
            0x00u, 0x0fu, 0x10u, 0x11u, 0x12u, 0x13u, 0x14u,
            0x15u, 0x16u, 0x17u, 0x18u, 0x19u, 0x1bu, 0x1cu
        };
        static const uint32_t k_vals[14] = {
            0x502u, 0u, 0x1b5u, 0u, 0x50bu, 0x1bbu, 4u,
            0x1beu, 8u, 0u, 0x1c0u, 0u, 0x1c2u, 7u
        };
        for (int i = 0; i < 14; ++i) {
            clut_set_objcam_param(db_ptr, 0x9673u + k_offs[i], k_vals[i]);
            clut_set_objcam_param(db_ptr, 0x9692u + k_offs[i], k_vals[i]);
        }
        uint8_t pp_clean[54];
        for (int i = 0; i < 54; ++i) pp_clean[i] = 0u;
        pp_clean[0] = 0x05u; pp_clean[2] = 0x66u; pp_clean[3] = 0x40u;
        pp_clean[8] = 8u;
        (void)clut_clean_pp_off_bw_pkt(pp_clean);
        g_in_clut_send = 1;
        clut_stamp_token(pp_clean);
        int rc_pp = g_orig_liro_send((void *)g_clut_static_ipc, pp_clean, 54u, 0, 0);
        g_in_clut_send = 0;
        int rc_rst = clut_send_active_on((void *)g_clut_static_ipc, 0);
        char l[96];
        snprintf(l, sizeof(l), "REPAIR: PP_OFF BW(0x504)->STD_STL(0x502) rc_pp=%d rc_rst=%d\n",
                 rc_pp, rc_rst);
        log_msg(l, 0);
    }
}
#endif

/* SendLiroCmd 底层钩子：记录原厂基线并在 0x4074 / LiveView 重启后自动补发当前激活 LUT，绝不触碰创意风格类型与 PP */
static int my_liro_send(void *ipc, const void *buf, uint32_t len, const void *p3, uint32_t p4)
{
    const uint8_t *b = (const uint8_t *)buf;
    if (g_in_clut_send || !buf || p3 != 0 || len < 8u || b[0] != 0x05u) {
        return g_orig_liro_send(ipc, buf, len, p3, p4);
    }

    uint16_t cmd = (uint16_t)b[2] | ((uint16_t)b[3] << 8);
    uint32_t tok = (uint32_t)b[4] | ((uint32_t)b[5] << 8) |
                   ((uint32_t)b[6] << 16) | ((uint32_t)b[7] << 24);
    if ((tok & 0x80000000u) && tok > g_liro_last_token && tok < 0x90000000u) {
        g_liro_last_token = tok;
    }

    /* 记录原厂对比度/饱和度/锐度/白平衡偏移基线 */
    if (cmd == 0x403au && len == 9u)       g_clut_orig_contrast = (int8_t)b[8];
    else if (cmd == 0x403bu && len == 9u)  g_clut_orig_sat      = (int8_t)b[8];
    else if (cmd == 0x403cu && len == 9u)  g_clut_orig_sharp    = (int8_t)b[8];
    else if (cmd == 0x400du && len == 10u) {
        g_clut_orig_wb_ab = (int8_t)b[8];
        g_clut_orig_wb_gm = (int8_t)b[9];
    }

    if (cmd == 0x4074u && len >= 0x284u) {
        if (clut_clean_pp_off_bw_pkt((uint8_t *)buf + 0x24eu)) {
#ifndef ENABLE_OFFLINE_TEST
            clut_repair_pp_off_bw_in_ram();
#endif
        }
    } else if (cmd == 0x4066u && len == 54u) {
        if (clut_clean_pp_off_bw_pkt((uint8_t *)buf)) {
#ifndef ENABLE_OFFLINE_TEST
            clut_repair_pp_off_bw_in_ram();
#endif
        }
    }

    int is_main = is_main_pipe_cmd(cmd);
#ifdef ENABLE_OFFLINE_TEST
    if (is_main && ipc) {
        if (g_liro_ipc != ipc) {
            g_liro_ipc = ipc;
            if (g_clut_lut_id > 0) g_clut_reapply_pending = 1;
        }
    }
#else
    if ((uint32_t)ipc >= 0x00010000u) {
        const uint32_t *w = (const uint32_t *)ipc;
        if (w[1] == 0x00030001u && w[2] == 0x00020002u && w[0] != 0u && g_clut_static_ipc[0] == 0u) {
            g_clut_static_ipc[0] = w[0];
        }
    }
    if (!g_liro_ipc) g_liro_ipc = (void *)g_clut_static_ipc;
#endif

    if (g_clut_lut_id > 0 && cmd == 0x4074u) {
        g_clut_reapply_pending = 2; /* 2=待 0x401b 与 0x4090(1) 双重确保 */
    }

    int rc = g_orig_liro_send(ipc, buf, len, p3, p4);

    if (g_clut_lut_id > 0 && g_clut_reapply_pending > 0 && is_main) {
        if (cmd == 0x401bu || cmd == 0x4055u || cmd == 0x4033u) {
            g_clut_reapply_pending = (cmd == 0x401bu) ? 1 : 0;
            (void)clut_send_active_on((void *)g_liro_ipc, g_clut_lut_id);
        } else if (cmd == 0x4090u && len >= 9u && b[8] == 1u) {
            g_clut_reapply_pending = 0;
            (void)clut_send_active_on((void *)g_liro_ipc, g_clut_lut_id);
        }
    }
    return rc;
}

/* ==================== SD 卡 .cube 3D LUT 扫描与机内动态挂载 ==================== */

static int clut_fsys_read_cb(void *ctx, uint8_t *dst, uint32_t max_len)
{
    if (!g_fs_read || !ctx) return 0;
    return g_fs_read(ctx, dst, max_len);
}

static void clut_rebuild_menu_options(void);
static void clut_sync_menu_selection(void);

static void clut_format_sd_title(char *dst, size_t dst_sz, const char *filename)
{
    if (!dst || dst_sz < 8) return;
    dst[0] = '['; dst[1] = 'S'; dst[2] = 'D'; dst[3] = ']'; dst[4] = ' ';
    size_t pos = 5;
    size_t len = 0;
    while (filename[len]) ++len;
    /* 去掉 .cube 后缀 */
    if (len > 5 && ends_with_ci(filename, ".cube")) len -= 5;
    for (size_t i = 0; i < len && pos + 1 < dst_sz; ++i) {
        dst[pos++] = filename[i];
    }
    dst[pos] = '\0';
}

static void clut_import_one_cube(const char *full_path, const char *short_name)
{
    if (!g_fs_open || !g_fs_read || !g_fs_close) return;
    if (g_clut_sd_cnt >= CLUT_SD_MAX) return;
    void *fh = 0;
    if (g_fs_open(full_path, &fh, 1) != 0 || !fh) return;
    int slot = 1 + CLUT_LUT_COUNT + g_clut_sd_cnt;
    struct clut_recipe_vals_s compiled;
    int ok = clut_compile_cube_stream(clut_fsys_read_cb, fh, &compiled);
    g_fs_close(fh);
    if (ok) {
        g_clut_recipes[slot].v = compiled;
        clut_format_sd_title(g_clut_recipes[slot].title, sizeof(g_clut_recipes[slot].title), short_name);
        ++g_clut_sd_cnt;
#ifndef ENABLE_OFFLINE_TEST
        char l[140];
        snprintf(l, sizeof(l), "SD LUT[%d]: %s M=[%d,%d,%d|%d,%d,%d|%d,%d,%d] ct=%d sa=%d wb=%d,%d\n",
                 slot, g_clut_recipes[slot].title,
                 (int)compiled.m[0], (int)compiled.m[1], (int)compiled.m[2],
                 (int)compiled.m[3], (int)compiled.m[4], (int)compiled.m[5],
                 (int)compiled.m[6], (int)compiled.m[7], (int)compiled.m[8],
                 (int)compiled.contrast, (int)compiled.sat, (int)compiled.wb_ab, (int)compiled.wb_gm);
        log_msg(l, 0);
#endif
    }
}

static void clut_scan_sd_dir(char drive_ch, const char *sub_pat, const char *dir_prefix)
{
    if (!g_fs_find_first || !g_fs_find_next || !g_work_buf) return;
    uint8_t *fbuf = g_work_buf + MAX_WAV_READ;
    char pat[64];
    snprintf(pat, sizeof(pat), "%c:%s", drive_ch, sub_pat);
    for (int k = 0; k < 2560; ++k) fbuf[k] = 0;
    int ff = g_fs_find_first(pat, 0x3f, fbuf);
    if (ff != 0) return;

    for (int iter = 0; iter < 128 && g_clut_sd_cnt < CLUT_SD_MAX; ++iter) {
        const char *nm = (const char *)(fbuf + 0x4a2);
        if (nm[0] && nm[0] != '.' && ends_with_ci(nm, ".cube")) {
            char full[128];
            snprintf(full, sizeof(full), "%c:%s%s", drive_ch, dir_prefix, nm);
            clut_import_one_cube(full, nm);
        }
        if (g_fs_find_next(fbuf) != 0) break;
    }
}

static void clut_scan_sd_luts(void)
{
    g_clut_sd_cnt = 0;
    uint32_t drives = g_fs_get_drives ? g_fs_get_drives() : 0;
    for (int b = 1; b < 26; ++b) {
        if ((drives & (1u << b)) == 0) continue;
        char ch = (char)('A' + b);
        clut_scan_sd_dir(ch, "\\LUT\\*", "\\LUT\\");
        clut_scan_sd_dir(ch, "\\PRIVATE\\LUT\\*", "\\PRIVATE\\LUT\\");
    }
    if (g_clut_lut_id >= clut_total_opt_cnt()) g_clut_lut_id = 0;
    g_clut_sd_scanned = 1;
    clut_rebuild_menu_options();
#ifndef ENABLE_OFFLINE_TEST
    char l[96];
    snprintf(l, sizeof(l), "SD LUT scan drives=0x%x imported=%d\n", drives, g_clut_sd_cnt);
    log_msg(l, 0);
#endif
}

/* ==================== 菜单第 7 栏 第 1 页 第 3/4 行接入 ==================== */

static const char *clut_lookup_utf8(uint32_t res_id)
{
    if (res_id == MAGIC_ITEM_CLUT)   return "色彩/LUT引擎";
    if (res_id == MAGIC_CLUT_GUIDE)  return "纯内存DSP色彩矩阵与SD卡.cube导入·不改原厂PP";
    if (res_id == MAGIC_ITEM_LUTSCN) return "导入SD卡LUT";
    if (res_id == MAGIC_OPT_LUTSCN)  return "立即扫描 /LUT";
    if (res_id == MAGIC_OPT_LUTBACK) return "返回";
    if (res_id >= MAGIC_OPT_CLUT0 && res_id < MAGIC_OPT_CLUT0 + CLUT_MAX_OPT_CNT) {
        int idx = (int)(res_id - MAGIC_OPT_CLUT0);
        if (idx < clut_total_opt_cnt()) return g_clut_recipes[idx].title;
    }
    return 0;
}

static void clut_rebuild_menu_options(void)
{
    int cnt = clut_total_opt_cnt();
    for (int i = 0; i < cnt; ++i) {
        struct setting_node_s *opt = &g_clut_opts[i];
        g_clut_opt_props[i][0] = (struct prop_entry_s){0x00u, 0u, (uint32_t)(MAGIC_OPT_CLUT0 + (uint32_t)i)};
        g_clut_opt_props[i][1] = (struct prop_entry_s){0x0bu, 1u, 0u};
        g_clut_opt_props[i][2] = (struct prop_entry_s){0x0cu, 1u, 1u};
        g_clut_opt_pl[i].entries = g_clut_opt_props[i];
        g_clut_opt_pl[i].count = 3;

        opt->vptr = g_base_node_vptr;
        opt->subnodes = 0;
        opt->sub_cnt = 0;
        opt->props = &g_clut_opt_pl[i];
        opt->parent = &g_item_clut;
        opt->depth = 5;
        opt->selected_sr = -1;
        opt->sel_idx = i + 1;
        opt->idx = i + 1;
        opt->state = (i == g_clut_lut_id) ? 2 : 1;
        g_clut_opt_ptrs[i] = opt;
    }
    g_item_clut.subnodes = g_clut_opt_ptrs;
    g_item_clut.sub_cnt = cnt;
    g_item_clut.selected_sr = g_clut_lut_id + 1;
}

static void clut_init_menu_item(void *base_vptr, struct setting_node_s *pg,
                                struct setting_node_s **item_slots, int slot_idx)
{
    g_clut_item_pl.entries = g_clut_item_entries;
    g_clut_item_pl.count = 7;

    g_item_clut.vptr = base_vptr;
    g_item_clut.props = &g_clut_item_pl;
    g_item_clut.parent = pg;
    g_item_clut.depth = 4;
    g_item_clut.sel_idx = slot_idx + 1;
    g_item_clut.idx = slot_idx + 1;
    g_item_clut.state = 1;
    clut_rebuild_menu_options();
    item_slots[slot_idx] = &g_item_clut;

    /* 第 4 行：导入SD卡LUT */
    for (int k = 0; k < 2; ++k) {
        g_lutscn_opts[k].vptr = base_vptr;
        g_lutscn_opts[k].subnodes = 0;
        g_lutscn_opts[k].sub_cnt = 0;
        g_lutscn_opts[k].props = (struct prop_list_s *)&g_lutscn_opt_pl[k];
        g_lutscn_opts[k].parent = &g_item_lutscn;
        g_lutscn_opts[k].depth = 5;
        g_lutscn_opts[k].selected_sr = -1;
        g_lutscn_opts[k].sel_idx = k + 1;
        g_lutscn_opts[k].idx = k + 1;
        g_lutscn_opts[k].state = (k == 0) ? 2 : 1;
        g_lutscn_opt_ptrs[k] = &g_lutscn_opts[k];
    }
    g_item_lutscn.vptr = base_vptr;
    g_item_lutscn.subnodes = g_lutscn_opt_ptrs;
    g_item_lutscn.sub_cnt = 2;
    g_item_lutscn.props = (struct prop_list_s *)&g_lutscn_item_pl;
    g_item_lutscn.parent = pg;
    g_item_lutscn.depth = 4;
    g_item_lutscn.selected_sr = 1;
    g_item_lutscn.sel_idx = slot_idx + 2;
    g_item_lutscn.idx = slot_idx + 2;
    g_item_lutscn.state = 1;
    item_slots[slot_idx + 1] = &g_item_lutscn;
}

static void clut_sync_menu_selection(void)
{
    int cnt = clut_total_opt_cnt();
    int cur = g_clut_lut_id;
    if (cur < 0 || cur >= cnt) cur = 0;
    g_item_clut.sub_cnt = cnt;
    g_item_clut.selected_sr = cur + 1;
    for (int i = 0; i < cnt; ++i) {
        g_clut_opts[i].state = (i == cur) ? 2 : 1;
    }
    g_item_lutscn.selected_sr = 1;
    g_lutscn_opts[0].state = 2;
    g_lutscn_opts[1].state = 1;
}

static int clut_apply_menu_choice(struct setting_node_s *opt)
{
    if (opt == &g_lutscn_opts[0]) {
        clut_scan_sd_luts();
        clut_sync_menu_selection();
        return 1;
    }
    if (opt == &g_lutscn_opts[1]) {
        clut_sync_menu_selection();
        return 1;
    }
    int cnt = clut_total_opt_cnt();
    if (opt >= &g_clut_opts[0] && opt < &g_clut_opts[cnt]) {
        int idx = (int)(opt - &g_clut_opts[0]);
        clut_try_reload_tune_file();
        g_clut_lut_id = idx;
        g_clut_reapply_pending = (idx > 0 && !g_liro_ipc) ? 2 : 0;
        clut_sync_menu_selection();
        int rc = g_liro_ipc ? clut_send_active_on(g_liro_ipc, idx) : -1;
#ifndef ENABLE_OFFLINE_TEST
        char l[112];
        snprintf(l, sizeof(l), "MENU: ColorLUT -> [%d] %s ipc=%p rc=%d\n",
                 idx, g_clut_recipes[idx].title, g_liro_ipc, rc);
        log_msg(l, 0);
#else
        (void)rc;
#endif
        return 1;
    }
    return 0;
}

static unsigned clut_lut_install(uint8_t *tramp)
{
    unsigned ok = 0;
    static const uint8_t exp_liro[8] = {0x2d, 0xe9, 0xf0, 0x47, 0x82, 0xb0, 0x00, 0xaf};
#ifndef ENABLE_OFFLINE_TEST
    g_liro_ipc = (void *)g_clut_static_ipc;
#endif
    if (g_libobj_base && hook_thumb8((void *)(g_libobj_base + 0x00ad21f5u), exp_liro,
                                     my_liro_send, (void **)&g_orig_liro_send, tramp)) {
        ok |= 1u;
#ifndef ENABLE_OFFLINE_TEST
        clut_repair_pp_off_bw_in_ram();
#endif
    }
    return ok;
}

#endif /* COLOR_LUT_ENGINE_H */
