#include "android_crash_log.h"

#include <jni.h>

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <unwind.h>

#define CRASH_ALT_STACK_SIZE (32 * 1024)
#define CRASH_MAX_FRAMES 24
#define CRASH_BT_BUF_SIZE 512

/* dup() файлового дескриптора логгера; -1 пока логгер не подключён. */
static int g_crash_fd = -1;
static unsigned char g_alt_stack[CRASH_ALT_STACK_SIZE] __attribute__((aligned(16)));
static volatile sig_atomic_t g_in_handler = 0;
static volatile sig_atomic_t g_installed = 0;

static void write_all(int fd, const char *buf, size_t len) {
    while (len > 0) {
        ssize_t n = write(fd, buf, len);
        if (n > 0) {
            buf += (size_t)n;
            len -= (size_t)n;
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
}

static size_t append_str(char *dst, size_t pos, size_t cap, const char *s) {
    while (*s != '\0' && pos + 1 < cap) {
        dst[pos++] = *s++;
    }
    return pos;
}

static size_t append_dec(char *dst, size_t pos, size_t cap, long value) {
    char tmp[24];
    size_t n = 0;
    unsigned long uv;

    if (value < 0) {
        if (pos + 1 < cap) {
            dst[pos++] = '-';
        }
        uv = (unsigned long)(-(value + 1)) + 1UL;
    } else {
        uv = (unsigned long)value;
    }
    if (uv == 0) {
        tmp[n++] = '0';
    }
    while (uv > 0) {
        tmp[n++] = (char)('0' + (uv % 10UL));
        uv /= 10UL;
    }
    while (n > 0 && pos + 1 < cap) {
        dst[pos++] = tmp[--n];
    }
    return pos;
}

static size_t append_hex(char *dst, size_t pos, size_t cap, uintptr_t value) {
    static const char digits[] = "0123456789abcdef";
    char tmp[20];
    size_t n = 0;

    if (pos + 2 < cap) {
        dst[pos++] = '0';
        dst[pos++] = 'x';
    }
    if (value == 0) {
        tmp[n++] = '0';
    }
    while (value != 0) {
        tmp[n++] = digits[value & 0xfU];
        value >>= 4;
    }
    while (n > 0 && pos + 1 < cap) {
        dst[pos++] = tmp[--n];
    }
    return pos;
}

static const char *signal_name(int sig) {
    switch (sig) {
        case SIGSEGV:
            return "SIGSEGV";
        case SIGABRT:
            return "SIGABRT";
        case SIGBUS:
            return "SIGBUS";
        case SIGFPE:
            return "SIGFPE";
        case SIGILL:
            return "SIGILL";
        default:
            return "SIG?";
    }
}

typedef struct {
    int fd;
    char buf[CRASH_BT_BUF_SIZE];
    size_t pos;
    int frames;
} CrashBacktrace;

static void bt_flush(CrashBacktrace *bt) {
    if (bt->pos > 0) {
        write_all(bt->fd, bt->buf, bt->pos);
        bt->pos = 0;
    }
}

static _Unwind_Reason_Code bt_callback(struct _Unwind_Context *ctx, void *arg) {
    CrashBacktrace *bt = (CrashBacktrace *)arg;
    uintptr_t pc;

    if (bt->frames >= CRASH_MAX_FRAMES) {
        return _URC_END_OF_STACK;
    }
    pc = (uintptr_t)_Unwind_GetIP(ctx);
    if (bt->pos + 48 >= sizeof(bt->buf)) {
        bt_flush(bt);
    }
    bt->pos = append_str(bt->buf, bt->pos, sizeof(bt->buf), "  frame ");
    bt->pos = append_dec(bt->buf, bt->pos, sizeof(bt->buf), (long)bt->frames);
    bt->pos = append_str(bt->buf, bt->pos, sizeof(bt->buf), " pc=");
    bt->pos = append_hex(bt->buf, bt->pos, sizeof(bt->buf), pc);
    bt->pos = append_str(bt->buf, bt->pos, sizeof(bt->buf), "\n");
    bt->frames++;
    return _URC_NO_REASON;
}

/* Async-signal-safe: только write/fsync/raise/_exit/signal и статические буферы. */
static void crash_signal_handler(int sig, siginfo_t *info, void *ucontext) {
    int fd;
    char line[256];
    size_t pos;
    CrashBacktrace bt;

    (void)ucontext;

    if (g_in_handler) {
        signal(sig, SIG_DFL);
        raise(sig);
        _exit(128 + sig);
    }
    g_in_handler = 1;

    fd = __atomic_load_n(&g_crash_fd, __ATOMIC_RELAXED);
    if (fd < 0) {
        signal(sig, SIG_DFL);
        raise(sig);
        _exit(128 + sig);
    }

    write_all(fd, "\n=== NATIVE CRASH ===\n", 22);

    pos = 0;
    pos = append_str(line, pos, sizeof(line), "signal: ");
    pos = append_dec(line, pos, sizeof(line), (long)sig);
    pos = append_str(line, pos, sizeof(line), " (");
    pos = append_str(line, pos, sizeof(line), signal_name(sig));
    pos = append_str(line, pos, sizeof(line), ")\n");
    write_all(fd, line, pos);

    pos = 0;
    pos = append_str(line, pos, sizeof(line), "si_code: ");
    pos = append_dec(line, pos, sizeof(line),
                     info != NULL ? (long)info->si_code : 0L);
    pos = append_str(line, pos, sizeof(line), "\nsi_addr: ");
    pos = append_hex(line, pos, sizeof(line),
                     info != NULL ? (uintptr_t)info->si_addr : (uintptr_t)0);
    pos = append_str(line, pos, sizeof(line), "\n");
    write_all(fd, line, pos);

    bt.fd = fd;
    bt.pos = 0;
    bt.frames = 0;
    _Unwind_Backtrace(bt_callback, &bt);
    bt_flush(&bt);

    pos = 0;
    pos = append_str(line, pos, sizeof(line), "frames: ");
    pos = append_dec(line, pos, sizeof(line), (long)bt.frames);
    pos = append_str(line, pos, sizeof(line), "\n=== END NATIVE CRASH ===\n");
    write_all(fd, line, pos);

    (void)fsync(fd);

    signal(sig, SIG_DFL);
    raise(sig);
    _exit(128 + sig);
}

static void install_signal_handlers(void) {
    static const int kSignals[] = { SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL };
    stack_t ss;
    struct sigaction sa;
    size_t i;

    if (g_installed) {
        return;
    }

    memset(&ss, 0, sizeof(ss));
    ss.ss_sp = g_alt_stack;
    ss.ss_size = sizeof(g_alt_stack);
    ss.ss_flags = 0;
    (void)sigaltstack(&ss, NULL);

    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = crash_signal_handler;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND;
    sigemptyset(&sa.sa_mask);
    for (i = 0; i < sizeof(kSignals) / sizeof(kSignals[0]); ++i) {
        (void)sigaction(kSignals[i], &sa, NULL);
    }
    g_installed = 1;
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_CrashFileLogger_nativeAttachCrashFd(JNIEnv *env, jclass cls,
                                                               jint fd) {
    int dupfd;
    int old;

    (void)env;
    (void)cls;
    if (fd < 0) {
        return;
    }
    dupfd = dup(fd);
    if (dupfd < 0) {
        return;
    }
    (void)fcntl(dupfd, F_SETFD, FD_CLOEXEC);
    old = __atomic_exchange_n(&g_crash_fd, dupfd, __ATOMIC_SEQ_CST);
    if (old >= 0 && old != dupfd) {
        close(old);
    }
    install_signal_handlers();
}

void android_crash_log_write(const char *msg) {
    int fd;

    if (msg == NULL) {
        return;
    }
    fd = __atomic_load_n(&g_crash_fd, __ATOMIC_RELAXED);
    if (fd < 0) {
        return;
    }
    write_all(fd, msg, strlen(msg));
    write_all(fd, "\n", 1);
    (void)fsync(fd);
}
