// Plays games against itself and writes down positions to train the net on.
// horizonxyz selfplay <seed> <seconds> <nodes a move> <output> [net]
typedef struct { U64 occupied; uint8_t pieces[16]; int16_t score; uint8_t result, turn, kings[2], spare[2]; } Sample; // 32 bytes, score and result for White

static Sample pack(const Board *b, int score) {
  Sample s = { .occupied = occupied(b), .score = (int16_t)(b->turn ? -score : score), .turn = b->turn, .kings = { king_of(b, 0), king_of(b, 1) } };
  int i = 0;
  for (U64 o = s.occupied; o && i < 32; o &= o - 1, i++) { int q = LSB(o); s.pieces[i / 2] |= (b->at[q] | (b->side[1] >> q & 1) << 3) << (i % 2 * 4); }
  return s;
}
static int selfplay(int argc, char **argv) {
  if (argc < 6) return 1;
  U64 seed = strtoull(argv[2], 0, 10) * 0x9E3779B97F4A7C15ULL + 77;
  int64_t end = now_ms() + atoll(argv[3]) * 1000;
  U64 nodes = strtoull(argv[4], 0, 10), written = 0, games = 0;
  FILE *f = fopen(argv[5], "ab");
  if (argc > 6 && !net_read(argv[6])) return 2;
  search_hash(8);
  static Sample kept[600];
  while (now_ms() < end) {
    Board b, n; Change c; Move list[MAX_MOVES];
    board_parse(&b, "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    past_n = 0;
    int k = 0, result = -1, sure = 0, flat = 0, opening = 7 + random32(&seed) % 3;
    for (int i = 0; i < opening; i++) { // a random opening, so games differ
      int legal = 0, m = board_moves(&b, list, 0);
      for (int j = 0; j < m; j++) if (board_make(&b, &n, list[j], &c)) list[legal++] = list[j];
      if (!legal) { legal = -1; opening = -1; break; }
      past[past_n++] = b.key;
      board_make(&b, &n, list[random32(&seed) % legal], &c); b = n;
    }
    if (opening < 0) continue;
    search_clear();
    for (int ply = 0; result < 0; ply++) {
      int score; U64 key = b.key; int seen = 0;
      for (int i = past_n - 2; i >= 0 && i >= past_n - b.half; i -= 2) seen += past[i] == key;
      if (b.half >= 100 || seen >= 2 || past_n > 500 || (COUNT(occupied(&b)) <= 3 && !(b.type[PAWN] | b.type[ROOK] | b.type[QUEEN]))) { result = 1; break; }
      Limits l = { .soft_nodes = nodes, .nodes = nodes * 8, .quiet = 1 };
      Move m = search_go(&b, past, past_n, &l, &score);
      int white = b.turn ? -score : score;
      if (!m) { result = score ? (b.turn ? 2 : 0) : 1; break; }
      if (!ply && abs(score) > 400) { k = 0; result = 3; break; }
      if (abs(score) > 2000) { if (++sure >= 4) result = white > 0 ? 2 : 0; } else sure = 0;
      if (past_n > 80 && abs(score) < 8) { if (++flat >= 10) result = 1; } else flat = 0;
      if (!in_check(&b) && !IS_NOISY(m) && abs(score) < 2500 && k < 600) kept[k++] = pack(&b, score);
      past[past_n++] = b.key;
      board_make(&b, &n, m, &c); b = n;
    }
    if (result > 2) continue;
    for (int i = 0; i < k; i++) kept[i].result = result;
    fwrite(kept, sizeof(Sample), k, f);
    written += k; games++;
  }
  fclose(f);
  printf("%llu positions from %llu games\n", (unsigned long long)written, (unsigned long long)games);
  return 0;
}
