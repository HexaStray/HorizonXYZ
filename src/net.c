#include "net.h"
#include <stdio.h>
#include <string.h>

static Net net;
static int loaded = 0;

#ifndef NO_NET
static const unsigned char built_in[] = {
#embed "horizon.net"
};
#endif

void net_init(void) {
#ifndef NO_NET
  memcpy(&net, built_in, sizeof net);
  loaded = 1;
#endif
}
int net_read(const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f) return 0;
  int ok = fread(&net, 1, sizeof net - sizeof(int16_t) * 0, f) >= sizeof(net.in) + sizeof(net.in_bias) + sizeof(net.out) + 2;
  fclose(f);
  return loaded = ok;
}

// Each side looks at the board from its own end, mirrored so its king is on the a-d files
static inline int input(int view, int king, int side, int type, int sq) {
  if (view) sq ^= 56;
  if (FILE(king) > 3) sq ^= 7;
  return ((side != view) * 6 + type) * 64 + sq;
}
static inline void add(int16_t *restrict to, const int16_t *restrict w) { for (int i = 0; i < HIDDEN; i++) to[i] += w[i]; }

static void rebuild(Ply *p, int view) {
  const Board *b = &p->b;
  int k = king_of(b, view);
  memcpy(p->layer[view], net.in_bias, sizeof net.in_bias);
  for (U64 o = occupied(b); o; o &= o - 1) { int s = LSB(o); add(p->layer[view], net.in[input(view, k, b->side[1] >> s & 1, b->at[s], s)]); }
  p->ready[view] = 1;
}
static void step(Ply *p, int view) {
  const Change *c = &p->c;
  const int16_t *plus[2], *minus[2], *restrict from = p[-1].layer[view];
  int16_t *restrict to = p->layer[view];
  int a = 0, r = 0, k = king_of(&p->b, view);
  for (int i = 0; i < c->n; i++) { const int16_t *w = net.in[input(view, k, c->side[i], c->piece[i], c->sq[i])]; if (c->add[i]) plus[a++] = w; else minus[r++] = w; }
  if (!a) memcpy(to, from, sizeof p->layer[view]); // a passed turn
  else if (r == 1) for (int i = 0; i < HIDDEN; i++) to[i] = from[i] + plus[0][i] - minus[0][i];
  else if (a == 1) for (int i = 0; i < HIDDEN; i++) to[i] = from[i] + plus[0][i] - minus[0][i] - minus[1][i];
  else for (int i = 0; i < HIDDEN; i++) to[i] = from[i] + plus[0][i] + plus[1][i] - minus[0][i] - minus[1][i];
  p->ready[view] = 1;
}
static void update(Ply *p, int view) {
  Ply *q = p;
  int half = FILE(king_of(&p->b, view)) > 3;
  while (!q->ready[view]) {
    if ((FILE(king_of(&q[-1].b, view)) > 3) != half) { rebuild(p, view); return; } // the king crossed the middle
    q--;
  }
  while (q != p) step(++q, view);
}

// Only used to play the very first training games, before there was a net
static int first_steps(const Board *b) {
  static const int value[6] = { 100, 310, 325, 500, 950, 0 };
  int s = 0;
  for (U64 o = occupied(b); o; o &= o - 1) {
    int q = LSB(o), black = b->side[1] >> q & 1, t = b->at[q], r = black ? 7 - RANK(q) : RANK(q), f = FILE(q), edge = f < 4 ? f : 7 - f, mid = edge + (r < 4 ? r : 7 - r);
    int v = value[t] + (t == PAWN ? r * r * 2 + edge * 3 : t == KING ? -mid * 6 : mid * (t == KNIGHT ? 8 : 3));
    s += black ? -v : v;
  }
  return (b->turn ? -s : s) + 10;
}

void net_root(Ply *p) { rebuild(p, 0); rebuild(p, 1); }

int net_eval(Ply *p) {
  if (!loaded) return first_steps(&p->b);
  int32_t sum = 0;
  for (int v = 0; v < 2; v++) {
    int view = v ? !p->b.turn : p->b.turn;
    if (!p->ready[view]) update(p, view);
    const int16_t *restrict x = p->layer[view], *restrict w = net.out[v];
    for (int i = 0; i < HIDDEN; i++) {
      int16_t c = x[i] < 0 ? 0 : x[i] > QA ? QA : x[i];
      sum += (int32_t)(int16_t)(c * w[i]) * c; // the square of c, times its weight
    }
  }
  return (sum / QA + net.out_bias) * SCALE / (QA * QB);
}
