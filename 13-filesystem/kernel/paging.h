#ifndef PAGING_H
#define PAGING_H

#include <stdint.h>

/* 分頁表項的旗標位元 */
#define PTE_PRESENT 0x001   /* 存在 */
#define PTE_WRITE   0x002   /* 可寫 */
#define PTE_USER    0x004   /* 使用者模式（ring 3）可存取 */
#define PTE_HUGE    0x080   /* 大分頁（在 PD 中代表 2 MB 分頁） */

void paging_map_page(uint64_t virt, uint64_t phys, uint64_t flags);

#endif
