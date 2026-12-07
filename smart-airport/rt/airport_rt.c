/* AI Smart Airport - nœud décisionnel temps réel (Milestones 3, 4, 6, 7, 8)
 *
 *  T0  acquisition   sporadique  : scénario local OU messages TCP (nœuds A/D)
 *  T1  Flight Monitor périodique  P=100 ms  D=100 ms
 *  T2  Passenger Mon. périodique  P=500 ms  D=500 ms
 *  T3  AI Predictor   sporadique  D=200 ms  (IA embarquée Edge ou nœud IA distant)
 *  T4  Decision/Res.  sporadique  D=100 ms  (porte : sémaphore+mutex, bus : sémaphore)
 *
 *  Usage : ./airport_rt [--sched fixed|ai] [--dist] [--remote-ai] [--burst N]
 *                       [--hogs N] [--duration S] [--rt] [--quiet]
 */
#include "common.h"
#include <unistd.h>
#include <sched.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <signal.h>
#include <stdarg.h>

/* ---------- configuration ---------- */
static int URGENT = 0, SCHED_AI = 0, DIST = 0, REMOTE_AI = 0, BURST = 0, HOGS = 0, USE_RT = 0, QUIET = 0;
static int DURATION_S = 4;
#define AI_BATCH 4      /* lot borné : latence IA bornée (4 x 3 ms) */
static volatile int running = 1;
static int64_t T_START;

/* ---------- files / état partagé ---------- */
static evqueue_t in_q, ai_q, dec_q;         /* moniteurs */
static int security_queue = 40;             /* longueur file sécurité (protégée par sec_m) */
static double sec_wait_est = 6.0;
static pthread_mutex_t sec_m = PTHREAD_MUTEX_INITIALIZER;
static int ev_counter = 0;
static pthread_mutex_t id_m = PTHREAD_MUTEX_INITIALIZER;

static tstat_t S1 = {"T1 FlightMonitor", 100, 100}, S2 = {"T2 PassengerMon", 500, 500},
               S3 = {"T3 AIPredictor", 0, 200},    S4 = {"T4 Decision", 0, 100};
static double e2e_sum = 0, e2e_max = 0; static long e2e_n = 0;
static pthread_mutex_t e2e_m = PTHREAD_MUTEX_INITIALIZER;
static FILE *timeline;
static pthread_mutex_t log_m = PTHREAD_MUTEX_INITIALIZER;

static double rel_ms(void) { return (now_us() - T_START) / 1000.0; }
/* horloge du scénario : t=1000 ms <=> 10h05 ; 1 minute simulée = 100 ms réelles */
static void logt(const char *fmt, ...) {
    va_list ap; char buf[256];
    va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    double t = rel_ms(); int simmin = 5 + (int)((t - 1000) / 100);
    pthread_mutex_lock(&log_m);
    if (timeline) fprintf(timeline, "%9.2f ms [10h%02d] %s\n", t, simmin < 0 ? 0 : simmin, buf);
    if (!QUIET)   printf("%9.2f ms [10h%02d] %s\n", t, simmin < 0 ? 0 : simmin, buf);
    pthread_mutex_unlock(&log_m);
}
static int next_id(void) { pthread_mutex_lock(&id_m); int i = ++ev_counter; pthread_mutex_unlock(&id_m); return i; }

/* ---------- réseau ---------- */
#define MAXCLI 8
static int clients[MAXCLI], ncli = 0;
static pthread_mutex_t cli_m = PTHREAD_MUTEX_INITIALIZER;
static int ai_sock = -1;
static pthread_mutex_t ai_m = PTHREAD_MUTEX_INITIALIZER;

static int64_t wall_us(void) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000; }
static void broadcast(const char *line) {
    pthread_mutex_lock(&cli_m);
    for (int i = 0; i < ncli; i++) if (send(clients[i], line, strlen(line), MSG_NOSIGNAL) < 0) {}
    pthread_mutex_unlock(&cli_m);
}
static int read_line(int fd, char *buf, int max) {
    int n = 0; char c;
    while (n < max - 1) { int r = recv(fd, &c, 1, 0); if (r <= 0) return -1; if (c == '\n') break; buf[n++] = c; }
    buf[n] = 0; return n;
}
static int kv_int(const char *s, const char *k, int def) { char key[32]; snprintf(key, 32, "%s=", k); const char *p = strstr(s, key); return p ? atoi(p + strlen(key)) : def; }
static double kv_dbl(const char *s, const char *k, double def) { char key[32]; snprintf(key, 32, "%s=", k); const char *p = strstr(s, key); return p ? atof(p + strlen(key)) : def; }
static void kv_str(const char *s, const char *k, char *out, int n) { char key[32]; snprintf(key, 32, "%s=", k); const char *p = strstr(s, key); out[0] = 0; if (!p) return; p += strlen(key); int i = 0; while (p[i] && p[i] != ',' && i < n - 1) { out[i] = p[i]; i++; } out[i] = 0; }

/* Message : ID|TYPE|ORIGINE|HORODATAGE_us|clé=valeur,...  */
static int parse_msg(const char *line, event_t *e, int64_t *wall_ts) {
    char type[16], origin[16], payload[200]; int id; long long ts;
    if (sscanf(line, "%d|%15[^|]|%15[^|]|%lld|%199[^\n]", &id, type, origin, &ts, payload) < 5) return -1;
    memset(e, 0, sizeof *e); e->id = id; strcpy(e->origin, origin); *wall_ts = ts;
    kv_str(payload, "flight", e->flight, 8);
    if (!strcmp(type, "DELAY")) {
        e->type = EV_DELAY; e->delay_min = kv_int(payload, "delay", 0); e->n_conn = kv_int(payload, "conn", 0);
        e->buffer_min = kv_int(payload, "buffer", 60); e->distance_m = kv_int(payload, "dist", 500);
        e->gate_changed = kv_int(payload, "gchg", 0); e->bus = kv_int(payload, "bus", 0);
        e->sec_wait = kv_dbl(payload, "sec", 0);
    } else if (!strcmp(type, "GATE_DOWN")) { e->type = EV_GATE_DOWN; kv_str(payload, "gate", e->gate, 8); }
    else if (!strcmp(type, "QUEUE")) { e->type = EV_QUEUE; e->n_conn = kv_int(payload, "len", 0); }
    else return -1;
    return 0;
}

/* ---------- T0 : acquisition ---------- */
typedef struct { int fd; } cli_arg_t;
static void *client_reader(void *a) {
    int fd = ((cli_arg_t *)a)->fd; free(a); char line[512];
    while (running && read_line(fd, line, sizeof line) >= 0) {
        event_t e; int64_t wts;
        if (parse_msg(line, &e, &wts) == 0) {
            e.t_created = now_us() - (wall_us() - wts);   /* horodatage d'origine (même horloge hôte) */
            if (URGENT && e.type == EV_DELAY) {           /* traitement sporadique direct : pas d'attente du tick de T1 */
                pthread_mutex_lock(&sec_m); if (e.sec_wait == 0) e.sec_wait = sec_wait_est; pthread_mutex_unlock(&sec_m);
                q_push(&ai_q, &e);
            } else if (URGENT && e.type == EV_GATE_DOWN) {  /* état des ressources : appliqué immédiatement */
                gate_disable(e.gate); logt("T0 porte %s INDISPONIBLE (traitement immédiat)", e.gate);
            } else q_push(&in_q, &e);
        }
    }
    return NULL;
}
static void *t0_net(void *a) {
    (void)a; int s = socket(AF_INET, SOCK_STREAM, 0), one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in ad = {.sin_family = AF_INET, .sin_port = htons(5001), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    if (bind(s, (void *)&ad, sizeof ad) || listen(s, 8)) { perror("bind"); exit(1); }
    while (running) {
        int c = accept(s, NULL, NULL); if (c < 0) continue;
        setsockopt(c, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
        pthread_mutex_lock(&cli_m); if (ncli < MAXCLI) clients[ncli++] = c; pthread_mutex_unlock(&cli_m);
        cli_arg_t *ca = malloc(sizeof *ca); ca->fd = c; pthread_t th; pthread_create(&th, NULL, client_reader, ca); pthread_detach(th);
    }
    return NULL;
}
static void inject(int at_ms, event_t e) {
    int64_t target = T_START + (int64_t)at_ms * 1000;
    while (now_us() < target) usleep(200);
    e.id = next_id(); e.t_created = now_us(); strcpy(e.origin, "SCENARIO"); q_push(&in_q, &e);
}
static event_t mk_delay(const char *f, int delay, int conn, int buffer, int dist, double sw, int gchg) {
    event_t e = {0}; e.type = EV_DELAY; strcpy(e.flight, f); e.delay_min = delay; e.n_conn = conn;
    e.buffer_min = buffer; e.distance_m = dist; e.sec_wait = sw; e.gate_changed = gchg; return e;
}
static void *t0_scenario(void *a) {
    (void)a;
    event_t g = {0}; g.type = EV_GATE_DOWN; strcpy(g.gate, "G12");
    event_t q = {0}; q.type = EV_QUEUE; q.n_conn = 120;
    inject(1000, g);   /* 10h05 : G12 (porte prévue de TU701) devient indisponible */
    /* t=1000ms (10h05) : trois retards quasi simultanés, ordre d'arrivée TU702, TU703, TU701 */
    inject(1000, mk_delay("TU702", 10, 20, 46, 500, 8, 0));
    inject(1000, mk_delay("TU703", 25, 28, 60, 700, 10, 0));
    inject(1000, mk_delay("TU701", 20, 35, 55, 450, 12, 1));
    for (int i = 0; i < BURST; i++) {        /* surcharge : N événements supplémentaires */
        char f[8]; snprintf(f, 8, "XX%03d", i % 1000);
        inject(1000, mk_delay(f, 5 + (i * 7) % 40, 5 + (i * 3) % 60, 60 + (i * 11) % 80, 200 + (i * 37) % 1000, 10, 0));
    }
    inject(1200, q);   /* 10h07 : file sécurité 120 personnes */
    return NULL;
}

/* ---------- utilitaire tâche périodique ---------- */
#define PERIODIC_BEGIN(P) struct timespec nx; clock_gettime(CLOCK_MONOTONIC, &nx); \
    while (running) { int64_t rel = now_us();
#define PERIODIC_END(P, S) double c = (now_us() - rel) / 1000.0; stat_add(&S, c, c); \
    ts_add_ms(&nx, P); clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &nx, NULL); }

/* ---------- T1 : surveillance des vols ---------- */
static void *t1_flights(void *a) {
    (void)a; static double table[400];
    PERIODIC_BEGIN(100)
        for (int i = 0; i < 400; i++) table[i] = table[i] * 0.9 + i * 0.1;   /* mise à jour table des vols */
        busy_us(1500);                                                   /* C ~ 2 ms */
        event_t e;
        while (q_pop(&in_q, &e, 1)) {
            if (e.type == EV_DELAY) {
                pthread_mutex_lock(&sec_m); if (e.sec_wait == 0) e.sec_wait = sec_wait_est; pthread_mutex_unlock(&sec_m);
                if (!strncmp(e.flight, "TU", 2)) logt("T1 détecte %s retard %d min (%d corresp.) [orig=%s]", e.flight, e.delay_min, e.n_conn, e.origin);
                q_push(&ai_q, &e);
            } else if (e.type == EV_GATE_DOWN) {
                gate_disable(e.gate); logt("T1 porte %s INDISPONIBLE -> état portes mis à jour (section critique)", e.gate);
            } else if (e.type == EV_QUEUE) {
                pthread_mutex_lock(&sec_m); security_queue = e.n_conn; sec_wait_est = e.n_conn / 10.0; pthread_mutex_unlock(&sec_m);
                logt("T1 file sécurité = %d personnes", e.n_conn);
            }
        }
    PERIODIC_END(100, S1)
    return NULL;
}

/* ---------- T2 : surveillance des passagers ---------- */
static void *t2_passengers(void *a) {
    (void)a; int last_alert = 0;
    PERIODIC_BEGIN(500)
        busy_us(4000);                                   /* analyse des flux : C ~ 4 ms */
        pthread_mutex_lock(&sec_m);
        sec_wait_est = security_queue / 10.0;            /* 10 pax/min traités */
        int len = security_queue; double w = sec_wait_est;
        pthread_mutex_unlock(&sec_m);
        if (len >= 100 && !last_alert) { logt("T2 SURCHARGE sécurité : %d pax, attente estimée %.0f min", len, w); last_alert = 1; }
    PERIODIC_END(500, S2)
    return NULL;
}

/* ---------- T3 : prédiction IA ---------- */
static double remote_predict(event_t *e, double *infer_ms) {
    char msg[256], resp[256];
    snprintf(msg, sizeof msg, "%d|RISK_REQ|C|%lld|flight=%s,delay=%d,conn=%d,buffer=%d,dist=%d,sec=%.1f,gchg=%d,bus=%d,hour=10\n",
             e->id, (long long)wall_us(), e->flight, e->delay_min, e->n_conn, e->buffer_min, e->distance_m, e->sec_wait, e->gate_changed, e->bus);
    pthread_mutex_lock(&ai_m);
    send(ai_sock, msg, strlen(msg), MSG_NOSIGNAL);
    int ok = read_line(ai_sock, resp, sizeof resp);
    pthread_mutex_unlock(&ai_m);
    if (ok < 0) return -1;
    *infer_ms = kv_dbl(resp, "infer_us", 0) / 1000.0;
    return kv_dbl(resp, "risk", -1);
}
static void *t3_ai(void *a) {
    /* traitement par lot : tous les événements en attente sont évalués ensemble,
       puis transmis à T4 (qui les ordonne par risque si --sched ai) */
    (void)a; event_t batch[64];
    while (running) {
        if (!q_pop(&ai_q, &batch[0], 100000)) continue;
        int n = 1; while (n < AI_BATCH && q_pop(&ai_q, &batch[n], 1)) n++;
        for (int i = 0; i < n; i++) {
            event_t *e = &batch[i]; int64_t r0 = now_us(); double inf = 0;
            busy_us(3000);                               /* préparation des caractéristiques : ~3 ms */
            e->risk = REMOTE_AI ? remote_predict(e, &inf) : lr_predict(e, 10);
            double c = (now_us() - r0) / 1000.0, resp = (now_us() - e->t_created) / 1000.0;
            stat_add(&S3, c, resp);
            if (!strncmp(e->flight, "TU", 2)) logt("T3 IA %s : risque correspondance = %.0f %% (%.2f ms)", e->flight, e->risk * 100, c);
            e->type = EV_RISK;
        }
        for (int i = 0; i < n; i++) { batch[i].t_ready = now_us(); q_push(&dec_q, &batch[i]); }
    }
    return NULL;
}

/* ---------- T4 : décision et ressources ---------- */
static void *t4_decision(void *a) {
    (void)a; event_t e;
    while (running) {
        if (!q_pop(&dec_q, &e, 100000)) continue;
        int64_t r0 = now_us();                           /* release = sortie de la file */
        char gate[8] = "STAND";
        int high = e.risk >= 0.5, g = -1, bus = 0;
        if (!strncmp(e.flight, "TU", 2) || high) g = gate_reserve(e.flight, 1, gate);   /* sémaphore + mutex */
        if (g < 0) { strcpy(gate, "STAND"); }
        if (g < 0 || (high && e.distance_m > 600)) {    /* parking éloigné -> bus (sémaphore compteur) */
            if (sem_trywait(&buses) == 0) bus = 1;
        }
        busy_us(high ? 12000 : 6000);                    /* calcul chemin passagers + notifications */
        if (bus) sem_post(&buses);
        double c = (now_us() - r0) / 1000.0, e2e = (now_us() - e.t_created) / 1000.0;
        stat_add(&S4, c, (now_us() - e.t_ready) / 1000.0);   /* R = fin - activation */
        pthread_mutex_lock(&e2e_m); e2e_sum += e2e; e2e_n++; if (e2e > e2e_max) e2e_max = e2e; pthread_mutex_unlock(&e2e_m);
        if (!strncmp(e.flight, "TU", 2))
            logt("T4 DÉCISION %s -> porte %s%s, priorité %s | événement->décision = %.2f ms",
                 e.flight, gate, bus ? " + bus" : "", high ? "HAUTE" : "normale", e2e);
        if (DIST) {
            char out[256];
            snprintf(out, sizeof out, "%d|DECISION|C|%lld|flight=%s,gate=%s,risk=%.3f,bus=%d,e2e_ms=%.2f\n",
                     e.id, (long long)wall_us(), e.flight, gate, e.risk, bus, e2e);
            broadcast(out);
        }
    }
    return NULL;
}

/* ---------- charge parasite ---------- */
static void *hog(void *a) { (void)a; while (running) busy_us(1000); return NULL; }

static void start(pthread_t *t, void *(*f)(void *), int prio) {
    pthread_attr_t at; pthread_attr_init(&at);
    if (USE_RT) {
        struct sched_param sp = {.sched_priority = prio};
        pthread_attr_setinheritsched(&at, PTHREAD_EXPLICIT_SCHED);
        pthread_attr_setschedpolicy(&at, SCHED_FIFO); pthread_attr_setschedparam(&at, &sp);
    }
    if (pthread_create(t, &at, f, NULL) != 0) {           /* repli si pas de droits RT */
        if (USE_RT) { fprintf(stderr, "SCHED_FIFO refusé, repli SCHED_OTHER\n"); USE_RT = 0; }
        pthread_create(t, NULL, f, NULL);
    }
}
static void print_stat(tstat_t *s) {
    char p[8]; if (s->period_ms) snprintf(p, 8, "%d", s->period_ms); else strcpy(p, "spor");
    printf("%-18s P=%-4s D=%3d ms  jobs=%5ld  C_moy=%6.2f C_max=%6.2f  R_moy=%7.2f R_max=%7.2f  dépassements=%ld\n",
           s->name, p, s->deadline_ms, s->jobs,
           s->jobs ? s->c_sum / s->jobs : 0, s->c_max, s->jobs ? s->r_sum / s->jobs : 0, s->r_max, s->misses);
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--sched")) SCHED_AI = !strcmp(argv[++i], "ai");
        else if (!strcmp(argv[i], "--dist")) DIST = 1;
        else if (!strcmp(argv[i], "--remote-ai")) REMOTE_AI = 1;
        else if (!strcmp(argv[i], "--burst")) BURST = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--hogs")) HOGS = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--duration")) DURATION_S = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--rt")) USE_RT = 1;
        else if (!strcmp(argv[i], "--quiet")) QUIET = 1;
        else if (!strcmp(argv[i], "--urgent")) URGENT = 1;
    }
    pthread_mutex_init(&S1.m, NULL); pthread_mutex_init(&S2.m, NULL); pthread_mutex_init(&S3.m, NULL); pthread_mutex_init(&S4.m, NULL);
    q_init(&in_q, 0); q_init(&ai_q, 0); q_init(&dec_q, SCHED_AI);
    gates_init();
    if (lr_load("../ai/model_lr.json")) { fprintf(stderr, "modèle IA introuvable\n"); return 1; }
    if (REMOTE_AI) {
        ai_sock = socket(AF_INET, SOCK_STREAM, 0); int one = 1;
        setsockopt(ai_sock, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
        struct sockaddr_in ad = {.sin_family = AF_INET, .sin_port = htons(5002), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
        if (connect(ai_sock, (void *)&ad, sizeof ad)) { perror("connexion nœud IA (B)"); return 1; }
    }
    timeline = fopen("../results/timeline_last.txt", "w");
    printf("== AI Smart Airport | ordonnancement décision = %s | IA = %s | mode = %s | burst=%d hogs=%d ==\n",
           SCHED_AI ? "IA (risque)" : "fixe (FIFO)", REMOTE_AI ? "nœud B distant" : "embarquée (Edge)", DIST ? "distribué" : "local", BURST, HOGS);
    T_START = now_us();
    pthread_t t0, t1, t2, t3, t4, h[16];
    start(&t1, t1_flights, 80); start(&t4, t4_decision, 75); start(&t3, t3_ai, 70); start(&t2, t2_passengers, 60);
    for (int i = 0; i < HOGS && i < 16; i++) pthread_create(&h[i], NULL, hog, NULL);
    if (DIST) pthread_create(&t0, NULL, t0_net, NULL); else pthread_create(&t0, NULL, t0_scenario, NULL);
    sleep(DURATION_S); running = 0;
    pthread_join(t1, NULL); pthread_join(t2, NULL); pthread_join(t3, NULL); pthread_join(t4, NULL);
    printf("---- statistiques (ms) | politique Linux = %s ----\n", USE_RT ? "SCHED_FIFO" : "SCHED_OTHER");
    S1.period_ms = 100; S2.period_ms = 500;
    print_stat(&S1); print_stat(&S2); print_stat(&S3); print_stat(&S4);
    printf("Événement->décision : n=%ld moyenne=%.2f ms max=%.2f ms\n", e2e_n, e2e_n ? e2e_sum / e2e_n : 0, e2e_max);
    printf("État final des portes :"); for (int i = 0; i < NGATES; i++) printf(" %s=%s", gates[i].name, gates[i].free ? "libre" : gates[i].flight); printf("\n");
    if (timeline) fclose(timeline);
    return 0;
}
