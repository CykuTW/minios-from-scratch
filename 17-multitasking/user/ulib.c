/*
 * ulib.c —— 使用者程式的迷你 C 函式庫實作
 */
#include <stdarg.h>
#include "ulib.h"

/* ----------------------------------------------------------------------------
 * 系統呼叫
 * 呼叫慣例：RAX = 編號，RDI / RSI / RDX / R10 = 參數，int 0x80 後 RAX = 回傳值
 * ------------------------------------------------------------------------- */
static int64_t syscall2(uint64_t num, uint64_t arg1, uint64_t arg2)
{
    int64_t ret;
    __asm__ volatile("int $0x80"
                     : "=a"(ret)
                     : "a"(num), "D"(arg1), "S"(arg2)
                     : "memory");
    return ret;
}

/* 4 個參數的版本：第 4 個參數放 R10（GCC 沒有 R10 的限制字母，要用 register 變數指定） */
static int64_t syscall4(uint64_t num, uint64_t arg1, uint64_t arg2, uint64_t arg3, uint64_t arg4)
{
    int64_t ret;
    register uint64_t r10 __asm__("r10") = arg4;
    __asm__ volatile("int $0x80"
                     : "=a"(ret)
                     : "a"(num), "D"(arg1), "S"(arg2), "d"(arg3), "r"(r10)
                     : "memory");
    return ret;
}

void     exit(int code)                    { syscall2(SYS_EXIT, (uint64_t)code, 0); for (;;) ; }
int64_t  write(const char *buf, size_t len) { return syscall2(SYS_WRITE, (uint64_t)buf, len); }
char     getchar(void)                     { return (char)syscall2(SYS_GETCHAR, 0, 0); }
void     clear(void)                       { syscall2(SYS_CLEAR, 0, 0); }
uint64_t uptime_ticks(void)                { return (uint64_t)syscall2(SYS_UPTIME, 0, 0); }
uint64_t free_pages(void)                  { return (uint64_t)syscall2(SYS_MEMINFO, 0, 0); }
void     reboot(void)                      { syscall2(SYS_REBOOT, 0, 0); }
int64_t  disk_read(uint32_t lba, void *buf) { return syscall2(SYS_DISK_READ, lba, (uint64_t)buf); }
int      file_list(int index, struct file_info *info) { return (int)syscall2(SYS_FILE_LIST, (uint64_t)index, (uint64_t)info); }
int64_t  file_read(const char *name, uint32_t offset, void *buf, uint32_t len)
{
    return syscall4(SYS_FILE_READ, (uint64_t)name, offset, (uint64_t)buf, len);
}
int64_t  file_write(const char *name, const void *buf, uint32_t len)
{
    return syscall4(SYS_FILE_WRITE, (uint64_t)name, (uint64_t)buf, len, 0);
}
int      file_delete(const char *name)     { return (int)syscall2(SYS_FILE_DELETE, (uint64_t)name, 0); }
int64_t  spawn(const char *name, const char *args, int flags)
{
    return syscall4(SYS_SPAWN, (uint64_t)name, (uint64_t)args, (uint64_t)flags, 0);
}
int64_t  wait(int pid)                     { return syscall2(SYS_WAIT, (uint64_t)pid, 0); }
int      getpid(void)                      { return (int)syscall2(SYS_GETPID, 0, 0); }
void     sleep_ticks(uint64_t ticks)       { syscall2(SYS_SLEEP, ticks, 0); }
int      ps(int index, struct proc_info *info) { return (int)syscall2(SYS_PS, (uint64_t)index, (uint64_t)info); }
int      kill(int pid)                     { return (int)syscall2(SYS_KILL, (uint64_t)pid, 0); }

/*
 * exec = spawn + wait。第 17 章起，「建立行程」與「等待它結束」是兩個獨立的系統呼叫，
 * 這樣才能只 spawn 不 wait（背景執行）。Unix 的 fork/exec/wait 也是相同的分工。
 */
int64_t exec(const char *name, const char *args)
{
    int64_t pid = spawn(name, args, 0);
    if (pid < 0)
        return pid;     /* EXEC_ERR_* */
    return wait((int)pid);
}

/* ----------------------------------------------------------------------------
 * 字串函式
 * ------------------------------------------------------------------------- */
size_t strlen(const char *s)
{
    size_t n = 0;
    while (s[n])
        n++;
    return n;
}

int strncmp(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (a[i] != b[i] || a[i] == '\0')
            return (unsigned char)a[i] - (unsigned char)b[i];
    }
    return 0;
}

int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

int atoi(const char *s)
{
    int n = 0;
    while (*s >= '0' && *s <= '9')
        n = n * 10 + (*s++ - '0');
    return n;
}

void *memset(void *dst, int value, size_t n)
{
    unsigned char *d = dst;
    while (n--)
        *d++ = (unsigned char)value;
    return dst;
}

void *memcpy(void *dst, const void *src, size_t n)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    while (n--)
        *d++ = *s++;
    return dst;
}

/* ----------------------------------------------------------------------------
 * 輸出
 * ------------------------------------------------------------------------- */
void putchar(char c)
{
    write(&c, 1);
}

void puts(const char *s)
{
    write(s, strlen(s));
}

/*
 * printf：先把結果組在緩衝區，最後一次 write 出去
 * （每個字元都做一次系統呼叫太浪費了）。
 * 支援 %c %s %d %u %x %%，'l' 修飾，以及寬度與補 0（如 %02x）。
 */
static char out_buf[256];
static size_t out_len;

static void out_char(char c)
{
    if (out_len == sizeof(out_buf)) {   /* 滿了就先送出 */
        write(out_buf, out_len);
        out_len = 0;
    }
    out_buf[out_len++] = c;
}

static void out_number(uint64_t value, int base, int width, char pad)
{
    const char *digits = "0123456789abcdef";
    char tmp[32];
    int i = 0;
    do {
        tmp[i++] = digits[value % base];
        value /= base;
    } while (value);
    while (i < width)
        tmp[i++] = pad;
    while (i--)
        out_char(tmp[i]);
}

void printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    out_len = 0;

    for (; *fmt; fmt++) {
        if (*fmt != '%') {
            out_char(*fmt);
            continue;
        }
        fmt++;
        char pad = ' ';
        int width = 0;
        if (*fmt == '0') {
            pad = '0';
            fmt++;
        }
        while (*fmt >= '0' && *fmt <= '9')
            width = width * 10 + (*fmt++ - '0');
        int is_long = 0;
        if (*fmt == 'l') {
            is_long = 1;
            fmt++;
        }
        switch (*fmt) {
        case 'c':
            out_char((char)va_arg(ap, int));
            break;
        case 's': {
            const char *s = va_arg(ap, const char *);
            while (*s)
                out_char(*s++);
            break;
        }
        case 'd': {
            int64_t v = is_long ? va_arg(ap, int64_t) : va_arg(ap, int);
            if (v < 0) {
                out_char('-');
                v = -v;
            }
            out_number((uint64_t)v, 10, width, pad);
            break;
        }
        case 'u':
            out_number(is_long ? va_arg(ap, uint64_t) : va_arg(ap, unsigned int), 10, width, pad);
            break;
        case 'x':
            out_number(is_long ? va_arg(ap, uint64_t) : va_arg(ap, unsigned int), 16, width, pad);
            break;
        case '%':
            out_char('%');
            break;
        default:
            out_char('%');
            out_char(*fmt);
            break;
        }
    }

    write(out_buf, out_len);
    va_end(ap);
}
