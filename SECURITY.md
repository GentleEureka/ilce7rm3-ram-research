# Security & Hardware Safety Policy / 安全与硬件保护规范

## 1. Non-Negotiable Hardware Safety Red Lines / 不可逾越的硬件安全红线

1. **Zero Persistent Flash Writes（绝对禁止写入持久化 Flash）**
   - No code in this repository mounts, opens for writing, or modifies any persistent MTD/block partition (`/dev/nflash*`, `/setting`, `/backup`, `/usr`, `/lib`, etc.).
   - All staging paths are strictly validated to live under volatile tmpfs `/mnt/`.
   - Power-cycling the device (turning the power switch OFF and ON) completely clears all volatile artifacts and restores 100% stock firmware behavior.

2. **Safe-by-Default Compilation Gate（默认编译安全熔断）**
   - `src/ram_mod_main.c` gates `hook_entry()` behind `g_v62_install_authorized`.
   - Unless `ENABLE_LIVE_RAM` is explicitly enabled via `scripts/build.py --enable-live-ram`, `hook_entry()` immediately returns `-62` without calling `mmap`, `mprotect`, or installing any hook.
   - `tests/test_abi_safety.py` enforces this gate in ARM Unicorn emulation.

3. **Instruction Fingerprint Verification（指令指纹强校验）**
   - Every inline Thumb-2 hook verifies an exact 8-byte prologue fingerprint (`hook_thumb8`) before touching target code pages.
   - If the target firmware version or offset does not match byte-for-byte, the hook cleanly aborts and leaves the original function untouched.

4. **Dry-Run Default Deployment（默认只读预检模式）**
   - `scripts/deploy_ram.py` runs in read-only preflight mode by default.
   - Live RAM staging requires explicit opt-in flags (`--live --i-own-this-device-and-accept-risk`).

5. **Native Protection Integrity（保护原厂数据安全）**
   - Delete confirmation dialogs (`@V028`) disable touch injection completely to prevent accidental file deletion.
   - Native Picture Profiles (`PP1`–`PP10`) and Creative Style types are never overwritten by the DSP color matrix engine.

## 2. Reporting Issues / 问题反馈

If you discover a memory safety bug, an unintended persistent write path, or a compliance concern in this repository, please open a GitHub Issue or Security Advisory with minimal reproduction steps (without attaching proprietary firmware files or personal dumps).
