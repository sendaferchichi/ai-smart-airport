#include "common.h"
#include <math.h>
#include <unistd.h>
#include <ctype.h>

/* ================= moniteur file d'événements ================= */
void q_init(evqueue_t *q, int by_priority) {
    q->n = 0; q->by_priority = by_priority;
    pthread_mutex_init(&q->m, NULL); pthread_cond_init(&q->c, NULL);
}
void q_push(evqueue_t *q, const event_t *e) {
    pthread_mutex_lock(&q->m);
    if (q->n < QMAX) {
        int i = q->n++;
        if (q->by_priority)   /* insertion triée : risque décroissant */
            while (i > 0 && q->buf[i-1].risk < e->risk) { q->buf[i] = q->buf[i-1]; i--; }
        q->buf[i] = *e;
    }
    pthread_cond_signal(&q->c);
    pthread_mutex_unlock(&q->m);
}
int q_pop(evqueue_t *q, event_t *out, int64_t timeout_us) {
    struct timespec dl; clock_gettime(CLOCK_REALTIME, &dl);
    dl.tv_sec += timeout_us / 1000000; dl.tv_nsec += (timeout_us % 1000000) * 1000;
    if (dl.tv_nsec >= 1000000000L) { dl.tv_nsec -= 1000000000L; dl.tv_sec++; }
    pthread_mutex_lock(&q->m);
    while (q->n == 0)
        if (pthread_cond_timedwait(&q->c, &q->m, &dl) != 0) { pthread_mutex_unlock(&q->m); return 0; }
    *out = q->buf[0];
    memmove(&q->buf[0], &q->buf[1], (size_t)(q->n - 1) * sizeof(event_t));
    q->n--;
    pthread_mutex_unlock(&q->m);
    return 1;
}

/* ================= portes d'embarquement ================= */
gate_t gates[NGATES];
pthread_mutex_t gate_mtx = PTHREAD_MUTEX_INITIALIZER;
sem_t gates_avail, buses;
int race_window_us = 50;

void gates_init(void) {
    const char *names[NGATES] = {"G10", "G12", "G15", "G18", "G20", "G22"};
    for (int i = 0; i < NGATES; i++) { strcpy(gates[i].name, names[i]); gates[i].free = 1; gates[i].flight[0] = 0; }
    /* G10, G20, G22 occupées au départ : seules G12, G15, G18 libres (scénario) */
    gates[0].free = gates[4].free = gates[5].free = 0;
    strcpy(gates[0].flight, "TU300"); strcpy(gates[4].flight, "AF1084"); strcpy(gates[5].flight, "LH331");
    sem_init(&gates_avail, 0, 3);
    sem_init(&buses, 0, NBUSES);
}

/* Réservation d'une porte.
 * sync = 0 : AUCUNE protection -> condition de course possible (démonstration)
 * sync = 1 : sem_trywait(compteur) + mutex (section critique) -> cohérent      */
int gate_reserve(const char *flight, int sync, char *out) {
    int idx = -1;
    if (!sync) {
        for (int i = 0; i < NGATES; i++) if (gates[i].free) { idx = i; break; }
        if (idx < 0) return -1;
        if (race_window_us) usleep(race_window_us); /* fenêtre lecture -> écriture */
        gates[idx].free = 0; strcpy(gates[idx].flight, flight);
    } else {
        if (sem_trywait(&gates_avail) != 0) return -1;    /* aucune porte libre */
        pthread_mutex_lock(&gate_mtx);
        for (int i = 0; i < NGATES; i++) if (gates[i].free) { idx = i; break; }
        if (idx >= 0) {
            usleep(50);                      /* même fenêtre, mais protégée */
            gates[idx].free = 0; strcpy(gates[idx].flight, flight);
        }
        pthread_mutex_unlock(&gate_mtx);
    }
    if (idx >= 0 && out) strcpy(out, gates[idx].name);
    return idx;
}
void gate_disable(const char *name) {
    pthread_mutex_lock(&gate_mtx);
    for (int i = 0; i < NGATES; i++)
        if (!strcmp(gates[i].name, name) && gates[i].free) {
            gates[i].free = 0; strcpy(gates[i].flight, "HS"); sem_trywait(&gates_avail);
        }
    pthread_mutex_unlock(&gate_mtx);
}

/* ================= régression logistique embarquée ================= */
static double MU[8], SD[8], W[8], B;
static int read_array(const char *s, const char *key, double *dst, int n) {
    const char *p = strstr(s, key); if (!p) return -1;
    p = strchr(p, '['); if (!p) return -1; p++;
    for (int i = 0; i < n; i++) { dst[i] = strtod(p, (char **)&p); while (*p && *p != ',' && *p != ']') p++; if (*p == ',') p++; }
    return 0;
}
int lr_load(const char *path) {
    FILE *f = fopen(path, "r"); if (!f) return -1;
    static char s[8192]; size_t n = fread(s, 1, sizeof s - 1, f); s[n] = 0; fclose(f);
    if (read_array(s, "\"mean\"", MU, 8) || read_array(s, "\"scale\"", SD, 8) || read_array(s, "\"coef\"", W, 8)) return -1;
    const char *p = strstr(s, "\"intercept\""); p = strchr(p, ':') + 1; B = strtod(p, NULL);
    return 0;
}
double lr_predict(const event_t *e, int hour) {
    double x[8] = { e->delay_min, e->n_conn, e->buffer_min, e->distance_m, e->sec_wait, e->gate_changed, e->bus, hour };
    double z = B;
    for (int i = 0; i < 8; i++) z += W[i] * (x[i] - MU[i]) / SD[i];
    return 1.0 / (1.0 + exp(-z));
}

/* ================= statistiques ================= */
void stat_add(tstat_t *s, double c, double r) {
    pthread_mutex_lock(&s->m);
    s->jobs++; s->c_sum += c; s->r_sum += r;
    if (c > s->c_max) s->c_max = c;
    if (r > s->r_max) s->r_max = r;
    if (r > s->deadline_ms) s->misses++;
    pthread_mutex_unlock(&s->m);
}
