#include "board.h"
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

int chess960 = 0;

static U64 pawn_att[2][64], knight_att[64], king_att[64];
static U64 between[64][64]; // squares strictly between two squares on a line
typedef struct { U64 mask, magic, *table; int shift; } Magic;
static Magic bishop_m[64], rook_m[64];
static U64 tables[5248 + 102400];
static U64 z_piece[2][6][64], z_rook[64], z_ep[8], z_turn;

static U64 ray(int type, int sq, U64 occ) { // slow version, only used to fill the tables
  static const int dir[2][4][2] = { { { 1, 1 }, { 1, -1 }, { -1, 1 }, { -1, -1 } }, { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } } };
  U64 out = 0;
  for (int d = 0; d < 4; d++) {
    int r = RANK(sq) + dir[type][d][0], f = FILE(sq) + dir[type][d][1];
    for (; r >= 0 && r < 8 && f >= 0 && f < 8; r += dir[type][d][0], f += dir[type][d][1]) {
      out |= BIT(r * 8 + f);
      if (occ & BIT(r * 8 + f)) break;
    }
  }
  return out;
}

static U64 *find_magic(Magic *m, int type, int sq, U64 *table, U64 *seed) {
  U64 edge = ((0xFFULL | 0xFFULL << 56) & ~(0xFFULL << (sq & 56))) | ((0x0101010101010101ULL | 0x8080808080808080ULL) & ~(0x0101010101010101ULL << FILE(sq)));
  static U64 occ[4096], ref[4096];
  static int used[4096], round;
  int n = 0;
  m->mask = ray(type, sq, 0) & ~edge;
  m->shift = 64 - COUNT(m->mask);
  m->table = table;
  U64 sub = 0;
  do { occ[n] = sub; ref[n++] = ray(type, sq, sub); sub = (sub - m->mask) & m->mask; } while (sub);
  for (;;) {
    m->magic = random64(seed) & random64(seed) & random64(seed);
    if (COUNT((m->mask * m->magic) >> 56) < 6) continue;
    int i = 0;
    for (round++; i < n; i++) {
      int at = (int)((occ[i] * m->magic) >> m->shift);
      if (used[at] != round) { used[at] = round; table[at] = ref[i]; }
      else if (table[at] != ref[i]) break;
    }
    if (i == n) return table + n;
  }
}

static inline U64 bishop_attacks(int sq, U64 occ) { const Magic *m = &bishop_m[sq]; return m->table[((occ & m->mask) * m->magic) >> m->shift]; }
static inline U64 rook_attacks(int sq, U64 occ) { const Magic *m = &rook_m[sq]; return m->table[((occ & m->mask) * m->magic) >> m->shift]; }

U64 piece_attacks(int type, int sq, U64 occ) {
  switch (type) {
    case KNIGHT: return knight_att[sq];
    case BISHOP: return bishop_attacks(sq, occ);
    case ROOK: return rook_attacks(sq, occ);
    case QUEEN: return bishop_attacks(sq, occ) | rook_attacks(sq, occ);
    case KING: return king_att[sq];
  }
  return 0;
}

void board_init(void) {
  U64 seed = 0x58595A20484F5249ULL, *t = tables; // "XYZ HORI"
  for (int s = 0; s < 64; s++) {
    for (int dr = -2; dr <= 2; dr++) for (int df = -2; df <= 2; df++) {
      int r = RANK(s) + dr, f = FILE(s) + df;
      if (r < 0 || r > 7 || f < 0 || f > 7 || (!dr && !df)) continue;
      U64 b = BIT(r * 8 + f);
      if (abs(dr) + abs(df) == 3) knight_att[s] |= b;
      if (abs(dr) < 2 && abs(df) < 2) king_att[s] |= b;
      if (abs(df) == 1 && dr == 1) pawn_att[WHITE][s] |= b;
      if (abs(df) == 1 && dr == -1) pawn_att[BLACK][s] |= b;
    }
    t = find_magic(&bishop_m[s], 0, s, t, &seed);
  }
  for (int s = 0; s < 64; s++) t = find_magic(&rook_m[s], 1, s, t, &seed);
  for (int a = 0; a < 64; a++) for (int b = 0; b < 64; b++) {
    if (a == b) continue;
    if (RANK(a) == RANK(b) || FILE(a) == FILE(b)) between[a][b] = rook_attacks(a, BIT(b)) & rook_attacks(b, BIT(a));
  }
  for (int c = 0; c < 2; c++) for (int p = 0; p < 6; p++) for (int s = 0; s < 64; s++) z_piece[c][p][s] = random64(&seed);
  for (int s = 0; s < 64; s++) z_rook[s] = random64(&seed);
  for (int f = 0; f < 8; f++) z_ep[f] = random64(&seed);
  z_turn = random64(&seed);
}

static inline void put(Board *b, int side, int type, int sq) {
  b->type[type] |= BIT(sq); b->side[side] |= BIT(sq); b->at[sq] = type;
  b->key ^= z_piece[side][type][sq];
  if (type == PAWN) b->pawn_key ^= z_piece[side][type][sq];
}
static inline void lift(Board *b, int side, int type, int sq) {
  b->type[type] ^= BIT(sq); b->side[side] ^= BIT(sq); b->at[sq] = NONE;
  b->key ^= z_piece[side][type][sq];
  if (type == PAWN) b->pawn_key ^= z_piece[side][type][sq];
}
static inline void note(Change *c, int add, int side, int type, int sq) {
  c->add[c->n] = add; c->side[c->n] = side; c->piece[c->n] = type; c->sq[c->n++] = sq;
}

U64 board_attackers(const Board *b, int sq, U64 occ) {
  return (pawn_att[BLACK][sq] & b->type[PAWN] & b->side[WHITE]) | (pawn_att[WHITE][sq] & b->type[PAWN] & b->side[BLACK])
    | (knight_att[sq] & b->type[KNIGHT]) | (king_att[sq] & b->type[KING])
    | (bishop_attacks(sq, occ) & (b->type[BISHOP] | b->type[QUEEN])) | (rook_attacks(sq, occ) & (b->type[ROOK] | b->type[QUEEN]));
}

int board_parse(Board *b, const char *fen) {
  memset(b, 0, sizeof *b);
  memset(b->at, NONE, 64);
  b->ep = 64; b->full = 1;
  int r = 7, f = 0;
  for (; *fen && *fen != ' '; fen++) {
    if (*fen == '/') { r--; f = 0; }
    else if (isdigit((unsigned char)*fen)) f += *fen - '0';
    else {
      static const char names[] = "pnbrqk";
      const char *p = strchr(names, tolower((unsigned char)*fen));
      if (!p || r < 0 || f > 7) return 0;
      put(b, isupper((unsigned char)*fen) ? WHITE : BLACK, (int)(p - names), r * 8 + f++);
    }
  }
  if (COUNT(b->type[KING] & b->side[0]) != 1 || COUNT(b->type[KING] & b->side[1]) != 1) return 0;
  while (*fen == ' ') fen++;
  b->turn = *fen == 'b'; if (*fen) fen++;
  while (*fen == ' ') fen++;
  for (; *fen && *fen != ' '; fen++) { // KQkq, or files such as HAha
    if (*fen == '-') continue;
    int c = isupper((unsigned char)*fen) ? WHITE : BLACK, l = tolower((unsigned char)*fen), home = c ? 56 : 0, k = king_of(b, c);
    U64 rooks = b->type[ROOK] & b->side[c] & (0xFFULL << home);
    if (RANK(k) != home / 8) continue;
    U64 right = rooks & ~((BIT(k) << 1) - 1), left = rooks & (BIT(k) - 1);
    if (l == 'k') { if (right) b->rooks |= BIT(63 - __builtin_clzll(right)); }
    else if (l == 'q') { if (left) b->rooks |= BIT(LSB(left)); }
    else if (l >= 'a' && l <= 'h' && (rooks & BIT(home + l - 'a'))) b->rooks |= BIT(home + l - 'a');
  }
  while (*fen == ' ') fen++;
  if (*fen >= 'a' && *fen <= 'h' && fen[1]) {
    int s = *fen - 'a' + 8 * (fen[1] - '1');
    if (s >= 0 && s < 64 && (pawn_att[!b->turn][s] & b->type[PAWN] & b->side[b->turn])) b->ep = s;
  }
  while (*fen && *fen != ' ') fen++;
  if (*fen) { char *end; b->half = (uint8_t)strtol(fen, &end, 10); int n = (int)strtol(end, 0, 10); if (n > 0) b->full = n; }
  for (U64 x = b->rooks; x; x &= x - 1) b->key ^= z_rook[LSB(x)];
  if (b->ep < 64) b->key ^= z_ep[FILE(b->ep)];
  if (b->turn) b->key ^= z_turn;
  return !(board_attackers(b, king_of(b, !b->turn), occupied(b)) & b->side[b->turn]);
}

static inline Move *pawn_push(Move *o, int from, int to, int kind, int noisy_only) {
  if (RANK(to) == 0 || RANK(to) == 7) {
    *o++ = MOVE(from, to, PROMO + 3 + kind);
    if (!noisy_only) for (int p = 2; p >= 0; p--) *o++ = MOVE(from, to, PROMO + p + kind);
  } else if (kind || !noisy_only) *o++ = MOVE(from, to, kind);
  return o;
}

int board_moves(const Board *b, Move *list, int noisy_only) {
  Move *o = list;
  int us = b->turn, up = us ? -8 : 8;
  U64 mine = b->side[us], his = b->side[!us], occ = mine | his, pawns = b->type[PAWN] & mine;
  for (U64 p = pawns; p; p &= p - 1) {
    int s = LSB(p);
    for (U64 t = pawn_att[us][s] & his; t; t &= t - 1) o = pawn_push(o, s, LSB(t), CAPTURE, noisy_only);
    if (!(occ & BIT(s + up))) {
      o = pawn_push(o, s, s + up, QUIET, noisy_only);
      if (!noisy_only && RANK(s) == (us ? 6 : 1) && !(occ & BIT(s + 2 * up))) *o++ = MOVE(s, s + 2 * up, LEAP);
    }
  }
  if (b->ep < 64) for (U64 t = pawn_att[!us][b->ep] & pawns; t; t &= t - 1) *o++ = MOVE(LSB(t), b->ep, ENPASSANT);
  for (int type = KNIGHT; type <= KING; type++)
    for (U64 p = b->type[type] & mine; p; p &= p - 1) {
      int s = LSB(p);
      U64 a = piece_attacks(type, s, occ) & ~mine;
      for (U64 t = a & his; t; t &= t - 1) *o++ = MOVE(s, LSB(t), CAPTURE);
      if (!noisy_only) for (U64 t = a & ~his; t; t &= t - 1) *o++ = MOVE(s, LSB(t), QUIET);
    }
  if (!noisy_only && (b->rooks & mine) && !in_check(b)) {
    int k = king_of(b, us), home = us ? 56 : 0;
    for (U64 r = b->rooks & mine; r; r &= r - 1) {
      int s = LSB(r), kt = home + (s > k ? 6 : 2), rt = home + (s > k ? 5 : 3);
      U64 free = occ ^ BIT(k) ^ BIT(s);
      if (free & (between[k][kt] | BIT(kt) | between[s][rt] | BIT(rt) | between[k][s])) continue;
      int ok = 1;
      for (U64 path = between[k][kt] | BIT(kt); path && ok; path &= path - 1) ok = !(board_attackers(b, LSB(path), free) & his);
      if (ok) *o++ = MOVE(k, s, CASTLE);
    }
  }
  return (int)(o - list);
}

int board_make(const Board *b, Board *n, Move m, Change *c) {
  *n = *b;
  int us = b->turn, from = FROM(m), to = TO(m), kind = KIND(m), type = b->at[from];
  c->n = 0;
  if (n->ep < 64) n->key ^= z_ep[FILE(n->ep)];
  n->ep = 64; n->half++;
  lift(n, us, type, from); note(c, 0, us, type, from);
  if (kind == CASTLE) {
    int home = us ? 56 : 0, kt = home + (to > from ? 6 : 2), rt = home + (to > from ? 5 : 3);
    lift(n, us, ROOK, to); note(c, 0, us, ROOK, to);
    put(n, us, KING, kt); note(c, 1, us, KING, kt);
    put(n, us, ROOK, rt); note(c, 1, us, ROOK, rt);
  } else {
    if (IS_CAPTURE(m)) {
      int at = kind == ENPASSANT ? (us ? to + 8 : to - 8) : to, victim = b->at[at];
      lift(n, !us, victim, at); note(c, 0, !us, victim, at);
      n->half = 0;
    }
    int end = kind >= PROMO ? PROMO_TO(m) : type;
    put(n, us, end, to); note(c, 1, us, end, to);
    if (type == PAWN) n->half = 0;
    if (kind == LEAP && (pawn_att[us][(from + to) / 2] & n->type[PAWN] & n->side[!us])) { n->ep = (from + to) / 2; n->key ^= z_ep[FILE(n->ep)]; }
  }
  if (b->rooks) {
    U64 gone = b->rooks & (BIT(from) | BIT(to) | (type == KING ? b->side[us] : 0));
    n->rooks ^= gone;
    for (; gone; gone &= gone - 1) n->key ^= z_rook[LSB(gone)];
  }
  n->turn = !us; n->key ^= z_turn; n->full += us;
  return !(board_attackers(n, king_of(n, us), occupied(n)) & n->side[!us]);
}

void board_pass(const Board *b, Board *n) {
  *n = *b;
  if (n->ep < 64) n->key ^= z_ep[FILE(n->ep)];
  n->ep = 64; n->half++; n->turn = !b->turn; n->key ^= z_turn;
}

// Does the exchange on the target square win at least this much?
int board_see(const Board *b, Move m, int threshold) {
  static const int value[7] = { 100, 320, 330, 500, 950, 0, 0 };
  int kind = KIND(m), from = FROM(m), to = TO(m);
  if (kind == CASTLE) return threshold <= 0;
  int next = b->at[from], gain = kind == ENPASSANT ? 100 : value[b->at[to]];
  if (kind >= PROMO) { next = PROMO_TO(m); gain += value[next] - 100; }
  gain -= threshold;
  if (gain < 0) return 0;
  gain -= value[next];
  if (gain >= 0) return 1;
  U64 occ = (occupied(b) ^ BIT(from)) | BIT(to);
  if (kind == ENPASSANT) occ ^= BIT(b->turn ? to + 8 : to - 8);
  U64 diag = b->type[BISHOP] | b->type[QUEEN], line = b->type[ROOK] | b->type[QUEEN], all = board_attackers(b, to, occ) & occ;
  int side = !b->turn;
  for (;;) {
    U64 mine = all & b->side[side];
    if (!mine) break;
    int t = PAWN;
    while (!(mine & b->type[t])) t++;
    occ ^= BIT(LSB(mine & b->type[t]));
    if (t == PAWN || t == BISHOP || t == QUEEN) all |= bishop_attacks(to, occ) & diag;
    if (t == ROOK || t == QUEEN) all |= rook_attacks(to, occ) & line;
    all &= occ;
    side = !side;
    gain = -gain - 1 - value[t];
    if (gain >= 0) {
      if (t == KING && (all & b->side[side])) side = !side; // the king can't take a guarded piece
      break;
    }
  }
  return b->turn != side;
}

void move_text(Move m, char *out) {
  int from = FROM(m), to = TO(m);
  if (KIND(m) == CASTLE && !chess960) to = (to & 56) + (to > from ? 6 : 2);
  out[0] = 'a' + FILE(from); out[1] = '1' + RANK(from); out[2] = 'a' + FILE(to); out[3] = '1' + RANK(to);
  out[4] = IS_PROMO(m) ? "nbrq"[KIND(m) & 3] : 0;
  out[5] = 0;
}

Move move_parse(const Board *b, const char *text) {
  Move list[MAX_MOVES];
  Board n; Change c;
  int len = 0;
  while (text[len] && !isspace((unsigned char)text[len])) len++;
  for (int i = 0, k = board_moves(b, list, 0); i < k; i++) {
    char s[6];
    move_text(list[i], s);
    int same = (int)strlen(s) == len && !strncmp(s, text, len);
    if (!same && KIND(list[i]) == CASTLE) { // accept both ways of writing castling
      chess960 = !chess960; move_text(list[i], s); chess960 = !chess960;
      same = len == 4 && !strncmp(s, text, 4) && !(b->at[(text[2] - 'a') + 8 * (text[3] - '1')] == NONE && chess960 && abs(text[2] - text[0]) < 2);
    }
    if (same && board_make(b, &n, list[i], &c)) return list[i];
  }
  return 0;
}
