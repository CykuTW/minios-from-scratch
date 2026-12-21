#ifndef USER_H
#define USER_H

#include <stdint.h>
#include "idt.h"

/*
 * 使用者空間配置（虛擬位址，都在 1 GB 以上，不會和核心的恆等映射重疊）
 *
 *   Shell（嵌入在核心裡，開機時載入）
 *     0x40000000 ~ 0x4000FFFF  程式碼與資料（16 頁 = 64 KB）
 *     0x401FC000 ~ 0x401FFFFF  堆疊（4 頁 = 16 KB，往下長）
 *
 *   程式（第 15 章：從檔案系統載入，由 shell 透過 exec 執行）
 *     0x40400000 ~ 0x4040FFFF  程式碼與資料（16 頁 = 64 KB）
 *     0x405FC000 ~ 0x405FFFFF  堆疊（4 頁 = 16 KB），最頂端 128 bytes 放命令列參數
 */
#define USER_BASE        0x40000000ULL
#define USER_CODE_PAGES  16
#define USER_STACK_PAGES 4
#define USER_END         0x40200000ULL
#define USER_CODE_END    (USER_BASE + USER_CODE_PAGES * 4096ULL)
#define USER_STACK_TOP   USER_END
#define USER_STACK_BOTTOM (USER_STACK_TOP - USER_STACK_PAGES * 4096ULL)

#define PROG_BASE        0x40400000ULL
#define PROG_CODE_PAGES  16
#define PROG_STACK_PAGES 4
#define PROG_CODE_END    (PROG_BASE + PROG_CODE_PAGES * 4096ULL)
#define PROG_STACK_TOP   0x40600000ULL
#define PROG_STACK_BOTTOM (PROG_STACK_TOP - PROG_STACK_PAGES * 4096ULL)
#define PROG_ARGS_MAX    128

/*
 * 可執行檔格式（miniOS 自訂，極簡版）：
 *   offset 0  : 魔術數字 "MXE1"（4 bytes）
 *   offset 4  : 保留（12 bytes）
 *   offset 16 : 程式進入點 _start
 * 整個檔案直接複製到載入位址就能執行（見 user/crt0.asm）。
 */
#define EXE_MAGIC        "MXE1"
#define EXE_HEADER_SIZE  16

/* exec 失敗時的回傳值（必須與 user/ulib.h 一致） */
#define EXEC_ERR_NOT_FOUND (-100)   /* 找不到檔案 */
#define EXEC_ERR_NOT_EXEC  (-101)   /* 不是可執行檔（魔術數字不對，或太大） */
#define EXEC_ERR_BUSY      (-102)   /* 已經有程式在執行（程式不能再 exec） */

void user_run(const void *program, uint64_t size);
int64_t user_exec(struct interrupt_frame *frame, const char *name, const char *args);
void user_exit(struct interrupt_frame *frame, int code);

#endif
