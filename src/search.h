#ifndef SEARCH_H
#define SEARCH_H
#include "net.h"

#define MATE 32000
#define MATE_NEAR 31000
#define MAX_PLY 120
#define TOP_ELO 2900

typedef struct {
  int depth, movetime, time[2], inc[2], to_go, infinite, elo, quiet;
  U64 nodes, soft_nodes;
} Limits;

extern volatile int search_stop;
extern U64 search_nodes;
extern void (*say)(const char *line);

void search_init(void);
void search_hash(int mb);
void search_clear(void);
// keys: every earlier position in the game, for repetitions. Returns the move, and its score in *score
Move search_go(const Board *b, const U64 *keys, int count, const Limits *l, int *score);
int64_t now_ms(void);
#endif
