#!/usr/bin/env python3
"""一键运行全部离线 ARM Unicorn 仿真测试套件。"""
from __future__ import annotations

import subprocess
import sys
from pathlib import Path

TESTS_DIR = Path(__file__).resolve().parent
SUITES = [
    'test_abi_safety.py',
    'test_playback_touch_unicorn.py',
    'test_color_lut_unicorn.py',
    'test_belt_unicorn.py',
    'test_instant_tap_unicorn.py',
]


def main() -> int:
    for script in SUITES:
        path = TESTS_DIR / script
        print(f'\n==================== {script} ====================')
        rc = subprocess.run([sys.executable, str(path)]).returncode
        if rc != 0:
            print(f'[FAIL] {script} exited with code {rc}')
            return rc
    print('\nALL OFFLINE ARM UNICORN TEST SUITES PASSED!')
    return 0


if __name__ == '__main__':
    sys.exit(main())
