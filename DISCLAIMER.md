# Legal Disclaimer & Compliance Notice / 法律免责与合规声明

## 1. Independent Research Purpose / 独立技术研究目的

This repository (`ilce7rm3-ram-research`) is an **independent, non-commercial, open-source embedded systems research project** studying user-interface interoperability, touch input processing, and volatile-memory (RAM-only) DSP color pipeline parameters on personally owned ILCE-7RM3 (firmware V3.10) hardware.

本仓库（`ilce7rm3-ram-research`）是一个**独立、非商业的开源嵌入式系统研究项目**，用于研究个人合法拥有的 ILCE-7RM3（固件 V3.10）硬件设备上的界面互操作性、触摸输入处理机制与纯内存（Pure-RAM）DSP 色彩管线参数。

## 2. No Affiliation & Trademark Notice / 无官方隶属与商标归属声明

- This project is **NOT affiliated with, endorsed by, sponsored by, or authorized by** Sony Group Corporation, Sony Corporation, or any other camera or film manufacturer.
- All product names, model numbers, and trademarks mentioned solely for descriptive or compatibility identification purposes belong to their respective owners.
- All built-in color matrix presets in `src/color_lut_engine.h` use **original, neutral descriptive names** and mathematically parameterized DSP matrices; this repository does not distribute third-party film profiles, `.cube` files, or proprietary color tables.

- 本项目与 Sony Group Corporation、Sony Corporation 或任何其他相机/胶片厂商**无任何隶属、授权、赞助或认可关系**。
- 文档中仅作兼容性与客观描述用途提及的所有产品型号与商标均归其各自权利人所有。
- `src/color_lut_engine.h` 内置的色彩矩阵预设均采用**原创中性描述命名**及纯数学参数化矩阵；本仓库不分发任何第三方色彩配置文件、`.cube` 文件或专有查表数据。

## 3. Zero Proprietary Assets & Zero Circumvention / 零专有资产与零反规避红线

To respect intellectual property laws and applicable regulations (including interoperability principles such as 17 U.S.C. § 1201(f)):

为严格尊重知识产权与相关法律法规（参考互操作性研究合规原则）：

1. **No Proprietary Firmware or Binaries / 零原厂固件与二进制**：This repository contains **zero** firmware images, `.so` libraries, executables, disassembly dumps, symbols dumps, icons, fonts, or copyrighted audio/LUT assets.
2. **No Decryption, Signing Bypass, or Flash Modification / 零解密、零绕过、零 Flash 刷写**：This repository does **not** include firmware decryption keys, signature verification bypasses, bootloader unlocks, or persistent Flash flashing utilities.
3. **Volatile RAM-Only Architecture / 纯易失性内存架构**：All research code operates strictly in volatile memory (`/mnt/` tmpfs). Powering off the camera completely restores the device to its unmodified factory state.
4. **Safe-by-Default Build Gate / 默认安全熔断开关**：By default, `src/ram_mod_main.c` builds with live installation disabled (`hook_entry()` returns `-62`), and `scripts/deploy_ram.py` defaults to read-only preflight inspection.

## 4. Warranty & Assumption of Risk / 无担保与风险自负条款

THE CODE AND DOCUMENTATION ARE PROVIDED **"AS IS"**, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED. Running low-level memory experiments on embedded hardware carries inherent risks, including system hangs, unexpected reboots, or voiding manufacturer warranties.

You are solely responsible for ensuring that:
- You physically and legally own the target device;
- Your use complies with all applicable local laws and regulations;
- You accept full responsibility for any outcome resulting from compiling, testing, or executing this code.

本项目代码与文档均按**“原样”（AS IS）**提供，不附带任何明示或暗示担保。在嵌入式硬件上开展底层内存实验存在固有风险（包括但不限于系统卡死、异常重启、失去原厂保修等）。使用者须自行确保仅在个人合法拥有的自有设备上进行合规研究，并自行承担一切后果与风险。
