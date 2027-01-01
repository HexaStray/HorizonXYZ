// HorizonXYZ speaks UCI, so any chess program can use it.
#include "search.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VERSION "1.0"

static Board now;
static U64 past[1200];
static int past_n, elo = 1500, limited = 0; // 1500 is also what "uci" calls the default

#ifdef __wasm__ // in a browser the page hands over one line at a time
__attribute__((import_module("page"), import_name("say"))) void page_say(const char *s, int n);
static void print_line(const char *s) { page_say(s, (int)strlen(s)); }
#else
static void print_line(const char *s) { puts(s); fflush(stdout); }
#endif
void (*say)(const char *) = print_line;

static const char *after(const char *s, const char *word) { // what follows a word, or 0
  size_t n = strlen(word);
  for (const char *p = s; (p = strstr(p, word)); p += n)
    if ((p == s || p[-1] == ' ') && (p[n] == ' ' || !p[n])) { p += n; while (*p == ' ') p++; return p; }
  return 0;
}
static long number(const char *s, const char *word, long other) { const char *p = after(s, word); return p ? strtol(p, 0, 10) : other; }

static void position(const char *s) {
  Board b;
  const char *fen = after(s, "fen"), *moves = after(s, "moves");
  if (!board_parse(&b, fen ? fen : "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1")) { say("info string that position is not legal"); return; }
  past_n = 0;
  while (moves && *moves) {
    Board n; Change c;
    Move m = move_parse(&b, moves);
    if (!m) { say("info string that move is not legal"); break; }
    if (past_n == 1200) { memmove(past, past + 200, 1000 * sizeof(U64)); past_n = 1000; }
    past[past_n++] = b.key;
    board_make(&b, &n, m, &c);
    b = n;
    while (*moves && *moves != ' ') moves++;
    while (*moves == ' ') moves++;
  }
  now = b;
}

static Limits limits;
static void think(void) {
  int score;
  char m[6], out[32];
  Move best = search_go(&now, past, past_n, &limits, &score);
  if (best) move_text(best, m); else strcpy(m, "0000");
  snprintf(out, sizeof out, "bestmove %s", m);
  say(out);
}
static void read_go(const char *s) {
  limits = (Limits){ .depth = (int)number(s, "depth", 0), .nodes = (U64)number(s, "nodes", 0), .movetime = (int)number(s, "movetime", 0),
    .time = { (int)number(s, "wtime", 0), (int)number(s, "btime", 0) }, .inc = { (int)number(s, "winc", 0), (int)number(s, "binc", 0) },
    .to_go = (int)number(s, "movestogo", 0), .infinite = after(s, "infinite") != 0, .elo = limited ? elo : 0 };
}

static void option(const char *s) {
  const char *v = after(s, "value");
  if (after(s, "Clear") ) { search_clear(); return; }
  if (!v) return;
  int on = !strncmp(v, "true", 4), n = atoi(v);
  if (after(s, "Hash")) search_hash(n < 1 ? 1 : n > 4096 ? 4096 : n);
  else if (after(s, "UCI_Chess960")) chess960 = on;
  else if (after(s, "UCI_LimitStrength")) limited = on;
  else if (after(s, "UCI_Elo")) elo = n;
  else if (after(s, "EvalFile") && !net_read(v)) say("info string could not read that net");
}

static void hello(void) {
  char out[120];
  say("id name HorizonXYZ " VERSION);
  say("id author HexaStray");
  say("option name Hash type spin default 32 min 1 max 4096");
  say("option name Clear Hash type button");
  say("option name UCI_Chess960 type check default false");
  say("option name UCI_LimitStrength type check default false");
  snprintf(out, sizeof out, "option name UCI_Elo type spin default 1500 min 500 max %d", TOP_ELO);
  say(out);
  say("option name EvalFile type string default built-in");
  say("uciok");
}

static int starts(const char *s, const char *w) { size_t n = strlen(w); return !strncmp(s, w, n) && (s[n] == ' ' || !s[n]); }
// Returns 1 for "go", which the caller runs, and -1 for "quit"
static int command(const char *s) {
  if (starts(s, "uci")) hello();
  else if (starts(s, "isready")) say("readyok");
  else if (starts(s, "ucinewgame")) search_clear();
  else if (starts(s, "position")) position(s);
  else if (starts(s, "setoption")) option(s);
  else if (starts(s, "go")) { read_go(s); return 1; }
  else if (starts(s, "quit")) return -1;
  return 0;
}
static void setup(int mb) {
  board_init(); net_init(); search_init(); search_hash(mb);
  position("");
}

#ifdef __wasm__
static char buffer[16384];
__attribute__((export_name("buffer"))) char *wasm_buffer(void) { return buffer; }
__attribute__((export_name("start"))) void wasm_start(void) { setup(16); }
__attribute__((export_name("command"))) void wasm_command(void) { if (command(buffer) == 1) think(); }
#else

static void bench(void) {
  static const char *fens[] = { "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
    "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", "r1bq1rk1/pp2ppbp/2np1np1/8/3NP3/2N1BP2/PPPQ2PP/R3KB1R w KQ - 3 9", "2r3k1/1q1nbppp/r3p3/3pP3/pPpP4/P1Q2N2/2RN1PPP/2R4K b - b3 0 23",
    "6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1", "8/8/1p1r1k2/p1pPN1p1/P3KnP1/1P6/8/3R4 b - - 0 1" };
  U64 total = 0;
  int64_t t = now_ms();
  for (int i = 0; i < 7; i++) { int s; char p[200]; snprintf(p, sizeof p, "position fen %s", fens[i]); position(p); search_clear(); Limits l = { .depth = 13, .quiet = 1 }; search_go(&now, past, 0, &l, &s); total += search_nodes; }
  t = now_ms() - t + 1;
  printf("%llu nodes, %llu a second\n", (unsigned long long)total, (unsigned long long)(total * 1000 / (U64)t));
}

#ifdef SELFPLAY
#include "selfplay.h"
#endif

// The search runs on its own thread so "stop" and "isready" are answered straight away
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static HANDLE worker;
static DWORD WINAPI run(LPVOID x) { (void)x; think(); return 0; }
static void begin(void) { worker = CreateThread(0, 64 << 20, run, 0, STACK_SIZE_PARAM_IS_A_RESERVATION, 0); }
static void wait_done(void) { if (worker) { WaitForSingleObject(worker, INFINITE); CloseHandle(worker); worker = 0; } }
#else
#include <pthread.h>
static pthread_t worker;
static int running;
static void *run(void *x) { (void)x; think(); return 0; }
static void begin(void) { pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 64 << 20); running = !pthread_create(&worker, &a, run, 0); }
static void wait_done(void) { if (running) { pthread_join(worker, 0); running = 0; } }
#endif

int main(int argc, char **argv) {
  static char s[16384];
  setup(32);
  if (argc > 1 && !strcmp(argv[1], "bench")) { bench(); return 0; }
#ifdef SELFPLAY
  if (argc > 1 && !strcmp(argv[1], "selfplay")) return selfplay(argc, argv);
#endif
  while (fgets(s, sizeof s, stdin)) {
    s[strcspn(s, "\r\n")] = 0;
    if (!strcmp(s, "stop")) { search_stop = 1; wait_done(); continue; }
    if (!strcmp(s, "quit")) break;
    if (strcmp(s, "isready")) wait_done();
    if (command(s) == 1) { search_stop = 0; begin(); }
  }
  search_stop = limits.infinite || search_stop;
  if (!strcmp(s, "quit")) search_stop = 1;
  wait_done();
  return 0;
}
#endif
