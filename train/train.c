// Trains the net on self-play positions.
// train <out.net> <epochs> <first rate> <share of result, 0-1> <data...>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define INPUTS 768
#define HIDDEN 128
#define QA 255
#define QB 64
#define SCALE 400
#define THREADS 2
#define BATCH 8192

typedef struct { uint64_t occupied; uint8_t pieces[16]; int16_t score; uint8_t result, turn, kings[2], spare[2]; } Sample;
typedef struct { float in[INPUTS][HIDDEN], in_bias[HIDDEN], out[2][HIDDEN], out_bias; } Net;
typedef struct { int16_t in[INPUTS][HIDDEN], in_bias[HIDDEN], out[2][HIDDEN], out_bias; } Small;
#define WEIGHTS (sizeof(Net) / sizeof(float))

static Net net, grad[THREADS], m1, m2;
static uint8_t used[THREADS][INPUTS];
static Sample *data;
static size_t total, *order;
static double loss[THREADS];
static float share;
static size_t at, upto;

static int inputs(const Sample *s, int view, int *out) {
  int n = 0, k = s->kings[view], i = 0, flip = ((k & 7) > 3 ? 7 : 0) ^ (view ? 56 : 0);
  for (uint64_t o = s->occupied; o; o &= o - 1, i++) {
    int q = __builtin_ctzll(o), p = s->pieces[i / 2] >> (i % 2 * 4) & 15;
    out[n++] = (((p >> 3) != view) * 6 + (p & 7)) * 64 + (q ^ flip);
  }
  return n;
}
static void *work(void *x) {
  int t = (int)(intptr_t)x;
  Net *g = &grad[t];
  float a[2][HIDDEN];
  for (size_t i = at + t; i < upto; i += THREADS) {
    const Sample *s = &data[order[i]];
    int idx[2][32], n = 0;
    float y = net.out_bias;
    for (int v = 0; v < 2; v++) {
      int view = v ? !s->turn : s->turn;
      n = inputs(s, view, idx[v]);
      memcpy(a[v], net.in_bias, sizeof a[v]);
      for (int j = 0; j < n; j++) { const float *w = net.in[idx[v][j]]; for (int h = 0; h < HIDDEN; h++) a[v][h] += w[h]; }
      float sum = 0;
      for (int h = 0; h < HIDDEN; h++) { float c = a[v][h] < 0 ? 0 : a[v][h] > 1 ? 1 : a[v][h]; sum += c * c * net.out[v][h]; }
      y += sum;
    }
    float p = 1 / (1 + expf(-y)), score = s->turn ? -s->score : s->score, won = s->turn ? 2 - s->result : s->result;
    float want = share * won / 2 + (1 - share) / (1 + expf(-score / SCALE)), d = p - want;
    loss[t] += d * d;
    d *= 2 * p * (1 - p);
    g->out_bias += d;
    for (int v = 0; v < 2; v++) {
      float back[HIDDEN];
      for (int h = 0; h < HIDDEN; h++) {
        float c = a[v][h], in = c > 0 && c < 1;
        float k = c < 0 ? 0 : c > 1 ? 1 : c;
        g->out[v][h] += d * k * k;
        back[h] = d * net.out[v][h] * 2 * c * in;
        g->in_bias[h] += back[h];
      }
      for (int j = 0; j < n; j++) { used[t][idx[v][j]] = 1; float *w = g->in[idx[v][j]]; for (int h = 0; h < HIDDEN; h++) w[h] += back[h]; }
    }
  }
  return 0;
}
static void adam(float *w, float *a, float *b, float *g0, float *g1, size_t n, float rate, float scale, float limit) {
  for (size_t i = 0; i < n; i++) {
    float g = (g0[i] + g1[i]) * scale;
    a[i] = 0.9f * a[i] + 0.1f * g; b[i] = 0.999f * b[i] + 0.001f * g * g;
    float x = w[i] - rate * a[i] / (sqrtf(b[i]) + 1e-8f);
    w[i] = x < -limit ? -limit : x > limit ? limit : x;
  }
  memset(g0, 0, n * sizeof(float)); memset(g1, 0, n * sizeof(float));
}
static void save(const char *path) {
  static Small s;
  for (int i = 0; i < INPUTS; i++) for (int h = 0; h < HIDDEN; h++) s.in[i][h] = (int16_t)lrintf(net.in[i][h] * QA);
  for (int h = 0; h < HIDDEN; h++) { s.in_bias[h] = (int16_t)lrintf(net.in_bias[h] * QA); for (int v = 0; v < 2; v++) s.out[v][h] = (int16_t)lrintf(net.out[v][h] * QB); }
  s.out_bias = (int16_t)lrintf(net.out_bias * QA * QB > 32767 ? 32767 : net.out_bias * QA * QB < -32768 ? -32768 : net.out_bias * QA * QB);
  FILE *f = fopen(path, "wb"); fwrite(&s, sizeof s, 1, f); fclose(f);
}
int main(int argc, char **argv) {
  int epochs = atoi(argv[2]);
  float first = atof(argv[3]);
  share = atof(argv[4]);
  for (int i = 5; i < argc; i++) {
    FILE *f = fopen(argv[i], "rb"); fseek(f, 0, SEEK_END); size_t n = ftell(f) / sizeof(Sample); rewind(f);
    data = realloc(data, (total + n) * sizeof(Sample)); total += fread(data + total, sizeof(Sample), n, f); fclose(f);
  }
  size_t test = total / 50 < 50000 ? total / 50 : 50000, train = total - test; // the last games are kept back to check on
  order = malloc(total * sizeof *order);
  for (size_t i = 0; i < total; i++) order[i] = i;
  uint64_t r = 88172645463325252ULL;
#define RAND (r ^= r << 13, r ^= r >> 7, r ^= r << 17, r)
  for (int i = 0; i < INPUTS; i++) for (int h = 0; h < HIDDEN; h++) net.in[i][h] = ((RAND % 20001) / 10000.0f - 1) * 0.08f;
  for (int h = 0; h < HIDDEN; h++) { net.in_bias[h] = 0.1f; for (int v = 0; v < 2; v++) net.out[v][h] = ((RAND % 20001) / 10000.0f - 1) * 0.15f; }
  printf("%zu positions\n", total); fflush(stdout);
  pthread_t th[THREADS];
  size_t steps = epochs * (train / BATCH), done = 0;
  for (int e = 1; e <= epochs; e++) {
    for (size_t i = train - 1; i > 0; i--) { size_t j = RAND % (i + 1), t = order[i]; order[i] = order[j]; order[j] = t; }
    loss[0] = loss[1] = 0;
    for (size_t b = 0; b + BATCH <= train; b += BATCH, done++) {
      at = b; upto = b + BATCH;
      for (int t = 0; t < THREADS; t++) pthread_create(&th[t], 0, work, (void *)(intptr_t)t);
      for (int t = 0; t < THREADS; t++) pthread_join(th[t], 0);
      float rate = first * (0.5f * (1 + cosf(3.14159f * done / steps)) * 0.99f + 0.01f), sc = 1.0f / BATCH;
      for (int i = 0; i < INPUTS; i++) if (used[0][i] | used[1][i]) { adam(net.in[i], m1.in[i], m2.in[i], grad[0].in[i], grad[1].in[i], HIDDEN, rate, sc, 1.98f); used[0][i] = used[1][i] = 0; }
      adam(net.in_bias, m1.in_bias, m2.in_bias, grad[0].in_bias, grad[1].in_bias, HIDDEN, rate, sc, 1.98f);
      adam(net.out[0], m1.out[0], m2.out[0], grad[0].out[0], grad[1].out[0], 2 * HIDDEN, rate, sc, 1.98f);
      adam(&net.out_bias, &m1.out_bias, &m2.out_bias, &grad[0].out_bias, &grad[1].out_bias, 1, rate, sc, 1.98f);
    }
    double was = (loss[0] + loss[1]) / (train / BATCH * BATCH);
    loss[0] = loss[1] = 0; at = train; upto = total;
    for (int t = 0; t < THREADS; t++) pthread_create(&th[t], 0, work, (void *)(intptr_t)t);
    for (int t = 0; t < THREADS; t++) pthread_join(th[t], 0);
    memset(grad, 0, sizeof grad); memset(used, 0, sizeof used);
    printf("epoch %d  training %.5f  held back %.5f\n", e, was, (loss[0] + loss[1]) / test); fflush(stdout);
    save(argv[1]);
  }
}
