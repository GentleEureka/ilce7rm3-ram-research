#!/usr/bin/env python3
"""离线交叉编译脚本：将 src/ram_mod_main.c 编译为 ARMv7-A Thumb-2 ELF 共享库。

安全特性：
- 默认仅构建离线安全版（ram_mod_safe.so，hook_entry 返回 -62 拒绝安装）、
  离线仿真测试版（ram_mod_test.so）与带调试符号的仿真版（ram_mod_debug.so）；
- 仅当用户显式传入 --enable-live-ram 时，才构建启用 ENABLE_LIVE_RAM 的内存运行版；
- 绝不包含或自动下载任何原厂固件；依赖外部环境变量 ZIG_BIN 与 A7R3_SYSROOT_LIB。
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
SRC_DIR = REPO_ROOT / 'src'
BUILD_DIR = REPO_ROOT / 'build'


def find_zig(cli_zig: str | None) -> Path:
    candidates = [
        cli_zig,
        os.environ.get('ZIG_BIN'),
        shutil.which('zig'),
    ]
    for item in candidates:
        if item:
            p = Path(item)
            if p.is_file():
                return p
    raise SystemExit(
        '错误：未找到 Zig 编译器。请将 zig 加入 PATH，或设置环境变量 ZIG_BIN / 传入 --zig。'
    )


def find_sysroot_libs(cli_sysroot: str | None) -> tuple[Path, Path]:
    sysroot_str = cli_sysroot or os.environ.get('A7R3_SYSROOT_LIB')
    if not sysroot_str:
        raise SystemExit(
            '错误：未指定目标 ABI 链接库目录。请设置环境变量 A7R3_SYSROOT_LIB 或传入 --sysroot-lib，\n'
            '目录中须包含兼容 arm-linux-gnueabi (glibc 2.11) 的 libc.so.6/libc-2.11.2.so 与 libdl.so.2/libdl-2.11.2.so。'
        )
    lib_dir = Path(sysroot_str)
    libc = next((lib_dir / n for n in ('libc-2.11.2.so', 'libc.so.6') if (lib_dir / n).is_file()), None)
    libdl = next((lib_dir / n for n in ('libdl-2.11.2.so', 'libdl.so.2') if (lib_dir / n).is_file()), None)
    if not libc or not libdl:
        raise SystemExit(f'错误：在 {lib_dir} 中未同时找到 libc 与 libdl 共享库。')
    return libdl, libc


def strip_dt_relcount(path: Path) -> None:
    """移除旧版 glibc 2.11 ld.so 不兼容的 DT_RELCOUNT (0x6ffffffa) 动态表条目。"""
    data = bytearray(path.read_bytes())
    (shoff,) = struct.unpack_from('<I', data, 32)
    stride, count = struct.unpack_from('<HH', data, 46)
    for i in range(count):
        fields = struct.unpack_from('<10I', data, shoff + i * stride)
        if fields[1] != 6:  # SHT_DYNAMIC
            continue
        offset, size = fields[4:6]
        entries = []
        for pos in range(offset, offset + size, 8):
            tag, value = struct.unpack_from('<II', data, pos)
            if tag == 0:
                break
            if tag != 0x6FFFFFFA:
                entries.append((tag, value))
        entries.extend([(0, 0)] * (size // 8 - len(entries)))
        for idx, pair in enumerate(entries):
            struct.pack_into('<II', data, offset + idx * 8, *pair)
    path.write_bytes(data)


def compile_variant(
    zig: Path,
    libdl: Path,
    libc: Path,
    out: Path,
    *,
    offline_test: bool = False,
    live_ram: bool = False,
    debug_syms: bool = False,
) -> Path:
    out.parent.mkdir(parents=True, exist_ok=True)
    args = [
        str(zig), 'cc',
        '-target', 'thumb-linux-gnueabi',
        '-mcpu=cortex_a9-d32-neon-vfp3+vfp3d16',
        '-mfloat-abi=softfp',
        '-std=c11', '-Os', '-ffreestanding', '-fno-builtin', '-fPIC',
        '-fno-stack-protector', '-nostdlib', '-shared', '-Wall', '-Wextra',
        '-DENABLE_COLOR_LUT',
    ]
    if offline_test:
        args.append('-DENABLE_OFFLINE_TEST')
    if live_ram:
        args.append('-DENABLE_LIVE_RAM')
    if debug_syms:
        args.append('-g')
    args.extend([
        '-Wl,-z,now,-z,noexecstack,--no-undefined',
        str(SRC_DIR / 'ram_mod_main.c'),
        str(libdl),
        str(libc),
        '-o', str(out),
    ])
    subprocess.run(args, check=True)
    strip_dt_relcount(out)
    return out


def compile_helper_tools(zig: Path, libdl: Path, libc: Path) -> list[Path]:
    """可选构建辅助研究工具（mem_peek / so_inject），仅输出至本地 build/ 目录。"""
    built = []
    for name in ('mem_peek', 'so_inject'):
        src = SRC_DIR / 'tools' / f'{name}.c'
        out = BUILD_DIR / name
        args = [
            str(zig), 'cc',
            '-target', 'arm-linux-gnueabi',
            '-mcpu=cortex_a9-d32-neon-vfp3+vfp3d16',
            '-mfloat-abi=softfp',
            '-std=c11', '-Os', '-ffreestanding', '-fno-builtin',
            '-fno-stack-protector', '-nostdlib', '-Wall',
            '-Wl,--dynamic-linker=/lib/ld-linux.so.3,-z,noexecstack',
            str(SRC_DIR / 'tools' / 'crt0_arm.S'),
            str(src),
            str(libc),
            '-o', str(out),
        ]
        subprocess.run(args, check=True)
        strip_dt_relcount(out)
        built.append(out)
    return built


def main() -> int:
    ap = argparse.ArgumentParser(description='构建 ILCE-7RM3 Pure-RAM 研究模块（默认仅构建离线安全版与仿真版）')
    ap.add_argument('--zig', help='Zig 可执行文件路径（也可通过环境变量 ZIG_BIN 设置）')
    ap.add_argument('--sysroot-lib', help='arm-linux-gnueabi glibc 2.11 库目录（也可通过 A7R3_SYSROOT_LIB 设置）')
    ap.add_argument('--enable-live-ram', action='store_true',
                    help='显式构建启用 ENABLE_LIVE_RAM 的纯内存实验镜像（默认关闭）')
    ap.add_argument('--build-tools', action='store_true',
                    help='同时构建辅助调试工具 mem_peek 与 so_inject')
    args = ap.parse_args()

    zig = find_zig(args.zig)
    libdl, libc = find_sysroot_libs(args.sysroot_lib)
    BUILD_DIR.mkdir(parents=True, exist_ok=True)

    outputs: list[Path] = [
        compile_variant(zig, libdl, libc, BUILD_DIR / 'ram_mod_safe.so'),
        compile_variant(zig, libdl, libc, BUILD_DIR / 'ram_mod_test.so', offline_test=True),
        compile_variant(zig, libdl, libc, BUILD_DIR / 'ram_mod_debug.so', offline_test=True, debug_syms=True),
    ]
    if args.enable_live_ram:
        outputs.append(compile_variant(zig, libdl, libc, BUILD_DIR / 'ram_mod_live.so', live_ram=True))
    if args.build_tools:
        outputs.extend(compile_helper_tools(zig, libdl, libc))

    manifest = {
        'live_ram_enabled': bool(args.enable_live_ram),
        'artifacts': [
            {
                'file': p.name,
                'bytes': p.stat().st_size,
                'sha256': hashlib.sha256(p.read_bytes()).hexdigest(),
            }
            for p in outputs
        ],
    }
    (BUILD_DIR / 'manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
    print(json.dumps(manifest, indent=2))
    return 0


if __name__ == '__main__':
    sys.exit(main())
