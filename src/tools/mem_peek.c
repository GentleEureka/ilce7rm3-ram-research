/* 只读内存查看工具：支持 dump 与自动读取 /proc/<pid>/maps 全量查找 32 位值。 */
#include <stddef.h>
#include <stdint.h>

extern int open(const char *, int, ...);
extern long pread64(int, void *, size_t, int64_t);
extern ptrdiff_t read(int, void *, size_t);
extern int close(int);
extern ptrdiff_t write(int, const void *, size_t);
extern int snprintf(char *, size_t, const char *, ...);
extern unsigned long strtoul(const char *, char **, int);
extern _Noreturn void _exit(int);

static void puts_out(const char *s)
{
    size_t n = 0;
    while (s[n]) ++n;
    (void)write(1, s, n);
}

static int eq(const char *a, const char *b)
{
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

int trial_main(int argc, char **argv)
{
    if (argc < 4) {
        puts_out("usage: mem_peek scan <pid> <val_hex> | dump <pid> <addr_hex> <len>\n");
        _exit(2);
    }
    char path[64];
    snprintf(path, sizeof(path), "/proc/%s/mem", argv[2]);
    int fd = open(path, 0);
    if (fd < 0) {
        puts_out("open mem failed\n");
        _exit(1);
    }
    char line[128];

    if (eq(argv[1], "scan")) {
        uint32_t target = (uint32_t)strtoul(argv[3], 0, 16);
        snprintf(path, sizeof(path), "/proc/%s/maps", argv[2]);
        int mfd = open(path, 0);
        if (mfd < 0) { puts_out("open maps failed\n"); _exit(1); }
        static char mbuf[65536];
        long mlen = 0, r;
        while (mlen < (long)sizeof(mbuf) - 1 && (r = read(mfd, mbuf + mlen, sizeof(mbuf) - 1 - mlen)) > 0)
            mlen += r;
        mbuf[mlen] = 0;
        close(mfd);

        static uint32_t buf[1024];
        char *p = mbuf;
        while (*p) {
            char *nl = p;
            while (*nl && *nl != '\n') ++nl;
            if (*nl) *nl++ = 0;
            char *dash = p;
            while (*dash && *dash != '-') ++dash;
            if (*dash == '-') {
                *dash = 0;
                char *sp = dash + 1;
                while (*sp && *sp != ' ') ++sp;
                if (*sp == ' ' && sp[1] == 'r' && sp[2] == 'w') {
                    uint32_t s = (uint32_t)strtoul(p, 0, 16);
                    uint32_t e = (uint32_t)strtoul(dash + 1, 0, 16);
                    if (e - s <= 16u * 1024u * 1024u) {
                        for (uint32_t a = s; a < e; a += sizeof(buf)) {
                            size_t want = e - a < sizeof(buf) ? (size_t)(e - a) : sizeof(buf);
                            long got = pread64(fd, buf, want, (int64_t)a);
                            if (got <= 0) continue;
                            for (long i = 0; i < got / 4; ++i) {
                                if (buf[i] == target) {
                                    snprintf(line, sizeof(line), "HIT 0x%08x\n", a + (uint32_t)(i * 4));
                                    puts_out(line);
                                }
                            }
                        }
                    }
                }
            }
            p = nl;
        }
    } else if (eq(argv[1], "dump") && argc >= 5) {
        uint32_t addr = (uint32_t)strtoul(argv[3], 0, 16);
        uint32_t len = (uint32_t)strtoul(argv[4], 0, 10);
        if (len > 4096) len = 4096;
        static uint32_t buf[1024];
        long got = pread64(fd, buf, len, (int64_t)addr);
        if (got <= 0) {
            puts_out("read failed\n");
            close(fd);
            _exit(1);
        }
        for (long i = 0; i + 4 <= got; i += 4) {
            if ((i & 15) == 0) {
                snprintf(line, sizeof(line), "0x%08x:", addr + (uint32_t)i);
                puts_out(line);
            }
            snprintf(line, sizeof(line), " %08x", buf[i / 4]);
            puts_out(line);
            if ((i & 15) == 12 || i + 4 >= got) puts_out("\n");
        }
    }
    close(fd);
    _exit(0);
}
