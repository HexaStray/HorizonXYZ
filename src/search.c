#include "search.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define INF 32500
enum { UPPER = 1, LOWER, EXACT };

volatile int search_stop;
U64 search_nodes;

typedef struct { uint32_t key; int16_t score, eval; Move move; uint8_t depth, flag; } Entry; // flag also holds the age
typedef struct { Entry e[5]; uint32_t pad; } Bucket;
static Bucket *table;
static U64 buckets;
static uint8_t age;

static Ply line_[MAX_PLY + 8], *const line = line_ + 2;
static U64 keys[1024 + MAX_PLY + 8];
static int key_count;
static int16_t quiet_hist[2][64][64], take_hist[6][64][6];
static int16_t follow_hist[2][6][64][6][64]; // [took something][their piece][to][my piece][to]
static int32_t pawn_fix[2][16384];
static Move killer[MAX_PLY + 8][2], reply[6][64];
static Move pv[MAX_PLY + 8][MAX_PLY + 8];
static int pv_len[MAX_PLY + 8];
static Move moved[MAX_PLY + 8], skip[MAX_PLY + 8];
static int still[MAX_PLY + 8]; // static evaluation on the way down
static int lmr[64][64];
static int64_t start, hard_ms;
static U64 max_nodes;
static int seen_depth, noise;
static U64 noise_seed;

int64_t now_ms(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}
static inline int min(int a, int b) { return a < b ? a : b; }
static inline int max(int a, int b) { return a > b ? a : b; }
static inline int clamp(int x, int lo, int hi) { return x < lo ? lo : x > hi ? hi : x; }

void search_hash(int mb) {
  free(table);
  buckets = ((U64)mb << 20) / sizeof(Bucket);
  table = calloc(buckets, sizeof(Bucket));
}
void search_clear(void) {
  memset(table, 0, buckets * sizeof(Bucket));
  memset(quiet_hist, 0, sizeof quiet_hist); memset(take_hist, 0, sizeof take_hist); memset(follow_hist, 0, sizeof follow_hist);
  memset(pawn_fix, 0, sizeof pawn_fix); memset(reply, 0, sizeof reply);
}
void search_init(void) {
  for (int d = 1; d < 64; d++) for (int m = 1; m < 64; m++) lmr[d][m] = (int)(0.8 + log(d) * log(m) / 2.25);
}

static Bucket *bucket(U64 key) { return &table[(U64)(((unsigned __int128)key * buckets) >> 64)]; }
static Entry *probe(U64 key) {
  Bucket *b = bucket(key);
  for (int i = 0; i < 5; i++) if (b->e[i].key == (uint32_t)key && b->e[i].flag) return &b->e[i];
  return 0;
}
static void store(U64 key, int depth, int score, int eval, Move m, int flag, int ply) {
  Bucket *b = bucket(key);
  Entry *e = &b->e[0];
  int worst = 1000;
  for (int i = 0; i < 5; i++) {
    Entry *x = &b->e[i];
    if (x->key == (uint32_t)key) { e = x; break; }
    int worth = x->depth - 4 * ((age - (x->flag >> 2)) & 63) - (x->flag ? 0 : 500);
    if (worth < worst) { worst = worth; e = x; }
  }
  if (e->key == (uint32_t)key) {
    if (!m) m = e->move;
    if (flag != EXACT && depth + 3 < e->depth && (e->flag >> 2) == age) return;
  }
  if (score > MATE_NEAR) score += ply; else if (score < -MATE_NEAR) score -= ply;
  *e = (Entry){ (uint32_t)key, (int16_t)score, (int16_t)eval, m, (uint8_t)max(depth, 0), (uint8_t)(flag | age << 2) };
}

static int evaluate(int ply) {
  int v = net_eval(&line[ply]);
  if (noise) { // weaker levels misjudge positions, always the same way in one search
    U64 h = (line[ply].b.key ^ noise_seed) * 0x9E3779B97F4A7C15ULL;
    h ^= h >> 29; h *= 0xBF58476D1CE4E5B9ULL;
    int r = (int)(h >> 56 & 255) + (int)(h >> 48 & 255) + (int)(h >> 40 & 255) + (int)(h >> 32 & 255) - 510;
    v += (line[ply].b.turn ? -r : r) * noise / 150;
  }
  return clamp(v, -MATE_NEAR + 200, MATE_NEAR - 200);
}
static int corrected(const Board *b, int v) {
  v = v * (220 - b->half) / 220;
  return clamp(v + pawn_fix[b->turn][b->pawn_key & 16383] / 256, -MATE_NEAR + 200, MATE_NEAR - 200);
}

static int draw(const Board *b, int ply) {
  if (b->half >= 100) return 1;
  int n = key_count + ply, times = 0;
  for (int i = n - 4, stop = max(0, n - b->half); i >= stop; i -= 2)
    if (keys[i] == b->key && (i >= key_count || ++times == 2)) return 1;
  if (COUNT(occupied(b)) <= 3 && !(b->type[PAWN] | b->type[ROOK] | b->type[QUEEN])) return 1;
  return 0;
}
static int out_of_time(void) {
  if (search_stop) return 1;
  if (max_nodes && search_nodes >= max_nodes) search_stop = 1;
  else if (hard_ms && !(search_nodes & 1023) && now_ms() - start >= hard_ms) search_stop = 1;
  return search_stop;
}
static int play(int ply, Move m) {
  Ply *n = &line[ply + 1];
  n->ready[0] = n->ready[1] = 0;
  if (!board_make(&line[ply].b, &n->b, m, &n->c)) return 0;
  keys[key_count + ply + 1] = n->b.key;
  moved[ply] = m;
  return 1;
}

static inline void learn(int16_t *h, int by) { *h += by - *h * abs(by) / 16384; }
static inline int16_t *follow(int ply, int back, int type, int to) { // how well this move answers an earlier one
  if (ply < back || !moved[ply - back]) return 0;
  Move m = moved[ply - back];
  return &follow_hist[IS_CAPTURE(m) != 0][line[ply - back].b.at[FROM(m)]][TO(m)][type][to];
}
static inline int16_t *quiet_at(int ply, Move m) { return &quiet_hist[line[ply].b.turn][FROM(m)][TO(m)]; }
static int quiet_score(int ply, Move m) {
  int type = line[ply].b.at[FROM(m)], to = TO(m);
  int16_t *a = follow(ply, 1, type, to), *b = follow(ply, 2, type, to);
  return *quiet_at(ply, m) + (a ? *a : 0) + (b ? *b : 0);
}
static void learn_quiet(int ply, Move m, int by) {
  int type = line[ply].b.at[FROM(m)], to = TO(m);
  int16_t *a = follow(ply, 1, type, to), *b = follow(ply, 2, type, to);
  learn(quiet_at(ply, m), by);
  if (a) learn(a, by);
  if (b) learn(b, by);
}
static inline int victim(const Board *b, Move m) { return KIND(m) == ENPASSANT ? PAWN : b->at[TO(m)] == NONE ? PAWN : b->at[TO(m)]; }

static void rate(int ply, Move *list, int *score, int n, Move first) {
  const Board *b = &line[ply].b;
  Move before = ply ? moved[ply - 1] : 0, counter = before ? reply[line[ply - 1].b.at[FROM(before)]][TO(before)] : 0;
  for (int i = 0; i < n; i++) {
    Move m = list[i];
    if (m == first) score[i] = 1 << 30;
    else if (IS_NOISY(m)) {
      int v = IS_CAPTURE(m) ? victim(b, m) : 0;
      score[i] = (board_see(b, m, -30) ? 1 << 24 : -(1 << 24)) + v * 16384 * 2 + take_hist[b->at[FROM(m)]][TO(m)][v] + (IS_PROMO(m) ? 100000 : 0);
    } else if (IS_PROMO(m)) score[i] = -(1 << 25);
    else if (m == killer[ply][0]) score[i] = 1 << 22;
    else if (m == killer[ply][1]) score[i] = (1 << 22) - 1;
    else if (m == counter) score[i] = (1 << 22) - 2;
    else score[i] = quiet_score(ply, m);
  }
}
static Move next(Move *list, int *score, int n, int i) {
  int best = i;
  for (int j = i + 1; j < n; j++) if (score[j] > score[best]) best = j;
  Move m = list[best]; int s = score[best];
  list[best] = list[i]; score[best] = score[i]; list[i] = m; score[i] = s;
  return m;
}

static int calm(int ply, int alpha, int beta) { // captures only, until nothing is hanging
  search_nodes++;
  if (out_of_time()) return 0;
  const Board *b = &line[ply].b;
  seen_depth = max(seen_depth, ply);
  if (draw(b, ply)) return 0;
  int check = in_check(b);
  if (ply >= MAX_PLY - 1) return check ? 0 : evaluate(ply);
  Entry *e = probe(b->key);
  Move hit = e ? e->move : 0;
  int raw = -INF, best = -INF;
  if (e) {
    int s = e->score, f = e->flag & 3;
    if (s > MATE_NEAR) s -= ply; else if (s < -MATE_NEAR) s += ply;
    if (beta - alpha == 1 && (f == EXACT || (f == LOWER && s >= beta) || (f == UPPER && s <= alpha))) return s;
  }
  if (!check) {
    raw = e && e->eval != -INF ? e->eval : evaluate(ply);
    best = corrected(b, raw);
    if (best >= beta) return best;
    alpha = max(alpha, best);
  }
  Move list[MAX_MOVES]; int score[MAX_MOVES], n = board_moves(b, list, !check), legal = 0, old = alpha;
  Move top = 0;
  int base = best;
  rate(ply, list, score, n, hit);
  for (int i = 0; i < n; i++) {
    Move m = next(list, score, n, i);
    if (!check || (legal && best > -MATE_NEAR)) {
      if (!board_see(b, m, 0)) continue;
      if (!check && base + 180 <= alpha && !IS_PROMO(m) && !board_see(b, m, 1)) { best = max(best, base + 180); continue; }
    }
    if (!play(ply, m)) continue;
    legal++;
    int s = -calm(ply + 1, -beta, -alpha);
    if (search_stop) return 0;
    if (s > best) { best = s; if (s > alpha) { alpha = s; top = m; if (s >= beta) break; } }
  }
  if (check && !legal) return -MATE + ply;
  store(b->key, 0, best, raw, top, best >= beta ? LOWER : alpha > old ? EXACT : UPPER, ply);
  return best;
}

static int search(int ply, int depth, int alpha, int beta, int cut) {
  const Board *b = &line[ply].b;
  int root = !ply, wide = beta - alpha > 1, check = in_check(b);
  pv_len[ply] = 0;
  if (depth <= 0 && !check) return calm(ply, alpha, beta);
  depth = max(depth, 1);
  search_nodes++;
  if (out_of_time()) return 0;
  seen_depth = max(seen_depth, ply);
  if (!root) {
    if (draw(b, ply)) return 0;
    if (ply >= MAX_PLY - 1) return check ? 0 : evaluate(ply);
    alpha = max(alpha, -MATE + ply); beta = min(beta, MATE - ply - 1);
    if (alpha >= beta) return alpha;
  }
  Move left = skip[ply];
  Entry *e = left ? 0 : probe(b->key);
  Move hit = e ? e->move : 0;
  int hit_score = 0, hit_depth = -9, hit_flag = 0;
  if (e) {
    hit_score = e->score; hit_depth = e->depth; hit_flag = e->flag & 3;
    if (hit_score > MATE_NEAR) hit_score -= ply; else if (hit_score < -MATE_NEAR) hit_score += ply;
    if (!wide && hit_depth >= depth && b->half < 90 && (hit_flag == EXACT || (hit_flag == LOWER && hit_score >= beta) || (hit_flag == UPPER && hit_score <= alpha))) return hit_score;
  }
  int raw = -INF, eval = -INF, better = 0;
  killer[ply + 1][0] = killer[ply + 1][1] = 0;
  if (check) still[ply] = -INF;
  else {
    raw = left ? still[ply] : e && e->eval != -INF ? e->eval : evaluate(ply);
    eval = left ? raw : corrected(b, raw);
    still[ply] = eval;
    if (e && (hit_flag == EXACT || (hit_flag == LOWER && hit_score > eval) || (hit_flag == UPPER && hit_score < eval)) && abs(hit_score) < MATE_NEAR) eval = hit_score;
    better = ply > 1 && still[ply - 2] != -INF ? still[ply] > still[ply - 2] : 1;
  }
  if (!wide && !check && !left && abs(beta) < MATE_NEAR) {
    if (depth <= 8 && eval - 75 * (depth - better) >= beta) return (eval + beta) / 2; // far ahead already
    if (depth <= 3 && eval + 250 * depth + 50 < alpha) { int s = calm(ply, alpha, beta); if (s <= alpha || search_stop) return s; }
    U64 pieces = b->side[b->turn] & ~(b->type[PAWN] | b->type[KING]);
    if (depth >= 3 && eval >= beta && still[ply] >= beta - 20 * depth + 120 && pieces && ply && moved[ply - 1]) { // give them a free move
      int r = 3 + depth / 4 + min((eval - beta) / 200, 3);
      Ply *n = &line[ply + 1];
      board_pass(b, &n->b); n->c.n = 0; n->ready[0] = n->ready[1] = 0;
      keys[key_count + ply + 1] = n->b.key; moved[ply] = 0;
      int s = -search(ply + 1, depth - r, -beta, -beta + 1, !cut);
      if (search_stop) return 0;
      if (s >= beta) return s > MATE_NEAR ? beta : s;
    }
  }
  if (!hit && depth >= 4 && (wide || cut) && !left) depth--;

  Move list[MAX_MOVES], tried[64], took[32];
  int score[MAX_MOVES], n = board_moves(b, list, 0), legal = 0, quiets = 0, takes = 0, best = -INF, old = alpha;
  Move top = 0;
  rate(ply, list, score, n, hit);
  for (int i = 0; i < n; i++) {
    Move m = next(list, score, n, i);
    if (m == left) continue;
    int noisy = IS_NOISY(m), hist = noisy ? 0 : quiet_score(ply, m);
    if (!root && best > -MATE_NEAR) { // moves not worth a look at low depth
      int d = max(depth - lmr[min(depth, 63)][min(legal + 1, 63)], 0);
      if (!noisy && !check) {
        if (legal >= (3 + depth * depth) / (2 - better)) continue;
        if (d <= 7 && still[ply] + 110 + 90 * d <= alpha) continue;
        if (d <= 4 && hist < -3500 * depth) continue;
      }
      if (depth <= 8 && !board_see(b, m, noisy ? -90 * depth : -60 * d)) continue;
    }
    int more = 0;
    if (!root && m == hit && !left && depth >= 7 && hit_depth >= depth - 3 && (hit_flag & LOWER) && abs(hit_score) < MATE_NEAR && ply < seen_depth * 2) {
      int target = hit_score - 2 * depth; // is this the only good move?
      skip[ply] = m;
      int keep = still[ply], s = search(ply, (depth - 1) / 2, target - 1, target, cut);
      skip[ply] = 0; still[ply] = keep;
      if (search_stop) return 0;
      if (s < target) more = 1 + (!wide && s < target - 25);
      else if (target >= beta) return target;
      else if (hit_score >= beta) more = -1;
    }
    if (!play(ply, m)) continue;
    legal++;
    int gives = in_check(&line[ply + 1].b), d = depth - 1 + (more ? more : gives && !noisy && board_see(b, m, 0)), s;
    if (legal == 1) s = -search(ply + 1, d, -beta, -alpha, wide ? 0 : !cut);
    else {
      int r = 0;
      if (depth >= 3 && legal > 1 + wide) {
        r = lmr[min(depth, 63)][min(legal, 63)];
        if (noisy) r = r / 2;
        else r += !better + cut - hist / 8000;
        r -= wide + gives + (m == killer[ply][0]);
        r = clamp(r, 0, d - 1);
      }
      s = -search(ply + 1, d - r, -alpha - 1, -alpha, 1);
      if (s > alpha && r) s = -search(ply + 1, d, -alpha - 1, -alpha, !cut);
      if (s > alpha && s < beta) s = -search(ply + 1, d, -beta, -alpha, 0);
    }
    if (search_stop) return 0;
    if (s > best) {
      best = s;
      if (s > alpha) {
        alpha = s; top = m;
        if (wide) { pv[ply][0] = m; memcpy(pv[ply] + 1, pv[ply + 1], pv_len[ply + 1] * sizeof(Move)); pv_len[ply] = pv_len[ply + 1] + 1; }
      }
    }
    if (alpha >= beta) break;
    if (noisy) { if (takes < 32) took[takes++] = m; } else if (quiets < 64) tried[quiets++] = m;
  }
  if (!legal) return left ? alpha : check ? -MATE + ply : 0;
  if (best >= beta) {
    int by = min(16 * depth * depth + 32 * depth, 1600);
    if (!IS_NOISY(top)) {
      if (killer[ply][0] != top) { killer[ply][1] = killer[ply][0]; killer[ply][0] = top; }
      if (ply && moved[ply - 1]) reply[line[ply - 1].b.at[FROM(moved[ply - 1])]][TO(moved[ply - 1])] = top;
      learn_quiet(ply, top, by);
      for (int i = 0; i < quiets; i++) learn_quiet(ply, tried[i], -by);
    } else learn(&take_hist[b->at[FROM(top)]][TO(top)][victim(b, top)], by);
    for (int i = 0; i < takes; i++) learn(&take_hist[b->at[FROM(took[i])]][TO(took[i])][victim(b, took[i])], -by);
  }
  if (!left) {
    int flag = best >= beta ? LOWER : alpha > old ? EXACT : UPPER;
    if (!check && !(top && IS_NOISY(top)) && abs(best) < MATE_NEAR && !(flag == LOWER && best <= still[ply]) && !(flag == UPPER && best >= still[ply])) {
      int32_t *f = &pawn_fix[b->turn][b->pawn_key & 16383];
      int w = min(depth + 1, 16);
      *f = clamp((*f * (256 - w) + (best - still[ply]) * 256 * w) / 256, -60 * 256, 60 * 256);
    }
    store(b->key, depth, best, raw, top, flag, ply);
  }
  return best;
}

static void report(int depth, int score, int64_t ms) {
  char out[1400], m[6];
  int n = snprintf(out, sizeof out, "info depth %d seldepth %d score ", depth, seen_depth);
  if (abs(score) > MATE_NEAR) n += snprintf(out + n, sizeof out - n, "mate %d", score > 0 ? (MATE - score + 1) / 2 : -(MATE + score) / 2);
  else n += snprintf(out + n, sizeof out - n, "cp %d", score);
  n += snprintf(out + n, sizeof out - n, " nodes %llu nps %llu time %lld pv", (unsigned long long)search_nodes, (unsigned long long)(search_nodes * 1000 / (U64)(ms + 1)), (long long)ms);
  for (int i = 0; i < pv_len[0]; i++) { move_text(pv[0][i], m); n += snprintf(out + n, sizeof out - n, " %s", m); }
  say(out);
}

// Lower ratings get fewer nodes and a shakier judgement. How much fewer comes from
// matches against Stockfish at its own rated levels.
static void weaken(int elo) {
  static const int rating[] = { 500, 900, 1200, 1500, 2000, 2400, 2800, TOP_ELO };
  static const double handicap[] = { 22.9, 20, 18, 16.1, 12.4, 8.7, 4.7, 3 };
  noise = 0;
  if (!elo || elo >= TOP_ELO) return;
  elo = max(elo, 500);
  int i = 0;
  while (elo > rating[i + 1]) i++;
  double x = handicap[i] + (handicap[i + 1] - handicap[i]) * (elo - rating[i]) / (rating[i + 1] - rating[i]);
  noise = (int)(6 + x * x * 0.55);
  U64 n = (U64)(600000 * pow(0.68, x)) + 24;
  if (!max_nodes || n < max_nodes) max_nodes = n;
  noise_seed = (U64)now_ms() * 0x2545F4914F6CDD1DULL + search_nodes + 1;
}

Move search_go(const Board *b, const U64 *past, int count, const Limits *l, int *score_out) {
  start = now_ms();
  search_stop = 0; search_nodes = 0;
  age = (age + 1) & 63;
  key_count = min(count, 1000);
  memcpy(keys, past + count - key_count, key_count * sizeof(U64));
  keys[key_count] = b->key;
  memset(killer, 0, sizeof killer); memset(skip, 0, sizeof skip); memset(moved, 0, sizeof moved);
  line[0].b = *b; line[0].c.n = 0;
  net_root(&line[0]);
  max_nodes = l->nodes; hard_ms = 0;
  int64_t soft = 0;
  if (l->movetime) { hard_ms = max(l->movetime - 5, 1); }
  else if (l->time[b->turn]) {
    int64_t left = max(l->time[b->turn] - 30, 5), inc = l->inc[b->turn];
    int go = l->to_go ? l->to_go : 24;
    soft = left / go + inc * 3 / 4;
    if (soft > left / 3) soft = left / 3;
    hard_ms = soft * 4 < left / 2 ? soft * 4 : left / 2;
    if (hard_ms < 1) hard_ms = 1;
  }
  noise = 0;
  weaken(l->elo);

  Move list[MAX_MOVES], best = 0;
  Board n; Change c;
  int k = board_moves(b, list, 0), legal = 0, score = 0;
  for (int i = 0; i < k; i++) if (board_make(b, &n, list[i], &c)) { if (!best) best = list[i]; legal++; }
  if (!legal) { *score_out = in_check(b) ? -MATE : 0; return 0; }

  int top = l->depth ? min(l->depth, MAX_PLY - 20) : MAX_PLY - 20, same = 0;
  for (int depth = 1; depth <= top; depth++) {
    seen_depth = 0;
    int w = 18, lo = depth > 4 ? max(score - w, -INF) : -INF, hi = depth > 4 ? min(score + w, INF) : INF, s;
    for (;;) {
      s = search(0, depth, lo, hi, 0);
      if (search_stop) break;
      if (s <= lo) { hi = (lo + hi) / 2; lo = max(s - w, -INF); }
      else if (s >= hi) hi = min(s + w, INF);
      else break;
      w += w;
      if (w > 600) { lo = -INF; hi = INF; }
    }
    if (search_stop) { if (pv_len[0]) best = pv[0][0]; break; }
    score = s;
    if (pv_len[0]) { same = pv[0][0] == best ? same + 1 : 0; best = pv[0][0]; }
    int64_t ms = now_ms() - start;
    if (!l->quiet) report(depth, score, ms);
    if (l->infinite) continue;
    if (l->soft_nodes && search_nodes >= l->soft_nodes) break;
    if (soft && (ms >= soft * (same > 5 ? 7 : same > 2 ? 10 : 15) / 10 || (legal == 1 && depth > 6))) break;
    if (abs(score) > MATE_NEAR && depth > 2 * (MATE - abs(score)) + 6) break;
  }
  noise = 0;
  *score_out = score;
  return best;
}
