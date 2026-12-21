#ifndef TIMER_H
#define TIMER_H

#include <stdint.h>

#define TIMER_HZ 100        /* 每秒 100 次計時器中斷，即每 10 ms 一次 */

void timer_init(void);
uint64_t timer_ticks(void);

#endif
