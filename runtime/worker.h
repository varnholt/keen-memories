// Does work on another processor core while the game goes on. Where there is none, as in a browser, it does a little with every picture.
#pragma once

int worker_is_beside(void);  // on another core

// Each call adds one piece of work. The pieces are numbered from 0 and done in this order.
void worker_add(void (*work)(unsigned number));
void worker_give_time(void);  // once for every picture, only matters without another core
unsigned worker_done(void);   // how many are finished
void worker_wait(void);       // until all are finished
