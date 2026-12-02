"""ILCE-7RM3 维修终端轻量封装（依赖用户自行安装的外部开源项目 Sony-PMCA-RE）。

安全约束：
- 本仓库不包含任何 Sony-PMCA-RE 源码；请通过 pip 安装或设置环境变量 A7R3_PMCA_PATH；
- push() 方法内置硬性路径红线，严格禁止写入 /mnt/ 易失性内存目录以外的任何位置。
"""
from __future__ import annotations

import os
import re
import sys
import time

_pmca_env = os.environ.get('A7R3_PMCA_PATH')
if _pmca_env and os.path.isdir(_pmca_env):
    sys.path.insert(0, _pmca_env)

from pmca.commands.usb import importDriver, listDevices  # noqa: E402
from pmca.usb.sony import (  # noqa: E402
    SonyMscExtCmdDevice,
    SonySenserAuthDevice,
    SonySenserCamera,
    SonySenserDevice,
)

ANSI = re.compile(rb'\x1b\[[0-9;]*[A-Za-z]|\x08')


class A7Shell:
    """管理一次 USB Service Shell 会话，配合 with 语句退出时安全关闭终端。"""

    def __init__(self, log_path: str | None = None):
        self.log = open(log_path, 'ab') if log_path else None
        self._ctx = None
        self._auth = None
        self.cam = None
        self.raw = None
        self._seq = 0

    def __enter__(self):
        self._ctx = importDriver('libusb')
        driver = self._ctx.__enter__()
        devices = list(listDevices(driver, True))
        if len(devices) != 1:
            raise RuntimeError(f'需要恰好一台兼容 USB 设备，实际检测到 {len(devices)} 台')
        device = devices[0]
        if isinstance(device, SonyMscExtCmdDevice):
            auth = SonySenserAuthDevice(device.driver)
            auth.start()
            auth.authenticate()
            device = None
            for _ in range(20):
                time.sleep(0.5)
                try:
                    ds = list(listDevices(driver, True))
                    if len(ds) == 1 and isinstance(ds[0], SonySenserDevice):
                        device = ds[0]
                        break
                except Exception:
                    pass
            if device is None:
                raise RuntimeError('切换 Service 模式超时')
        if not isinstance(device, SonySenserDevice):
            raise RuntimeError(f'设备类型不符：{device!r}')
        auth = SonySenserAuthDevice(device.driver)
        auth.start()
        auth.authenticate()
        self._auth = auth
        self.cam = SonySenserCamera(device)
        self.cam.readHasp()
        self.raw = device
        self.cam.setTerminalEnable(False)
        self.cam.setTerminalEnable(True)
        time.sleep(0.5)
        self._drain(1.0)
        return self

    def __exit__(self, *exc):
        try:
            if self.cam:
                self.cam.setTerminalEnable(False)
        except Exception:
            pass
        finally:
            try:
                if self._auth:
                    self._auth.stop()
            except Exception:
                pass
            if self._ctx:
                self._ctx.__exit__(*exc)
            if self.log:
                self.log.close()

    def _write_log(self, data: bytes) -> None:
        if self.log:
            self.log.write(data)
            self.log.flush()

    def _drain(self, seconds: float) -> bytes:
        end = time.time() + seconds
        out = b''
        while time.time() < end:
            d = self.raw.readTerminal()
            if d:
                out += d
                self._write_log(d)
        return out

    def run(self, cmd: str, timeout: int = 60) -> tuple[int, str]:
        """执行一条 Shell 命令并返回 (退出码, 输出文本)。"""
        self._seq += 1
        tag = f'Q{self._seq}Z'
        while True:
            d = self.raw.readTerminal()
            if not d:
                break
            self._write_log(d)
        line = f'{cmd}; echo "__E""ND_{tag}_$?__"\n'.encode('latin1')
        self._write_log(b'\n>>> ' + cmd.encode('latin1') + b'\n')
        for off in range(0, len(line), 32):
            self.raw.writeTerminal(line[off:off + 32])
            if off + 32 < len(line):
                time.sleep(0.004)
        buf = b''
        pat = re.compile(rb'__END_' + tag.encode() + rb'_(\d+)__')
        end = time.time() + timeout
        while time.time() < end:
            d = self.raw.readTerminal()
            if d:
                buf += d
                self._write_log(d)
                m = pat.search(ANSI.sub(b'', buf.replace(b'\r\n', b'\n').replace(b'\n', b'')))
                if m:
                    break
        else:
            try:
                self.raw.writeTerminal(b'\x03\n')
                self._drain(0.3)
            except Exception:
                pass
            raise TimeoutError(f'命令超时：{cmd}')
        text = ANSI.sub(b'', buf).replace(b'\r', b'').decode('latin1')
        code = int(m.group(1))
        body = []
        for ln in text.split('\n'):
            if '__END_' + tag in ln:
                break
            body.append(ln)
        return code, '\n'.join(body)

    def push(self, local: str, remote: str) -> None:
        """通过 Senser 文件通道把小文件写入易失性内存目录（严格限制于 /mnt/ 下）。"""
        if not remote.startswith('/mnt/'):
            raise ValueError('安全红线：禁止向 /mnt/ 内存目录以外路径写入文件')
        data = open(local, 'rb').read()
        self.cam.writeFile(remote, data)
