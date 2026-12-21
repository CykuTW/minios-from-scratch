#ifndef PROCESS_H
#define PROCESS_H

#include <stdint.h>
#include "idt.h"
#include "fs_format.h"

/*
 * 使用者空間配置（每個行程都一樣，但各自對應到不同的實體記憶體）
 *   0x40000000 ~ 0x4000FFFF  程式碼與資料（16 頁 = 64 KB）
 *   0x401FC000 ~ 0x401FFFFF  堆疊（4 頁 = 16 KB），最頂端 128 bytes 放命令列參數
 */
#define USER_BASE         0x40000000ULL
#define USER_CODE_PAGES   16
#define USER_STACK_PAGES  4
#define USER_CODE_END     (USER_BASE + USER_CODE_PAGES * 4096ULL)
#define USER_STACK_TOP    0x40200000ULL
#define USER_STACK_BOTTOM (USER_STACK_TOP - USER_STACK_PAGES * 4096ULL)
#define USER_ARGS_MAX     128

/* 可執行檔格式（見 user/crt0.asm）：16 bytes 標頭，魔術數字 "MXE1"，進入點在 offset 16 */
#define EXE_MAGIC        "MXE1"
#define EXE_HEADER_SIZE  16

/* exec 失敗時的回傳值（必須與 user/ulib.h 一致） */
#define EXEC_ERR_NOT_FOUND (-100)   /* 找不到檔案 */
#define EXEC_ERR_NOT_EXEC  (-101)   /* 不是可執行檔 */
#define EXEC_ERR_NO_PROC   (-102)   /* 行程表滿了或記憶體不足 */

#define MAX_PROCESSES 8

enum process_state {
    PROC_UNUSED = 0,    /* 這一格是空的 */
    PROC_RUNNING,       /* 正在 CPU 上執行 */
    PROC_WAITING,       /* 等待子行程結束（第 16 章是單工：父行程 exec 後就在這個狀態） */
};

/*
 * 行程控制區塊（PCB, Process Control Block）：核心記錄一個行程所需的一切
 */
struct process {
    int pid;
    enum process_state state;
    char name[FS_NAME_MAX];
    uint64_t pml4;                      /* 位址空間：放進 CR3 的值 */
    struct interrupt_frame frame;       /* 不在執行時，保存它的所有暫存器 */
    struct process *parent;             /* 誰 exec 了它（shell 為 0） */
};

void process_start_shell(void);
int process_current_pid(void);
int64_t process_exec(struct interrupt_frame *frame, const char *name, const char *args);
void process_exit(struct interrupt_frame *frame, int code);

#endif
