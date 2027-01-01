// Evaluation: a small neural net that is updated move by move.
#ifndef NET_H
#define NET_H
#include "board.h"

#define HIDDEN 128
#define INPUTS 768
#define QA 255
#define QB 64
#define SCALE 400

typedef struct {
  int16_t in[INPUTS][HIDDEN];
  int16_t in_bias[HIDDEN];
  int16_t out[2][HIDDEN];
  int16_t out_bias;
} Net;

// One ply of the search: the position, what the last move changed, and the net's first layer
typedef struct {
  Board b;
  Change c;
  _Alignas(64) int16_t layer[2][HIDDEN];
  uint8_t ready[2];
} Ply;

void net_init(void);
int net_read(const char *path);
void net_root(Ply *p); // call this on the first position of a search
int net_eval(Ply *p); // from the side to move, in centipawns. p[-1], p[-2]... must be the earlier plies
#endif
