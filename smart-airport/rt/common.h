/* AI Smart Airport - définitions communes (INSAT, Projet STR 2026) */
#ifndef COMMON_H
#define COMMON_H
#define _GNU_SOURCE
#include <pthread.h>
#include <semaphore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdint.h>

#define NGATES 6
#define NBUSES 5
#define QMAX   256

/* ---------- temps ---------- */
static inline int64_t now_us(void) {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}
static inline void ts_add_ms(struct timespec *t, long ms) {
    t->tv_nsec += ms * 1000000L;
    while (t->tv_nsec >= 1000000000L) { t->tv_nsec -= 1000000000L; t->tv_sec++; }
}
static inline void busy_us(int us) { int64_t e = now_us() + us; while (now_us() < e) ; }

/* ---------- événements ---------- */
typedef enum { EV_DELAY, EV_GATE_DOWN, EV_QUEUE, EV_RISK, EV_DECISION } ev_type_t;
typedef struct {
    int      id;
    ev_type_t type;
    char     origin[16];
    char     flight[8];
    int64_t  t_created;     /* horodatage de l'événement initial (us) */
    int      delay_min, n_conn, buffer_min, distance_m, gate_changed, bus;
    double   sec_wait, risk;
    char     gate[8];
    int64_t  t_ready;       /* activation de la tâche suivante (us) */
} event_t;

/* ---------- moniteur : file d'événements (mutex + condition) ---------- */
typedef struct {
    event_t buf[QMAX]; int n;
    int by_priority;               /* 1 = trier par risque IA (ordonnancement intelligent) */
    pthread_mutex_t m; pthread_cond_t c;
} evqueue_t;

void q_init(evqueue_t *q, int by_priority);
void q_push(evqueue_t *q, const event_t *e);
int  q_pop(evqueue_t *q, event_t *out, int64_t timeout_us); /* 0 = timeout */

/* ---------- ressources partagées ---------- */
typedef struct { char name[8]; int free; char flight[8]; } gate_t;
extern gate_t gates[NGATES];
extern pthread_mutex_t gate_mtx;   /* section critique : état des portes */
extern sem_t gates_avail;          /* sémaphore compteur : nb de portes libres */
extern sem_t buses;                /* sémaphore compteur : 5 bus */
extern int race_window_us;

void gates_init(void);
int  gate_reserve(const char *flight, int sync, char *out);  /* renvoie index ou -1 */
void gate_disable(const char *name);

/* ---------- IA embarquée (nœud Edge) ---------- */
int    lr_load(const char *path);
double lr_predict(const event_t *e, int hour);

/* ---------- statistiques temps réel ---------- */
typedef struct {
    const char *name; int period_ms, deadline_ms;
    long jobs, misses; double c_sum, c_max, r_sum, r_max;
    pthread_mutex_t m;
} tstat_t;
void stat_add(tstat_t *s, double c_ms, double r_ms);

#endif
