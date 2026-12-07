/* Milestone 4 : démonstration expérimentale des accès concurrents.
 *  Exp. 1 : TU701 et TU702 demandent une porte en même temps (2 threads).
 *  Exp. 2 : 8 vols demandent une porte alors que 3 seulement sont libres.
 *  Exp. 3 : sémaphore compteur de 5 bus pour 12 groupes de passagers.      */
#include "common.h"
#include <unistd.h>

static pthread_barrier_t bar;
static int sync_mode;
typedef struct { char flight[8]; int got; } req_t;

static void reset_gates(void) {
    gates_init();
}
static void *requester(void *a) {
    req_t *r = a;
    pthread_barrier_wait(&bar);                 /* départ simultané */
    r->got = gate_reserve(r->flight, sync_mode, NULL);
    return NULL;
}
static void run_exp(int nthreads, int trials, int sync, int *conflicts, int *over) {
    *conflicts = *over = 0; sync_mode = sync;
    for (int t = 0; t < trials; t++) {
        reset_gates();
        pthread_t th[16]; req_t rq[16];
        pthread_barrier_init(&bar, NULL, nthreads);
        for (int i = 0; i < nthreads; i++) { snprintf(rq[i].flight, 8, "TU7%02d", i + 1); pthread_create(&th[i], NULL, requester, &rq[i]); }
        for (int i = 0; i < nthreads; i++) pthread_join(th[i], NULL);
        pthread_barrier_destroy(&bar);
        int conflict = 0, success = 0;
        for (int i = 0; i < nthreads; i++) {
            if (rq[i].got >= 0) success++;
            for (int j = i + 1; j < nthreads; j++) if (rq[i].got >= 0 && rq[i].got == rq[j].got) conflict = 1;
        }
        if (conflict) (*conflicts)++;
        if (success > 3) (*over)++;          /* plus de vols servis que de portes libres */
        if (t == 0) {
            printf("    essai #1 :");
            for (int i = 0; i < nthreads; i++) printf(" %s->%s", rq[i].flight, rq[i].got >= 0 ? gates[rq[i].got].name : "aucune");
            printf("\n");
        }
    }
}

/* ---- bus ---- */
static int in_use = 0, max_in_use = 0, use_sem;
static pthread_mutex_t cnt = PTHREAD_MUTEX_INITIALIZER;
static void *group(void *a) {
    (void)a;
    if (use_sem) sem_wait(&buses);
    pthread_mutex_lock(&cnt); in_use++; if (in_use > max_in_use) max_in_use = in_use; pthread_mutex_unlock(&cnt);
    usleep(20000);                          /* trajet bus simulé : 20 ms */
    pthread_mutex_lock(&cnt); in_use--; pthread_mutex_unlock(&cnt);
    if (use_sem) sem_post(&buses);
    return NULL;
}
static void run_bus(int sem) {
    use_sem = sem; in_use = max_in_use = 0; sem_init(&buses, 0, NBUSES);
    pthread_t th[12]; int64_t t0 = now_us();
    for (int i = 0; i < 12; i++) pthread_create(&th[i], NULL, group, NULL);
    for (int i = 0; i < 12; i++) pthread_join(th[i], NULL);
    printf("  %-22s bus utilisés simultanément (max) = %2d / %d   durée = %.1f ms\n",
           sem ? "AVEC sémaphore(5):" : "SANS sémaphore:", max_in_use, NBUSES, (now_us() - t0) / 1000.0);
}

int main(int argc, char **argv) {
    int trials = argc > 1 ? atoi(argv[1]) : 1000, c, o;
    if (argc > 2) race_window_us = atoi(argv[2]);
    printf("(fenêtre lecture->écriture = %d us)\n", race_window_us);
    printf("=== Exp.1 : 2 vols, portes libres G12/G15/G18, %d essais ===\n", trials);
    printf("  SANS synchronisation\n"); run_exp(2, trials, 0, &c, &o);
    printf("    -> double allocation : %d / %d (%.1f %%)\n", c, trials, 100.0 * c / trials);
    printf("  AVEC sémaphore + mutex\n"); run_exp(2, trials, 1, &c, &o);
    printf("    -> double allocation : %d / %d (%.1f %%)\n", c, trials, 100.0 * c / trials);

    printf("=== Exp.2 : 8 vols, 3 portes libres, %d essais ===\n", trials);
    printf("  SANS synchronisation\n"); run_exp(8, trials, 0, &c, &o);
    printf("    -> essais incohérents : %d / %d (%.1f %%), sur-allocation : %d\n", c, trials, 100.0 * c / trials, o);
    printf("  AVEC sémaphore + mutex\n"); run_exp(8, trials, 1, &c, &o);
    printf("    -> essais incohérents : %d / %d (%.1f %%), sur-allocation : %d\n", c, trials, 100.0 * c / trials, o);

    printf("=== Exp.3 : 12 groupes de passagers, 5 bus ===\n");
    run_bus(0); run_bus(1);
    return 0;
}
