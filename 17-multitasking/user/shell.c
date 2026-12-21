/*
 * shell.c —— miniOS 的命令列 Shell（在 ring 3 執行的使用者程式）
 * ---------------------------------------------------------------------------
 * Shell 的本質就是一個迴圈（REPL：Read-Eval-Print Loop）：
 *   1. 印出提示字元
 *   2. 讀取一行輸入
 *   3. 切出「命令」和「參數」
 *   4. 找到對應的命令並執行
 *
 * 所有輸入輸出都透過 ulib → 系統呼叫 → 核心完成，shell 本身碰不到任何硬體。
 *
 * 第 15 章：輸入的不是內建命令時，就把它當成檔案系統中的程式名稱，用 exec 執行。
 * 第 16 章：shell 本身也是從檔案系統載入的行程；可以執行 shell 開一個「子 shell」。
 * 第 17 章：命令最後加上 & 就在背景執行；新增 ps、kill、sleep。
 */
#include "ulib.h"

#define LINE_MAX  128
#define TIMER_HZ  100       /* 與 kernel/timer.h 一致 */
#define PAGE_SIZE 4096

/* ----------------------------------------------------------------------------
 * 讀取一行：自己處理退格鍵，並把輸入的字元回顯（echo）到螢幕
 * ------------------------------------------------------------------------- */
static void read_line(char *buf, int max)
{
    int len = 0;
    for (;;) {
        char c = getchar();
        if (c == '\n') {
            putchar('\n');
            break;
        } else if (c == '\b') {
            if (len > 0) {          /* 只能刪掉自己輸入的字，不能刪掉提示字元 */
                len--;
                putchar('\b');
            }
        } else if (c >= ' ' && c <= '~' && len < max - 1) {   /* 可顯示字元 */
            buf[len++] = c;
            putchar(c);
        }
    }
    buf[len] = '\0';
}

/* ----------------------------------------------------------------------------
 * 內建命令
 * 每個命令都是 void cmd_xxx(const char *args)，args 是命令名稱後面的字串
 * ------------------------------------------------------------------------- */
static void cmd_help(const char *args);

static void cmd_echo(const char *args)
{
    printf("%s\n", args);
}

static void cmd_clear(const char *args)
{
    (void)args;
    clear();
}

static void cmd_uptime(const char *args)
{
    (void)args;
    uint64_t ticks = uptime_ticks();
    uint64_t seconds = ticks / TIMER_HZ;
    printf("up %lu min %lu s  (%lu ticks)\n", seconds / 60, seconds % 60, ticks);
}

static void cmd_mem(const char *args)
{
    (void)args;
    uint64_t pages = free_pages();
    printf("free physical memory: %lu pages (%lu KB)\n", pages, pages * PAGE_SIZE / 1024);
}

static void cmd_reboot(const char *args)
{
    (void)args;
    puts("rebooting...\n");
    reboot();
}

/*
 * disk <lba>：讀取一個磁區並以十六進位 + ASCII 顯示（hexdump）
 * 一個磁區 512 bytes = 32 行，超過一個螢幕，所以每 256 bytes 暫停一次。
 */
static void cmd_disk(const char *args)
{
    if (*args < '0' || *args > '9') {
        puts("usage: disk <lba>   (e.g. 'disk 0' shows the boot sector)\n");
        return;
    }
    uint32_t lba = (uint32_t)atoi(args);
    unsigned char sector[512];
    if (disk_read(lba, sector) < 0) {
        printf("disk: cannot read sector %u\n", lba);
        return;
    }

    for (int off = 0; off < 512; off += 16) {
        if (off == 256) {
            puts("-- press any key for the second half --");
            getchar();
            putchar('\n');
        }
        printf("%03x: ", off);
        for (int i = 0; i < 16; i++)
            printf("%02x ", sector[off + i]);
        putchar('|');
        for (int i = 0; i < 16; i++) {
            unsigned char c = sector[off + i];
            putchar(c >= ' ' && c <= '~' ? (char)c : '.');   /* 不可顯示的字元印成 '.' */
        }
        puts("|\n");
    }
}

/* ls：列出所有檔案 */
static void cmd_ls(const char *args)
{
    (void)args;
    struct file_info info;
    int count = 0;
    uint32_t total = 0;
    while (file_list(count, &info) == 0) {
        printf("  %s", info.name);
        for (size_t pad = strlen(info.name); pad < 24; pad++)
            putchar(' ');
        printf("%u bytes", info.size);

        /* 讀檔案開頭 4 bytes，是 "MXE1" 就是可執行檔 */
        char magic[4];
        if (file_read(info.name, 0, magic, 4) == 4 && strncmp(magic, "MXE1", 4) == 0)
            puts("  [program]");
        putchar('\n');
        total += info.size;
        count++;
    }
    printf("%d files, %u bytes\n", count, total);
}

/* cat <file>：印出檔案內容。每次讀一小塊，直到 file_read 回傳 0（檔尾） */
static void cmd_cat(const char *args)
{
    if (*args == '\0') {
        puts("usage: cat <file>\n");
        return;
    }
    char buf[256];
    uint32_t offset = 0;
    for (;;) {
        int64_t n = file_read(args, offset, buf, sizeof(buf));
        if (n < 0) {
            printf("cat: %s: no such file\n", args);
            return;
        }
        if (n == 0)
            break;
        write(buf, (size_t)n);
        offset += (uint32_t)n;
    }
}

/*
 * write <file> <text>：建立或覆寫檔案，內容為 text 加上換行
 * 例：write note.txt hello world
 */
static void cmd_write(const char *args)
{
    /* 切出檔名 */
    char name[24];
    int n = 0;
    while (*args && *args != ' ' && n < (int)sizeof(name) - 1)
        name[n++] = *args++;
    name[n] = '\0';
    while (*args == ' ')
        args++;
    if (n == 0) {
        puts("usage: write <file> <text>\n");
        return;
    }

    /* 內容 = 剩下的文字 + 換行 */
    char data[LINE_MAX + 1];
    size_t len = strlen(args);
    memcpy(data, args, len);
    data[len++] = '\n';

    if (file_write(name, data, (uint32_t)len) < 0)
        printf("write: cannot write %s (name too long, directory full or disk full)\n", name);
    else
        printf("wrote %u bytes to %s\n", (unsigned)len, name);
}

/* rm <file>：刪除檔案 */
static void cmd_rm(const char *args)
{
    if (*args == '\0') {
        puts("usage: rm <file>\n");
        return;
    }
    if (file_delete(args) < 0)
        printf("rm: %s: no such file\n", args);
}

/* ps：列出所有行程 */
static void cmd_ps(const char *args)
{
    (void)args;
    static const char *state_names[] = { "unused", "ready", "running", "blocked", "zombie" };
    struct proc_info info;
    puts("  PID  PPID  STATE    NAME\n");
    for (int i = 0; ps(i, &info) == 0; i++) {
        printf("  %3d  %4d  ", info.pid, info.parent_pid);
        puts(state_names[info.state]);
        for (size_t pad = strlen(state_names[info.state]); pad < 9; pad++)
            putchar(' ');
        printf("%s\n", info.name);
    }
}

/* kill <pid>：終止行程 */
static void cmd_kill(const char *args)
{
    if (*args < '0' || *args > '9') {
        puts("usage: kill <pid>\n");
        return;
    }
    if (kill(atoi(args)) < 0)
        printf("kill: cannot kill process %s\n", args);
}

/* sleep <seconds>：睡眠期間 CPU 會去執行其他行程 */
static void cmd_sleep(const char *args)
{
    sleep_ticks((uint64_t)atoi(args) * TIMER_HZ);
}

/* 故意存取核心記憶體：示範核心的保護機制，shell 會被終止並重新啟動 */
static void cmd_crash(const char *args)
{
    (void)args;
    puts("writing to kernel memory at 0x10000...\n");
    *(volatile int *)0x10000 = 0;
}

static void cmd_exit(const char *args)
{
    (void)args;
    puts("bye!\n");
    exit(0);
}

/* 命令表：新增命令只要在這裡加一行 */
struct command {
    const char *name;
    void (*func)(const char *args);
    const char *help;
};

static const struct command commands[] = {
    { "help",   cmd_help,   "show this help" },
    { "echo",   cmd_echo,   "print the arguments" },
    { "clear",  cmd_clear,  "clear the screen" },
    { "uptime", cmd_uptime, "show time since boot" },
    { "mem",    cmd_mem,    "show free physical memory" },
    { "ls",     cmd_ls,     "list files" },
    { "cat",    cmd_cat,    "print a file: cat <file>" },
    { "write",  cmd_write,  "write a file: write <file> <text>" },
    { "rm",     cmd_rm,     "delete a file: rm <file>" },
    { "disk",   cmd_disk,   "hexdump a disk sector: disk <lba>" },
    { "ps",     cmd_ps,     "list processes" },
    { "kill",   cmd_kill,   "terminate a process: kill <pid>" },
    { "sleep",  cmd_sleep,  "sleep: sleep <seconds>" },
    { "crash",  cmd_crash,  "touch kernel memory (kernel will kill the shell)" },
    { "exit",   cmd_exit,   "exit the shell (kernel will restart it)" },
    { "reboot", cmd_reboot, "reboot the computer" },
};

#define NUM_COMMANDS (sizeof(commands) / sizeof(commands[0]))

static void cmd_help(const char *args)
{
    (void)args;
    puts("Available commands:\n");
    for (size_t i = 0; i < NUM_COMMANDS; i++) {
        printf("  %s", commands[i].name);
        for (size_t pad = strlen(commands[i].name); pad < 8; pad++)   /* 對齊 */
            putchar(' ');
        printf("- %s\n", commands[i].help);
    }
    puts("Other names are run as programs from the disk (marked [program] in 'ls').\n");
    puts("Add '&' at the end to run a program in the background, e.g. 'counter &'.\n");
}

/* ----------------------------------------------------------------------------
 * 解析並執行一行命令
 * ------------------------------------------------------------------------- */
static void execute(char *line)
{
    /* 跳過開頭的空白 */
    while (*line == ' ')
        line++;
    if (*line == '\0')
        return;

    /* 結尾的 & 代表背景執行：記下來並把它（與前面的空白）去掉 */
    int background = 0;
    size_t len = strlen(line);
    while (len > 0 && line[len - 1] == ' ')
        line[--len] = '\0';
    if (len > 0 && line[len - 1] == '&') {
        background = 1;
        line[--len] = '\0';
        while (len > 0 && line[len - 1] == ' ')
            line[--len] = '\0';
        if (len == 0)
            return;
    }

    /* 切出命令名稱：把第一個空白改成 '\0'，後面就是參數 */
    char *args = line;
    while (*args && *args != ' ')
        args++;
    if (*args) {
        *args++ = '\0';
        while (*args == ' ')
            args++;
    }

    for (size_t i = 0; i < NUM_COMMANDS; i++) {
        if (strcmp(line, commands[i].name) == 0) {
            commands[i].func(args);
            return;
        }
    }
    /* 不是內建命令：試著從檔案系統執行同名的程式 */
    int64_t code;
    if (background) {
        code = spawn(line, args, SPAWN_DETACHED);   /* 不等待，立刻回到提示字元 */
        if (code >= 0) {
            printf("[%d] %s started in background\n", (int)code, line);
            return;
        }
    } else {
        code = exec(line, args);                    /* spawn + wait */
    }
    if (code == EXEC_ERR_NOT_FOUND)
        printf("%s: command not found (try 'help' or 'ls')\n", line);
    else if (code == EXEC_ERR_NOT_EXEC)
        printf("%s: not an executable file\n", line);
    else if (code == EXEC_ERR_NO_PROC)
        printf("%s: too many processes or out of memory\n", line);
    else if (code != 0)
        printf("[%s exited with code %d]\n", line, (int)code);
}

int main(const char *args)
{
    (void)args;
    char line[LINE_MAX];

    printf("Welcome to miniOS shell (pid %d)! Type 'help' for a list of commands.\n", getpid());
    for (;;) {
        puts("miniOS> ");
        read_line(line, LINE_MAX);
        execute(line);
    }
    return 0;
}
