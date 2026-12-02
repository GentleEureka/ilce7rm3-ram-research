# ILCE-7RM3 Pure-RAM UI, Touch & DSP Color Pipeline Research

[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![Architecture: ARMv7-A Thumb-2](https://img.shields.io/badge/Arch-ARMv7--A%20Thumb--2-orange.svg)](#architecture)
[![Mode: Volatile RAM Only](https://img.shields.io/badge/Persistence-Pure%20RAM%20%2F%20Zero%20Flash-brightgreen.svg)](SECURITY.md)
[![Offline Tests: 41+ Unicorn ARM](https://img.shields.io/badge/Unicorn%20ARM%20Tests-41%2B%20PASS-success.svg)](#offline-emulation-tests)

> **Important Legal Notice / 重要合规声明**
>
> This is an **independent, non-commercial embedded systems research project** intended strictly for educational study and personal interoperability research on user-owned ILCE-7RM3 (firmware V3.10) hardware.
> - **Zero proprietary firmware, binaries, audio files, or `.cube` LUT assets** are included in this repository.
> - **Zero persistent Flash writes, firmware decryption, or signature bypasses** exist anywhere in this codebase.
> - Everything runs in **volatile RAM (`/mnt/` tmpfs)** and disappears completely upon power-off.
> - Please read [DISCLAIMER.md](DISCLAIMER.md) and [SECURITY.md](SECURITY.md) before using any code.

---

## 项目简介 (Overview)

本项目记录并开源了针对 **ILCE-7RM3（固件 V3.10，ARMv7-A Linux + glibc 2.11.2 嵌入式平台）** 的纯内存（Pure-RAM / tmpfs）交互扩展与色彩管线研究代码与离线 ARM Unicorn 仿真验证套件。

所有功能均在纯易失性内存中运行，**绝不刷写机身 Flash、绝不修改原厂系统分区，关机断电即可 100% 恢复原厂状态**。

### 核心研究进展 (Current Progress)

| 模块 | 状态 | 核心能力 | 离线 ARM 仿真验证 |
| :--- | :---: | :--- | :---: |
| **1. 原厂级 MENU 第 7 栏扩展框架** | ✅ 已实机验证 | 复用原生节点树与矢量字体渲染，支持 UTF-8 简体中文与 6 页自定义扩展槽位 | ABI / 安全熔断全检 |
| **2. 全局菜单 + Fn 一步直达触摸引擎** | ✅ 已实机验证 | 主菜单 7 大 Tab、二级列表弹窗、Fn 12 宫格、左侧竖条 Belt 零中间帧一步直达 + 灰行防翻页保护 | 14/14 PASS |
| **3. 全层级照片/视频回放触摸与双指缩放** | ✅ 已实机验证 | 单张回放左右滑切图、原厂双击放大保真、视频封面点播、缩略图 `0x150c0000` 双通道解锁直达与左栏切组、删除确认框禁触防误删、零阻塞双指缩放引擎（含 1.0x 铁闸防过冲） | 20/20 PASS |
| **4. 纯内存非-PP DSP 色彩矩阵 & 机内 `.cube` 编译器** | ✅ 已实机验证 | 7 通道非-PP Liro DSP 实时控制（10 款原创中性风格预设 + SD 卡 `/LUT/*.cube` 零 `libm` 机内最小二乘实时编译，绝不覆盖原厂 PP/创意风格） | 7/7 PASS |
| **5. 自定义静音电子快门音效框架** | ✅ 已实机验证 | 仅静音电子快门触发，机械快门绝对静默；支持双槽位自定义音频（不附带任何第三方音源） | ABI / 门控全检 |
| **6. 自动焦点包围（Focus Bracketing）** | 🚧 规划中 | 计划研究镜头对焦步进驱动接口与自动景深合成连拍 | 待开发 |

---

## 系统架构 (Architecture)

```mermaid
flowchart TD
    subgraph Host["离线开发与仿真验证 (Host PC)"]
        SRC["C 源码 (src/)"] --> ZIG["Zig ARMv7-A 交叉编译\n(scripts/build.py)"]
        ZIG --> SAFE["ram_mod_safe.so\n默认熔断 (-62)"]
        ZIG --> TEST["ram_mod_test.so\n离线仿真版"]
        TEST --> UNI["ARM Unicorn 机器码仿真\n(tests/, 41+ 测试)"]
    end

    subgraph RAM["设备纯易失性内存 (Volatile RAM /mnt/ tmpfs)"]
        MAIN["ram_mod_main.c\nMENU Tab7 框架 + 快门音效门控"]
        TOUCH["touch_nav_engine.h\n菜单/Fn/回放/缩略图/双指缩放"]
        CLUT["color_lut_engine.h\n7 通道 DSP + .cube 最小二乘编译器"]
        MAIN --> TOUCH
        MAIN --> CLUT
    end

    RAM -. "断电即清空\n零 Flash 写入" .-> STOCK["100% 恢复原厂状态"]
```

更详细的技术原理解析（视图栈监控、双通道触摸坐标解码 `0x11013001` / `0x150c0000`、零阻塞双指缩放、Liro DSP 7 通道协议与最小二乘 `.cube` 实时编译算法）请参阅 [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)。

---

## 仓库目录结构 (Repository Layout)

```text
ilce7rm3-ram-research/
├── LICENSE                         # MIT 开源许可证
├── DISCLAIMER.md                   # 中英双语法律免责与商标声明
├── SECURITY.md                     # Pure-RAM 安全红线与熔断机制说明
├── README.md                       # 项目总览与快速开始
├── docs/
│   └── ARCHITECTURE.md             # 完整纯内存架构与技术研究笔记
├── src/
│   ├── ram_mod_main.c              # 主模块：Tab7 原生菜单节点树、安全熔断(-62)、电子快门音效框架
│   ├── touch_nav_engine.h          # 全局菜单 / Fn / 全回放 / 缩略图 0x150c0000 / 双指缩放引擎
│   ├── color_lut_engine.h          # 纯内存 7 通道 DSP 色彩引擎 & 零 libm .cube 3D LUT 编译器
│   └── tools/
│       ├── mem_peek.c              # 标准 Linux /proc/<pid>/mem 只读调试观察工具
│       └── so_inject.c             # 标准 Linux ARM32 ptrace dlopen 临时加载器
├── scripts/
│   ├── build.py                    # 统一交叉编译脚本（默认仅构建离线安全版与测试版）
│   ├── a7shell.py                  # 外部开源 PMCA Service Shell 轻量封装（硬锁只允许 /mnt/）
│   └── deploy_ram.py               # 纯内存实验部署脚本（默认只读预检，需显式风险确认）
└── tests/
    ├── run_all_tests.py            # 一键运行全部离线 ARM Unicorn 仿真测试
    ├── test_abi_safety.py          # ELF / glibc 2.4 ABI 约束与默认拒绝安装 (-62) 校验
    ├── test_playback_touch_unicorn.py  # 20 项回放/缩略图/0x150c0000/双指缩放 ARM 仿真测试
    ├── test_color_lut_unicorn.py       # 7 项 DSP 色彩矩阵 & 合成 .cube 编译 ARM 仿真测试
    ├── test_belt_unicorn.py            # 7 项 Belt / Popup 控件 ARM 仿真测试
    └── test_instant_tap_unicorn.py     # 7 项主菜单 / Fn 一步直达 ARM 仿真测试
```

---

## 离线编译与 ARM Unicorn 仿真复现 (Offline Build & Emulation Tests)

无需连接真实相机即可在 PC 上完整编译 ARMv7-A Thumb-2 机器码并运行全部 **41+ 项 Unicorn CPU 仿真测试**。

### 1. 环境准备

- **Python 3.10+** 及依赖：
  ```bash
  pip install unicorn pyelftools
  ```
- **Zig 编译器（推荐 0.13+）**：用于零配置交叉编译 `arm-linux-gnueabi` 目标（可通过环境变量 `ZIG_BIN` 指定，或在 `PATH` 中可见）。
- **目标 ABI 链接存根（可选 / 外部提供）**：
  - 本仓库不附带任何原厂共享库。若需按实机 glibc 2.11.2 ABI 链接，请自行从您合法拥有的设备或兼容的 `arm-linux-gnueabi` sysroot 提供 `libc.so.6` 与 `libdl.so.2`，并通过环境变量 `A7R3_SYSROOT_LIB` 指定所在目录。

### 2. 编译离线安全版与仿真测试版

```bash
export ZIG_BIN=/path/to/zig
export A7R3_SYSROOT_LIB=/path/to/arm-glibc-2.11-lib
python scripts/build.py
```

默认构建仅输出以下两个离线产物至 `build/`（已被 `.gitignore` 屏蔽）：
- `build/ram_mod_safe.so`：默认熔断关闭，`hook_entry()` 直接返回 `-62`；
- `build/ram_mod_test.so`：包含离线测试导出符号，专供 Unicorn 仿真验证。

> 仅当您充分理解并自愿承担风险、在自有设备上进行纯内存研究时，方可通过 `--enable-live-ram` 显式构建 `build/ram_mod_live.so`。

### 3. 运行全部 ARM Unicorn 离线仿真测试

```bash
python tests/run_all_tests.py
```

预期全部 5 个测试套件（ABI 安全门控 + 20 项回放/缩略图/缩放 + 7 项 DSP/LUT 编译 + 7 项 Belt/Popup + 7 项一步直达）全绿通过。

---

## 开源致谢与外部依赖说明 (Acknowledgements)

- 离线 CPU 仿真基于开源项目 [Unicorn Engine](https://www.unicorn-engine.org/) 与 [pyelftools](https://github.com/eliben/pyelftools)。
- `scripts/a7shell.py` 依赖用户自行独立安装的外部开源项目 [Sony-PMCA-RE](https://github.com/ma1co/Sony-PMCA-RE)（其版权与许可证归原作者所有，本仓库不包含其源码）。
