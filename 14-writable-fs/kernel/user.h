#ifndef USER_H
#define USER_H

#include <stdint.h>

/*
 * 使用者空間配置（虛擬位址，都在 1 GB 以上，不會和核心的恆等映射重疊）
 *   0x40000000 ~ 0x4000FFFF  程式碼與資料（16 頁 = 64 KB）
 *   0x401FC000 ~ 0x401FFFFF  使用者堆疊（4 頁 = 16 KB，往下長）
 */
#define USER_BASE        0x40000000ULL
#define USER_CODE_PAGES  16
#define USER_STACK_PAGES 4
#define USER_END         0x40200000ULL
#define USER_CODE_END    (USER_BASE + USER_CODE_PAGES * 4096ULL)
#define USER_STACK_TOP   USER_END
#define USER_STACK_BOTTOM (USER_STACK_TOP - USER_STACK_PAGES * 4096ULL)

void user_run(const void *program, uint64_t size);
void user_exit(int code);

#endif
