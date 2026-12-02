/* ARM32 ptrace SO 注入器：将指定 .so 通过 dlopen 加载进目标进程内存，不写磁盘。 */
#include <stddef.h>
#include <stdint.h>

extern long ptrace(int req, int pid, void *addr, void *data);
extern int waitpid(int pid, int *status, int options);
extern int snprintf(char *s, size_t n, const char *fmt, ...);
extern unsigned long strtoul(const char *s, char **end, int base);
extern ptrdiff_t write(int fd, const void *buf, size_t n);
extern _Noreturn void _exit(int code);

#define PTRACE_PEEKDATA 2
#define PTRACE_POKEDATA 5
#define PTRACE_CONT     7
#define PTRACE_GETREGS  12
#define PTRACE_SETREGS  13
#define PTRACE_ATTACH   16
#define PTRACE_DETACH   17

struct arm_regs {
    uint32_t uregs[18]; /* r0..r12, sp(13), lr(14), pc(15), cpsr(16), orig_r0(17) */
};

static void out_str(const char *s)
{
    size_t n = 0;
    while (s[n]) ++n;
    (void)write(1, s, n);
}

static int remote_call(int pid, struct arm_regs *base_regs, uint32_t fn,
                       uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3,
                       uint32_t a4, uint32_t a5, int has_stack_args, uint32_t *ret_r0)
{
    struct arm_regs r = *base_regs;
    uint32_t sp = (r.uregs[13] - 64u) & ~7u;
    if (has_stack_args) {
        if (ptrace(PTRACE_POKEDATA, pid, (void *)sp, (void *)a4) != 0) return -1;
        if (ptrace(PTRACE_POKEDATA, pid, (void *)(sp + 4u), (void *)a5) != 0) return -1;
    }
    r.uregs[0] = a0;
    r.uregs[1] = a1;
    r.uregs[2] = a2;
    r.uregs[3] = a3;
    r.uregs[13] = sp;
    r.uregs[14] = 0; /* 返回到 0x0 触发 SIGSEGV 以便截获 */
    r.uregs[15] = fn & ~1u;
    if (fn & 1u)
        r.uregs[16] |= 0x20u; /* Thumb */
    else
        r.uregs[16] &= ~0x20u; /* ARM */
    r.uregs[17] = (uint32_t)-1; /* 避免内核重启被中断的 syscall */

    if (ptrace(PTRACE_SETREGS, pid, 0, &r) != 0) return -2;
    if (ptrace(PTRACE_CONT, pid, 0, 0) != 0) return -3;

    int st = 0;
    while (waitpid(pid, &st, 0x40000000 /* __WALL */) > 0) {
        int sig = (st >> 8) & 0xff;
        if ((st & 0x7f) == 0x7f && sig == 11 /* SIGSEGV */) {
            struct arm_regs out;
            if (ptrace(PTRACE_GETREGS, pid, 0, &out) != 0) return -4;
            if (out.uregs[15] == 0) {
                *ret_r0 = out.uregs[0];
                return 0;
            }
            /* 其他意外 SEGV */
            *ret_r0 = out.uregs[15];
            return -5;
        }
        /* 若收到非 SEGV 信号（如定时器），透传并继续 */
        ptrace(PTRACE_CONT, pid, 0, (void *)(uintptr_t)sig);
    }
    return -6;
}

int trial_main(int argc, char **argv)
{
    if (argc < 6) {
        out_str("usage: so_inject <pid> <mmap_hex> <dlopen_hex> <dlsym_hex> <so_path>\n");
        _exit(2);
    }
    int pid = (int)strtoul(argv[1], 0, 10);
    uint32_t fn_mmap = (uint32_t)strtoul(argv[2], 0, 16);
    uint32_t fn_dlopen = (uint32_t)strtoul(argv[3], 0, 16);
    uint32_t fn_dlsym = (uint32_t)strtoul(argv[4], 0, 16);
    const char *so_path = argv[5];

    if (ptrace(PTRACE_ATTACH, pid, 0, 0) != 0) {
        out_str("PTRACE_ATTACH failed\n");
        _exit(1);
    }
    int st = 0;
    if (waitpid(pid, &st, 0x40000000) < 0) {
        out_str("waitpid failed\n");
        ptrace(PTRACE_DETACH, pid, 0, 0);
        _exit(1);
    }
    struct arm_regs saved;
    if (ptrace(PTRACE_GETREGS, pid, 0, &saved) != 0) {
        out_str("GETREGS failed\n");
        ptrace(PTRACE_DETACH, pid, 0, 0);
        _exit(1);
    }

    char msg[128];
    uint32_t remote_buf = 0;
    int rc = remote_call(pid, &saved, fn_mmap, 0, 4096, 3, 0x22, (uint32_t)-1, 0, 1, &remote_buf);
    if (rc != 0 || remote_buf == 0 || remote_buf > 0xffff0000u) {
        snprintf(msg, sizeof(msg), "mmap failed rc=%d ret=0x%08x\n", rc, remote_buf);
        out_str(msg);
        ptrace(PTRACE_SETREGS, pid, 0, &saved);
        ptrace(PTRACE_DETACH, pid, 0, 0);
        _exit(1);
    }

    /* 写入 so_path（含结尾 \0），按 4 字节对齐写 */
    size_t len = 0;
    while (so_path[len]) ++len;
    len += 1;
    for (size_t off = 0; off < len; off += 4) {
        uint32_t word = 0;
        for (size_t k = 0; k < 4 && off + k < len; ++k)
            word |= ((uint32_t)(unsigned char)so_path[off + k]) << (k * 8);
        ptrace(PTRACE_POKEDATA, pid, (void *)(remote_buf + off), (void *)word);
    }

    uint32_t handle = 0;
    rc = remote_call(pid, &saved, fn_dlopen, remote_buf, 2 /* RTLD_NOW */, 0, 0, 0, 0, 0, &handle);
    snprintf(msg, sizeof(msg), "dlopen rc=%d handle=0x%08x\n", rc, handle);
    out_str(msg);

    if (rc == 0 && handle != 0) {
        /* 写入符号名 "hook_entry" 到 remote_buf + 256 并通过 dlsym 查找调用 */
        const char *sym_name = "hook_entry";
        for (size_t off = 0; off < 12; off += 4) {
            uint32_t word = 0;
            for (size_t k = 0; k < 4 && off + k < 11; ++k)
                word |= ((uint32_t)(unsigned char)sym_name[off + k]) << (k * 8);
            ptrace(PTRACE_POKEDATA, pid, (void *)(remote_buf + 256u + off), (void *)word);
        }
        uint32_t fn_entry = 0;
        rc = remote_call(pid, &saved, fn_dlsym, handle, remote_buf + 256u, 0, 0, 0, 0, 0, &fn_entry);
        snprintf(msg, sizeof(msg), "dlsym rc=%d fn=0x%08x\n", rc, fn_entry);
        out_str(msg);
        if (rc == 0 && fn_entry != 0) {
            uint32_t eret = 0;
            rc = remote_call(pid, &saved, fn_entry, 0, 0, 0, 0, 0, 0, 0, &eret);
            snprintf(msg, sizeof(msg), "entry rc=%d ret=0x%08x\n", rc, eret);
            out_str(msg);
        }
    }

    ptrace(PTRACE_SETREGS, pid, 0, &saved);
    ptrace(PTRACE_DETACH, pid, 0, 0);
    _exit(rc == 0 && handle != 0 ? 0 : 1);
}
