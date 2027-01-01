// The board: bitboards, move making and move generation.
#ifndef BOARD_H
#define BOARD_H
#include <stdint.h>

typedef uint64_t U64;
typedef uint16_t Move; // from, to (6 bits each), then a 4-bit kind

enum { PAWN, KNIGHT, BISHOP, ROOK, QUEEN, KING, NONE };
enum { WHITE, BLACK };
enum { QUIET, LEAP, CASTLE, ENPASSANT, CAPTURE, PROMO = 8 }; // PROMO + 0..3 for n b r q, + CAPTURE if it takes

#define BIT(s) (1ULL << (s))
#define FROM(m) ((m) & 63)
#define TO(m) ((m) >> 6 & 63)
#define KIND(m) ((m) >> 12)
#define MOVE(f, t, k) ((Move)((f) | (t) << 6 | (k) << 12))
#define IS_PROMO(m) (KIND(m) >= PROMO)
#define PROMO_TO(m) (KNIGHT + (KIND(m) & 3))
#define IS_CAPTURE(m) (KIND(m) == ENPASSANT || (KIND(m) & CAPTURE))
#define IS_NOISY(m) (IS_CAPTURE(m) || KIND(m) == PROMO + 3)
#define LSB(b) __builtin_ctzll(b)
#define COUNT(b) __builtin_popcountll(b)
#define RANK(s) ((s) >> 3)
#define FILE(s) ((s) & 7)
#define MAX_MOVES 256

typedef struct {
  U64 type[6], side[2];
  U64 key, pawn_key;
  U64 rooks;         // rooks that may still castle
  uint8_t at[64];    // piece type, or NONE
  uint8_t turn, ep;  // ep is 64 when there is none
  uint8_t half;      // moves since the last capture or pawn move
  uint16_t full;
} Board;

// What a move changed, so the net only has to redo that part
typedef struct { uint8_t n, sq[4], piece[4], side[4], add[4]; } Change;

extern int chess960;

void board_init(void);
int board_parse(Board *b, const char *fen);
int board_moves(const Board *b, Move *list, int noisy_only);
int board_make(const Board *b, Board *next, Move m, Change *c); // 0 if it leaves the king in check
void board_pass(const Board *b, Board *next);
U64 board_attackers(const Board *b, int sq, U64 occ);
int board_see(const Board *b, Move m, int threshold);
void move_text(Move m, char *out);
Move move_parse(const Board *b, const char *text);
U64 piece_attacks(int type, int sq, U64 occ);

static inline U64 occupied(const Board *b) { return b->side[0] | b->side[1]; }
static inline int king_of(const Board *b, int side) { return LSB(b->type[KING] & b->side[side]); }
static inline int in_check(const Board *b) {
  return (board_attackers(b, king_of(b, b->turn), occupied(b)) & b->side[!b->turn]) != 0;
}
static inline uint32_t random32(U64 *s) { // xorshift*
  *s ^= *s >> 12; *s ^= *s << 25; *s ^= *s >> 27;
  return (uint32_t)((*s * 2685821657736338717ULL) >> 32);
}
static inline U64 random64(U64 *s) { U64 a = random32(s); return a << 32 | random32(s); }
#endif
