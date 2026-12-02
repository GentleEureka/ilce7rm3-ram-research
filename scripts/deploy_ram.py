#!/usr/bin/env python3
"""ILCE-7RM3 (V3.10) Pure-RAM 实验加载脚本（默认仅执行只读预检，绝不写 Flash）。

安全保护：
1. 默认模式（不传 --live）仅连接设备进行只读预检（固件进程、模块映射与只读挂载核查）；
2. 仅当显式传入 --live --i-own-this-device-and-accept-risk 时，才在 /mnt/ram-mod tmpfs 暂存并加载；
3. 全程不挂载、不修改任何 Flash / MTD / 持久化分区，关机断电立即 100% 恢复原厂状态。
"""
from __future__ import annotations

import argparse
import hashlib
import os
import re
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile
from a7shell import A7Shell

REPO_ROOT = Path(__file__).resolve().parent.parent
BUILD_DIR = REPO_ROOT / 'build'
STAGE_DIR = '/mnt/ram-mod'


def elf_sym_offset(lib_path: Path, sym_name: str) -> int:
    with lib_path.open('rb') as f:
        elf = ELFFile(f)
        dynsym = elf.get_section_by_name('.dynsym')
        for s in dynsym.iter_symbols():
            if s.name == sym_name and s['st_shndx'] != 'SHN_UNDEF':
                return int(s['st_value'])
    raise RuntimeError(f'在 {lib_path} 中未找到导出符号 {sym_name}')


def parse_mod_base(maps_text: str, mod_hint: str) -> int:
    for ln in maps_text.splitlines():
        if 'r-xp' in ln and mod_hint in ln:
            return int(ln.split('-', 1)[0], 16)
    raise RuntimeError(f'在 /proc/<pid>/maps 中未找到 {mod_hint} 的 r-xp 映射')


def find_pid(shell: A7Shell) -> int:
    rc, out = shell.run('ps')
    if rc != 0:
        raise RuntimeError(f'读取进程列表失败: rc={rc}')
    for line in out.splitlines():
        if 'Av' in line or 'av' in line:
            parts = line.strip().split()
            if parts and parts[0].isdigit():
                return int(parts[0])
    raise RuntimeError('未找到目标主进程，请确认设备已正常开机进入待机状态')


def preflight_check(shell: A7Shell) -> int:
    pid = find_pid(shell)
    rc, maps = shell.run(f'grep -E "libObj\\.so|viewUnified2\\.so" /proc/{pid}/maps | grep r-xp')
    if rc != 0 or 'libObj.so' not in maps or 'viewUnified2.so' not in maps:
        raise RuntimeError('未能读取到预期模块 r-xp 映射，中止操作')
    print(f'[预检通过] 目标 PID={pid}')
    for ln in maps.splitlines():
        if 'r-xp' in ln:
            print('  ', ln.strip())
    rc_m, mnt = shell.run('mount | grep /mnt')
    print('[内存 tmpfs 挂载状态]')
    for ln in mnt.splitlines():
        if '/mnt' in ln:
            print('  ', ln.strip())
    return pid


def stage_file(shell: A7Shell, local_path: Path, remote_path: str) -> None:
    if not remote_path.startswith('/mnt/'):
        raise ValueError(f'安全拦截：禁止写入非内存路径 {remote_path}')
    if not local_path.is_file():
        raise FileNotFoundError(local_path)
    expected = hashlib.sha1(local_path.read_bytes()).hexdigest()
    shell.push(str(local_path), remote_path)
    rc, out = shell.run(f'sha1sum {remote_path}')
    if rc != 0 or expected not in out:
        raise RuntimeError(f'传输校验失败：{remote_path}')
    print(f'  staged {local_path.name} -> {remote_path} (sha1={expected[:10]}...)')


def main() -> int:
    ap = argparse.ArgumentParser(
        description='ILCE-7RM3 (V3.10) Pure-RAM 实验部署工具（默认只读预检，零 Flash 写入）'
    )
    ap.add_argument('--live', action='store_true', help='执行纯内存临时加载（默认仅只读预检）')
    ap.add_argument('--i-own-this-device-and-accept-risk', action='store_true',
                    help='确认您合法拥有此设备并已阅读 DISCLAIMER.md 与 SECURITY.md，自愿承担实验风险')
    ap.add_argument('--so', default=str(BUILD_DIR / 'ram_mod_live.so'),
                    help='待加载的 ARM .so 路径（默认 build/ram_mod_live.so）')
    ap.add_argument('--injector', default=str(BUILD_DIR / 'so_inject'),
                    help='ptrace 加载器路径（默认 build/so_inject）')
    ap.add_argument('--sysroot-lib', help='本地 glibc/libdl 目录用于解析符号偏移（或设置 A7R3_SYSROOT_LIB）')
    ap.add_argument('--sound1', help='可选：用户自备自定义电子快门音频 1（29760B 编码文件）')
    ap.add_argument('--sound2', help='可选：用户自备自定义电子快门音频 2（编码文件）')
    args = ap.parse_args()

    if args.live and not args.i_own_this_device_and_accept_risk:
        raise SystemExit(
            '安全熔断：启用 --live 必须同时传入 --i-own-this-device-and-accept-risk，\n'
            '以确认您已阅读 DISCLAIMER.md / SECURITY.md 且仅在自有设备上开展合规研究。'
        )

    with A7Shell() as shell:
        pid = preflight_check(shell)
        if not args.live:
            print('\n[只读预检完成] 未向设备写入任何文件或内存。如需在纯 RAM 运行，请参考 --help。')
            return 0

        so_path = Path(args.so)
        inj_path = Path(args.injector)
        if not so_path.is_file() or not inj_path.is_file():
            raise SystemExit(
                f'缺少编译产物：{so_path} 或 {inj_path}。\n'
                '请先运行 python scripts/build.py --enable-live-ram --build-tools。'
            )

        sysroot = args.sysroot_lib or os.environ.get('A7R3_SYSROOT_LIB')
        if not sysroot:
            raise SystemExit('缺少 --sysroot-lib 或环境变量 A7R3_SYSROOT_LIB（用于计算 libc/libdl 运行时符号地址）。')
        lib_dir = Path(sysroot)
        libc = next((lib_dir / n for n in ('libc-2.11.2.so', 'libc.so.6') if (lib_dir / n).is_file()), None)
        libdl = next((lib_dir / n for n in ('libdl-2.11.2.so', 'libdl.so.2') if (lib_dir / n).is_file()), None)
        if not libc or not libdl:
            raise SystemExit(f'在 {lib_dir} 中未找到 libc/libdl。')

        rc_m, full_maps = shell.run(f'grep -E "libc-|libdl-" /proc/{pid}/maps | grep r-xp')
        if rc_m != 0:
            raise RuntimeError('读取 libc/libdl 映射失败')
        libc_base = parse_mod_base(full_maps, 'libc-')
        libdl_base = parse_mod_base(full_maps, 'libdl-')
        fn_mmap = libc_base + elf_sym_offset(libc, 'mmap')
        fn_dlopen = libdl_base + elf_sym_offset(libdl, 'dlopen')
        fn_dlsym = libdl_base + elf_sym_offset(libdl, 'dlsym')

        rc, _ = shell.run(f'mkdir -p {STAGE_DIR}')
        if rc != 0:
            raise RuntimeError(f'创建内存目录失败: {STAGE_DIR}')

        remote_so = f'{STAGE_DIR}/ram_mod_live.so'
        remote_inj = f'{STAGE_DIR}/so_inject'
        stage_file(shell, so_path, remote_so)
        stage_file(shell, inj_path, remote_inj)
        shell.run(f'chmod 755 {remote_inj} {remote_so}')

        if args.sound1:
            stage_file(shell, Path(args.sound1), f'{STAGE_DIR}/custom_sound_1.bin')
        if args.sound2:
            stage_file(shell, Path(args.sound2), f'{STAGE_DIR}/custom_sound_2.bin')

        cmd = f'{remote_inj} {pid} {fn_mmap:x} {fn_dlopen:x} {fn_dlsym:x} {remote_so}'
        rc, out = shell.run(cmd, timeout=30)
        print('[加载输出]\n' + out.strip())
        if rc != 0:
            raise RuntimeError(f'加载器返回非零退出码: {rc}')

        rc_l, log_out = shell.run(f'cat {STAGE_DIR}/ram_mod.log')
        if rc_l == 0:
            print('[内存初始化日志]\n' + log_out.strip())
        if re.search(r'ram_mod ok', log_out):
            print('\n[完成] 纯内存模块已就绪（零 Flash 写入，关机即恢复原厂）。')
        return 0


if __name__ == '__main__':
    sys.exit(main())
