// knn_part2.c -- Part 2: κάθε απόσταση υπολογίζεται μία φορά (συμμετρία).
//
// Σχεδιασμός:
//  - Κάθε process κρατάει λίστες k καλύτερων για ΟΛΑ τα n σημεία (L, n × k × 16 bytes),
//    όχι μόνο για τα δικά του m. Όταν υπολογίζει την απόσταση ενός ζεύγους (i, j),
//    τη βάζει και στη λίστα του i και στη λίστα του j.
//  - Κανόνας ορθότητας: κάθε ζεύγος μπαίνει ΑΚΡΙΒΩΣ μία φορά σε κάθε λίστα
//    (αλλιώς το merge στο τέλος θα έβγαζε διπλότυπους γείτονες).
//  - Ring με p/2 + 1 βήματα αντί για p (και μισά μηνύματα):
//      βήμα 0:       το δικό μου block με τον εαυτό του, μόνο στη λίστα της γραμμής
//                    (κάθε ζεύγος (a, b) μπαίνει στη λίστα του a από τη γραμμή a
//                    και στη λίστα του b από τη γραμμή b)
//      βήματα 1..:   το ξένο κομμάτι, ενημερώνω και τις δικές μου και τις ξένες λίστες
//      άρτιο p:      βήματα 0..p/2. Στο p/2 τα processes r και r+p/2 έχουν το ένα τα
//                    σημεία του άλλου, οπότε μοιράζονται τη δουλειά (βλ. πιο κάτω)
//      περιττό p:    βήματα 0..(p-1)/2, κάθε ζεύγος processes συναντιέται μία φορά
//  - Στο τέλος: MPI_Reduce_scatter με δικό μου MPI_Op (merge δύο ταξινομημένων λιστών
//    σε k, σαν το merge του mergesort). Κάθε process παίρνει τις τελικές λίστες μόνο
//    για τα δικά του σημεία. Η reduction έρχεται μετά από όλους τους υπολογισμούς,
//    οπότε δεν κρύβεται πίσω από τίποτα.
//
//   srun ./knn_part2 /mnt/apps/share/pds-data/mnist.mat [-o out.mat]
//   srun ./knn_part2 personal 11297 [-o knn-personal.mat]
//   srun ./knn_part2 random 2000 20      (τεστ: σύγκριση με knn_naive)
#include "knnio.h"
#include <mpi.h>
#include <cblas.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <math.h>
#include <limits.h>
#include <sys/resource.h>
 
#define K 10      // k γείτονες
#ifndef TILE
#define TILE 256  // μέγεθος tile, αλλάζει με -DTILE=256 στο compile
#endif
#define B TILE    // ο G πιάνει B*B*8 bytes (1024: 8 MB)
 
// Η λίστα ενός σημείου: οι k καλύτερες (τετράγωνες) αποστάσεις σε αύξουσα σειρά
// και τα global indices τους. 10 double + 10 int64_t = 160 bytes, χωρίς padding.
// Για το MPI είναι ένα στοιχείο τύπου T (160 συνεχόμενα bytes).
typedef struct {
    double  d[K];
    int64_t i[K];
} list_t;
 
// Αδειάζει n λίστες: σε κάθε θέση βάζω άπειρη απόσταση και κανέναν γείτονα (-1)
void list_init(list_t *L, int64_t n)
{
    for (int64_t g = 0; g < n; g++) {
        for (int t = 0; t < K; t++) {
            L[g].d[t] = INFINITY;
            L[g].i[t] = -1;
        }
    }
}
 
// Με αυτή βάζω έναν καινούριο υποψήφιο γείτονα στη λίστα με τους k καλύτερους.
// Στο bd κρατάω τις αποστάσεις από τη μικρότερη στη μεγαλύτερη και στο bi τα indices τους.
void insert_topk(double *bd, int64_t *bi, int k, double dd, int64_t j)
{
    // Αν είναι πιο μακριά κι από τον χειρότερο που έχω ήδη, τον αγνοώ
    if (dd >= bd[k - 1])
        return;
 
    // Ξεκινάω από το τέλος. Ο τελευταίος θα βγει έτσι κι αλλιώς, οπότε η θέση του είναι ελεύθερη.
    // Όσο ο αριστερός είναι μεγαλύτερος από τον καινούριο, τον σπρώχνω μια θέση δεξιά.
    int p = k - 1;
    while (p > 0 && bd[p - 1] > dd) {
        bd[p] = bd[p - 1];
        bi[p] = bi[p - 1];   // μετακινώ και το index, αλλιώς θα μπερδευτούν μεταξύ τους
        p--;
    }
 
    // Όταν σταματήσω, είμαι στη σωστή θέση και τον βάζω εκεί
    bd[p] = dd;
    bi[p] = j;
}
 
// Η insert_topk για μία list_t
void list_insert(list_t *s, double dd, int64_t j) { insert_topk(s->d, s->i, K, dd, j); }
 
// Ενώνει δύο ταξινομημένες λίστες σαν το merge του mergesort και σταματάει στους k.
// Κάθε φορά παίρνω τη μικρότερη από τις δύο «κορυφές» (a->d[pa], b->d[pb]).
// Αφού pa + pb = t < K, κανένας δείκτης δεν ξεπερνάει το K-1.
// Το αποτέλεσμα πάει στο b, οπότε το φτιάχνω πρώτα στην tmp: αν έγραφα κατευθείαν
// στο b, θα έσβηνα στοιχεία του b που δεν έχω διαβάσει ακόμα.
// Δεν χρειάζεται έλεγχος για ίδιο j στις δύο λίστες: κάθε ζεύγος μπαίνει σε
// ακριβώς μία από τις p μερικές λίστες ενός σημείου.
void list_merge(const list_t *a, list_t *b){
    list_t tmp;
    int pa = 0, pb = 0;
    for(int t = 0; t< K; t++){
        if(a->d[pa] <= b->d[pb]){
            tmp.d[t] = a->d[pa];
            tmp.i[t] = a->i[pa];
            pa++;
        }
        else{
            tmp.d[t] = b->d[pb];
            tmp.i[t] = b->i[pb];
            pb++;
        }
    }
    *b = tmp;
}
 
// Το MPI_Op. Το MPI το καλεί με *len στοιχεία τύπου T (λίστες) και θέλει το
// αποτέλεσμα στο inout. Είναι αντιμεταθετικό και προσεταιριστικό (ο k-καλύτερος
// δύο συνόλων δεν εξαρτάται από τη σειρά), άρα το MPI μπορεί να συνδυάσει τις
// p μερικές απαντήσεις με όποια σειρά θέλει.
void merge_op(void *in, void *inout, int *len, MPI_Datatype *dt)
{
    list_t *a = (list_t *)in;
    list_t *b = (list_t *)inout;
    for (int e = 0; e < *len; e++)
        list_merge(&a[e], &b[e]);
}
 
// Ενημερώνει τους k καλύτερους των queries Q με υποψήφιους από το C,
// και με both = 1 και των υποψηφίων C με τα queries.
//   Q: mq σημεία (queries), το πρώτο έχει global index qfirst
//   C: mc σημεία (υποψήφιοι γείτονες), το πρώτο έχει global index cfirst
//   L: οι λίστες όλων των n σημείων, δεικτοδοτούνται με το global index
// ΠΡΟΣΟΧΗ: δεν βάζει INFINITY και δεν κάνει sqrt. Αυτά γίνονται μία φορά
// πριν και μία φορά μετά, έξω από αυτήν, γιατί καλείται πολλές φορές
// για τα ίδια queries με διαφορετικά C.
// Χρόνος μέσα στο dgemm, αθροισμένος σε όλα τα tiles και βήματα.
// Ό,τι μένει από το compute (νόρμες + inserts) είναι compute - t_gemm.
static double t_gemm = 0;
 
void knn_block(const double *Q, int64_t mq, int64_t qfirst,
               const double *C, int64_t mc, int64_t cfirst,
               int64_t d, list_t *L, int both)
{
    // a. μνήμη για τις νόρμες και το γινόμενο
    double *qn = malloc((size_t)mq * sizeof(double));
    double *cn = malloc((size_t)mc * sizeof(double));
    double *G  = malloc((size_t)(mq * mc) * sizeof(double));
    if (!qn || !cn || !G) {
        fprintf(stderr, "knn_block: malloc failed\n");
        exit(1);
    }
 
    // b. τετράγωνα των νορμών: qn[a] = ||q_a||^2, cn[b] = ||c_b||^2
    for (int64_t a = 0; a < mq; a++) {
        double s = 0.0;
        for (int64_t t = 0; t < d; t++)
            s += Q[a * d + t] * Q[a * d + t];
        qn[a] = s;
    }
    for (int64_t b = 0; b < mc; b++) {
        double s = 0.0;
        for (int64_t t = 0; t < d; t++)
            s += C[b * d + t] * C[b * d + t];
        cn[b] = s;
    }
 
    // c. G = -2 * Q * C^T, άρα G[a*mc+b] = -2 * (q_a . c_b)
    double tg = MPI_Wtime();
    cblas_dgemm(CblasRowMajor, CblasNoTrans, CblasTrans,
                mq, mc, d, -2.0, Q, d, C, d, 0.0, G, mc);
    t_gemm += MPI_Wtime() - tg;
 
    // d. τετράγωνα αποστάσεων και ενημέρωση των k καλύτερων
    for (int64_t a = 0; a < mq; a++) {
        for (int64_t b = 0; b < mc; b++) {
            if (cfirst + b == qfirst + a)
                continue;   // είναι ο εαυτός του (συμβαίνει μόνο στο βήμα 0)
            double dd = qn[a] + cn[b] + G[a * mc + b];
            if (dd < 0)
                dd = 0;     // ο τύπος μπορεί να βγάλει μικρό αρνητικό
            list_insert(&L[qfirst + a], dd, cfirst + b);       // ο b γείτονας του a
            if (both)
                list_insert(&L[cfirst + b], dd, qfirst + a);   // και ο a γείτονας του b
        }
    }
 
    // e. αποδέσμευση
    free(qn);
    free(cn);
    free(G);
}
 
// Εδώ βρίσκω για κάθε σημείο τους k πιο κοντινούς του, συγκρίνοντάς το με όλα τα άλλα.
// Τον X τον έχω σε γραμμές: n σημεία με d συντεταγμένες το καθένα, άρα το σημείο i ξεκινάει στο X[i*d].
// Στα idx και dist γράφω k τιμές για κάθε σημείο.
void knn_naive(const double *X, int64_t n, int64_t d, int k,
               int64_t *idx, double *dist)
{
    for (int64_t i = 0; i < n; i++) {
        // Κρατάω δείκτες στο κομμάτι που αντιστοιχεί στο i, για να μη γράφω i*k παντού
        double  *bd = &dist[i * k];
        int64_t *bi = &idx[i * k];
 
        // Ξεκινάω με άδεια λίστα: άπειρες αποστάσεις και κανέναν γείτονα
        for (int m = 0; m < k; m++) {
            bd[m] = INFINITY;
            bi[m] = -1;
        }
 
        const double *xi = &X[i * d];
        for (int64_t j = 0; j < n; j++) {
            if (j == i)
                continue;   // το σημείο δεν το μετράω για γείτονα του εαυτού του
 
            // Υπολογίζω το τετράγωνο της απόστασης. Τη ρίζα την αφήνω για μετά,
            // γιατί η σειρά των γειτόνων βγαίνει ίδια και γλιτώνω πολλά sqrt.
            const double *xj = &X[j * d];
            double dd = 0.0;
            for (int64_t t = 0; t < d; t++) {
                double diff = xi[t] - xj[t];
                dd += diff * diff;
            }
            insert_topk(bd, bi, k, dd, j);
        }
 
        // Τώρα παίρνω ρίζα, μόνο στους k που κράτησα
        for (int m = 0; m < k; m++)
            bd[m] = sqrt(bd[m]);
    }
}
 
 
 
// Ο τύπος του template: process r έχει τα σημεία first_r .. first_r + m_r - 1
static int64_t share_first(int64_t n, int p, int r) { return n * r / p; }
static int64_t share_size(int64_t n, int p, int r)  { return n * (r + 1) / p - n * r / p; }
 
// Ένα βήμα του ring: τα queries X (m σημεία, global first..) με τους υποψήφιους
// του cur (mc σημεία, global cfirst..), σε tiles B × B ώστε ο G να μένει μικρός.
// Το both περνάει στην knn_block: 0 στο βήμα 0, 1 σε όλα τα άλλα.
static void compute_step(const double *X, int64_t m, int64_t first,
                         const double *cur, int64_t mc, int64_t cfirst,
                         int64_t d, list_t *L, int both)
{
    for (int64_t qf = 0; qf < m; qf += B) {
        int64_t mq2 = (qf + B <= m) ? B : m - qf;
        for (int64_t cf = 0; cf < mc; cf += B) {
            int64_t mc2 = (cf + B <= mc) ? B : mc - cf;
            knn_block(&X[qf * d], mq2, first + qf,
                      &cur[cf * d], mc2, cfirst + cf,
                      d, L, both);
        }
    }
}

static void compute_step0(const double *X, int64_t m, int64_t first,
                          const double *cur, int64_t mc, int64_t cfirst,
                          int64_t d, list_t *L)
{
    for (int64_t qf = 0; qf < m; qf += B) {
        int64_t mq2 = (qf + B <= m) ? B : m - qf;
        for (int64_t cf = qf; cf < mc; cf += B) {
            int64_t mc2 = (cf + B <= mc) ? B : mc - cf;
            knn_block(&X[qf * d], mq2, first + qf,
                      &cur[cf * d], mc2, cfirst + cf,
                      d, L, cf != qf);
        }
    }
}
 
int main(int argc, char **argv)
{
    int provided, rank, p;   // MPI_THREAD_MULTIPLE για το progress thread αργότερα
    MPI_Init_thread(&argc, &argv, MPI_THREAD_MULTIPLE, &provided);
 
    // Ο τύπος μιας λίστας για το MPI: 160 συνεχόμενα bytes. Αρκεί, γιατί όλοι οι
    // κόμβοι έχουν την ίδια αρχιτεκτονική (ίδια αναπαράσταση double και int64_t).
    MPI_Datatype T;
    MPI_Type_contiguous(sizeof(list_t), MPI_BYTE, &T);
    MPI_Type_commit(&T);
 
    // Το δικό μου operation για τη reduction. Το 1 λέει στο MPI ότι είναι αντιμεταθετικό.
    MPI_Op op;
    MPI_Op_create(merge_op, 1, &op);
 
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &p);
 
    const char *out = NULL;
    if (argc >= 4 && !strcmp(argv[argc - 2], "-o")) { out = argv[argc - 1]; argc -= 2; }
    if (argc < 2) {
        if (!rank)
            fprintf(stderr, "usage: %s file.mat | personal AEM | random n d  [-o out.mat]\n", argv[0]);
        MPI_Abort(MPI_COMM_WORLD, 1);
    }
 
    // ---- Ανάγνωση: κάθε process μόνο τα δικά του σημεία ----
    int64_t n, d, first, m;
    double *X;
    double *Xall = NULL;   // μόνο στο random: όλα τα σημεία, για τη σύγκριση
    int is_random = 0;
    if (!strcmp(argv[1], "personal") && argc >= 3) {
        n = 1 << 19; d = 64;
        first = share_first(n, p, rank); m = share_size(n, p, rank);
        X = personal_share(strtoull(argv[2], NULL, 10), n, d, first, m);
    } else if (!strcmp(argv[1], "random") && argc >= 4) {
        // ίδια δεδομένα με το knn_blas.c: όλοι παράγουν όλα με srand(42)
        // και κρατάνε αντίγραφο του δικού τους κομματιού
        is_random = 1;
        n = atoll(argv[2]); d = atoll(argv[3]);
        first = share_first(n, p, rank); m = share_size(n, p, rank);
        Xall = malloc((size_t)(n * d) * sizeof(double));
        srand(42);
        for (int64_t q = 0; q < n * d; q++)
            Xall[q] = rand() / (double)RAND_MAX;
        X = malloc((size_t)(m * d) * sizeof(double));
        memcpy(X, &Xall[first * d], (size_t)(m * d) * sizeof(double));
    } else if (read_share(argv[1], rank, p, &n, &d, &first, &m, &X))
        MPI_Abort(MPI_COMM_WORLD, 2);
 
    // ---- Μνήμη ----
    // cur, next: χωράνε οποιοδήποτε share, max_m = ceil(n/p)
    int64_t max_m = (n + p - 1) / p;
    // calloc: στο mode compute το cur δεν γεμίζει ποτέ από άλλους, οπότε
    // τα σημεία πέρα από τα δικά μου m πρέπει να είναι αρχικοποιημένα (μηδέν)
    double  *cur  = calloc((size_t)(max_m * d), sizeof(double));
    double  *next = calloc((size_t)(max_m * d), sizeof(double));
    int64_t *idx  = malloc((size_t)(m * K) * sizeof(int64_t));
    double  *dist = malloc((size_t)(m * K) * sizeof(double));
    if (!cur || !next || !idx || !dist) {
        fprintf(stderr, "rank %d: malloc failed\n", rank);
        MPI_Abort(MPI_COMM_WORLD, 3);
    }
    // Λίστες για ΟΛΑ τα n σημεία: αυτό είναι το κόστος μνήμης του Part 2
    // (n × 160 bytes: 84 MB στο personal, 160 MB στο sift1m/gist1m, ανά process).
    list_t *L = malloc((size_t)n * sizeof(list_t));
    if (!L) {
        fprintf(stderr, "rank %d: malloc L failed\n", rank);
        MPI_Abort(MPI_COMM_WORLD, 3);
    }
    list_init(L, n);
 
    // ---- Mode, από μεταβλητή περιβάλλοντος (όπως το MPIR_CVAR_ASYNC_PROGRESS) ----
    //   KNN_MODE=both (προεπιλογή): υπολογισμός και επικοινωνία
    //   KNN_MODE=compute: μόνο υπολογισμός, καμία αποστολή
    //   KNN_MODE=comm: μόνο επικοινωνία, χωρίς knn_block
    // Κεφαλαία ή μικρά, δεν πειράζει (BOTH = both). Στα compute και comm τα αποτελέσματα είναι λάθος: χρησιμεύουν μόνο για χρόνους.
    const char *mode_env = getenv("KNN_MODE");
    const char *mode = mode_env ? mode_env : "both";
    int do_comp = strcasecmp(mode, "comm") != 0;
    int do_comm = strcasecmp(mode, "compute") != 0;
    if (strcasecmp(mode, "both") && strcasecmp(mode, "compute") && strcasecmp(mode, "comm")) {
        if (!rank) fprintf(stderr, "KNN_MODE must be both, compute or comm (got %s)\n", mode);
        MPI_Abort(MPI_COMM_WORLD, 4);
    }
 
    int right = (rank + 1) % p;
    int left  = (rank - 1 + p) % p;
 
    // ---- Ring ----
    MPI_Barrier(MPI_COMM_WORLD);   // όλοι ξεκινάνε μαζί, χωρίς την ανάγνωση
    double t0 = MPI_Wtime();
    double t_comp = 0, t_comm = 0;
 
    // βήμα 0: ο buffer είναι αντίγραφο των δικών μου σημείων
    memcpy(cur, X, (size_t)(m * d) * sizeof(double));
 
    MPI_Request req[2];
    MPI_Status  stats[2];   // αντί για MPI_STATUSES_IGNORE: το gcc 14 βγάζει ψεύτικο warning με αυτό
    // Τελευταίο βήμα: p/2. Με ακέραια διαίρεση, για περιττό p αυτό είναι (p-1)/2.
    // Για δύο processes a ≠ b, η «απόσταση» (a - b) mod p είναι 1..p-1, και ακριβώς
    // ένα από τα d, p-d είναι ≤ (p-1)/2 όταν το p είναι περιττό: κάθε ζεύγος processes
    // συναντιέται μία φορά. Για άρτιο p, μόνο το d = p/2 ισούται με το p-d, γι' αυτό
    // μόνο εκεί χρειάζεται μοίρασμα.
    int last = p / 2;
    for (int s = 0; s <= last; s++) {
        int owner = (rank - s + p) % p;          // τι έχω τώρα στο cur
        int64_t cfirst = share_first(n, p, owner);
        int64_t mc     = share_size(n, p, owner);
 
        // Αποστολή μόνο αν υπάρχει επόμενο βήμα: τα δεδομένα κάνουν μισό γύρο
        if (do_comm && s < last) {
            int nowner = (rank - s - 1 + p) % p; // τι θα έρθει στο next
            int64_t nmc = share_size(n, p, nowner);
            MPI_Irecv(next, (int)(nmc * d), MPI_DOUBLE, left,  0, MPI_COMM_WORLD, &req[0]);
            MPI_Isend(cur,  (int)(mc  * d), MPI_DOUBLE, right, 0, MPI_COMM_WORLD, &req[1]);
        }
 
        // υπολογισμός με το cur (σε υπο-κομμάτια), ενώ τα μηνύματα ταξιδεύουν
        double tc = MPI_Wtime();
        if (do_comp) {   // στο compute το cur είναι πάντα τα δικά μου σημεία, αλλά με το mc
                         // του owner, ώστε η δουλειά να είναι ίδια με το both
            if (s == 0)
                // Το δικό μου block με τον εαυτό του, μόνο το πάνω τρίγωνο των tiles:
		// διαγώνια tiles ολόκληρα με both = 0, tiles από πάνω μία φορά με both = 1.
                compute_step0(X, m, first, cur, mc, cfirst, d, L);
            else if (p % 2 == 0 && s == last) {
                // Βήμα p/2 με άρτιο p: το rank r (< p/2) και το r + p/2 έχουν το καθένα
                // τα σημεία του άλλου. Ας πούμε A τα σημεία του μικρότερου rank.
                // Και οι δύο κόβουν το A στο ίδιο h = m_A / 2:
                //   μικρότερο:  A[0:h] × B   (Q = πρώτο μισό των δικών μου, C = το ξένο)
                //   μεγαλύτερο: A[h:]  × B   (Q = δεύτερο μισό του ξένου,   C = τα δικά μου)
                // Η ένωση είναι ακριβώς A × B, χωρίς επικάλυψη, και ο καθένας κάνει τα μισά.
                if (rank < last) {
                    int64_t h = m / 2;       // m = m_A
                    compute_step(X, h, first, cur, mc, cfirst, d, L, 1);
                } else {
                    int64_t h = mc / 2;      // mc = m_A (το cur είναι τα σημεία του μικρότερου)
                    compute_step(&cur[h * d], mc - h, cfirst + h, X, m, first, d, L, 1);
                }
            } else
                // Κανονικό βήμα: δικά μου × ξένο, ενημερώνω και τις δύο πλευρές
                compute_step(X, m, first, cur, mc, cfirst, d, L, 1);
        }
        t_comp += MPI_Wtime() - tc;
 
        if (do_comm && s < last) {
            double tw = MPI_Wtime();
            MPI_Waitall(2, req, stats);
            t_comm += MPI_Wtime() - tw;          // ό,τι ΔΕΝ κρύφτηκε
            double *tmp = cur; cur = next; next = tmp;
        }
    }
 
    // Barrier: ο χρόνος «ring» περιλαμβάνει την αναμονή για τον πιο αργό,
    // και ο χρόνος «reduce_scatter» μετράει μόνο τη reduction.
    MPI_Barrier(MPI_COMM_WORLD);
    double t_ring = MPI_Wtime() - t0;
 
    // ---- Merge των p μερικών απαντήσεων ----
    // Κάθε process έχει μια μερική λίστα για κάθε ένα από τα n σημεία. Το
    // Reduce_scatter τις ενώνει με το merge_op, σημείο προς σημείο, και δίνει
    // στο rank r μόνο τις m_r λίστες των δικών του σημείων. rc[r] μετράει σε
    // λίστες (στοιχεία τύπου T), και η σειρά στο L είναι η global, άρα το rank r
    // παίρνει ακριβώς τα first_r .. first_r + m_r - 1.
    list_t *mine = malloc((size_t)m * sizeof(list_t));
    int *rc = malloc(p * sizeof(int));
    if (!mine || !rc) {
        fprintf(stderr, "rank %d: malloc failed\n", rank);
        MPI_Abort(MPI_COMM_WORLD, 3);
    }
    for (int r = 0; r < p; r++)
        rc[r] = (int)share_size(n, p, r);
    MPI_Reduce_scatter(L, mine, rc, T, op, MPI_COMM_WORLD);
    free(L);
    free(rc);
 
    // ---- Τέλος: sqrt και συλλογή στο rank 0 ----
    // Το sqrt μετά τη reduction: το merge συγκρίνει τετράγωνα (ίδια σειρά), και
    // έτσι παίρνω ρίζα μόνο στις m δικές μου λίστες αντί για όλες τις n.
    for (int64_t a = 0; a < m; a++)
        for (int t = 0; t < K; t++) {
            idx[a * K + t]  = mine[a].i[t];
            dist[a * K + t] = sqrt(mine[a].d[t]);
        }
    free(mine);
    double t_red = MPI_Wtime() - t0 - t_ring;
 
    int *counts = NULL, *displs = NULL;
    int64_t *idx_all = NULL;
    double *dist_all = NULL;
    if (rank == 0) {
        counts   = malloc(p * sizeof(int));
        displs   = malloc(p * sizeof(int));
        idx_all  = malloc((size_t)(n * K) * sizeof(int64_t));
        dist_all = malloc((size_t)(n * K) * sizeof(double));
        for (int r = 0; r < p; r++) {
            counts[r] = (int)(share_size(n, p, r) * K);
            displs[r] = (int)(share_first(n, p, r) * K);
        }
    }
    MPI_Gatherv(idx,  (int)(m * K), MPI_INT64_T, idx_all,  counts, displs, MPI_INT64_T, 0, MPI_COMM_WORLD);
    MPI_Gatherv(dist, (int)(m * K), MPI_DOUBLE,  dist_all, counts, displs, MPI_DOUBLE,  0, MPI_COMM_WORLD);
 
    double t_total = MPI_Wtime() - t0, t_max, comp_max, comm_max, ring_max, red_max;
    MPI_Reduce(&t_total, &t_max,    1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
    MPI_Reduce(&t_ring,  &ring_max, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
    MPI_Reduce(&t_red,   &red_max,  1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
    MPI_Reduce(&t_comp,  &comp_max, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
    MPI_Reduce(&t_comm,  &comm_max, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
    // Κάθε rank βγάζει πρώτα το δικό του rest και μετά παίρνουμε max χωριστά,
    // γιατί το max του gemm και το max του compute μπορεί να είναι από άλλο rank.
    double t_rest = t_comp - t_gemm, gemm_max, rest_max;
    MPI_Reduce(&t_gemm, &gemm_max, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
    MPI_Reduce(&t_rest, &rest_max, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
 
    if (rank == 0) {
        const char *job  = getenv("SLURM_JOB_ID");
        const char *step = getenv("SLURM_STEP_ID");
        printf("%s: n = %lld, d = %lld, p = %d, k = %d, B = %d, mode = %s\n",
               argv[1], (long long)n, (long long)d, p, K, B, mode);
        printf("total %.3f s (ring %.3f s, reduce_scatter %.3f s, compute max %.3f s, waiting in Waitall max %.3f s)\n",
               t_max, ring_max, red_max, comp_max, comm_max);
        printf("gemm max %.3f s, rest of compute (norms + inserts) max %.3f s\n",
               gemm_max, rest_max);
        printf("job %s step %s\n", job ? job : "-", step ? step : "-");
        if (provided < MPI_THREAD_MULTIPLE)
            printf("note: MPI gave thread level %d, not MPI_THREAD_MULTIPLE\n", provided);
 
        // τεστ: σύγκριση με knn_naive σε όλα τα σημεία
        if (is_random && do_comp && do_comm) {
            int64_t *idx1  = malloc((size_t)(n * K) * sizeof(int64_t));
            double  *dist1 = malloc((size_t)(n * K) * sizeof(double));
            knn_naive(Xall, n, d, K, idx1, dist1);
            double maxdiff = 0;
            int64_t bad = 0, idxdiff = 0;
            for (int64_t q = 0; q < n * K; q++) {
                double diff = fabs(dist1[q] - dist_all[q]);
                if (diff > maxdiff) maxdiff = diff;
                if (!(diff < 1e-9)) bad++;
                if (idx1[q] != idx_all[q]) idxdiff++;
            }
            // Διπλότυπα: το ίδιο j δύο φορές στις k θέσεις του ίδιου σημείου θα σήμαινε
            // ότι ένα ζεύγος μπήκε δύο φορές. Ο έλεγχος με το naive δεν το πιάνει πάντα
            // (αν το διπλό j είναι μακριά, δεν σπρώχνει έξω κανέναν). Τα -1 τα αφήνω
            // απέξω: μια κενή θέση είναι άλλο λάθος, και την πιάνει ήδη το bad (INFINITY).
            int64_t dup = 0;
            for (int64_t i = 0; i < n; i++)
                for (int t = 0; t < K; t++)
                    for (int u = t + 1; u < K; u++)
                        if (idx_all[i * K + t] >= 0 && idx_all[i * K + t] == idx_all[i * K + u])
                            dup++;
            printf("vs naive: max |dist1 - dist2| = %.3e, %lld distances over 1e-9, "
                   "%lld indices differ, %lld duplicate neighbors\nChecks: %s\n",
                   maxdiff, (long long)bad, (long long)idxdiff, (long long)dup,
                   (bad || dup) ? "FAILED" : "OK");
            free(idx1); free(dist1);
        }
 
        if (out && !(do_comp && do_comm))
            printf("not writing %s: mode %s gives wrong results\n", out, mode);
        else if (out && !write_knn(out, n, K, idx_all, dist_all))
            printf("wrote %s\n", out);
        free(counts); free(displs); free(idx_all); free(dist_all);
    }
 
    free(X); free(Xall); free(cur); free(next); free(idx); free(dist);
 
    // ---- Μνήμη: η κορυφή κάθε process, σε KB (Linux) ----
    // Το rank 0 κρατάει στο τέλος όλα τα αποτελέσματα, άρα θέλει πάντα περισσότερη.
    // Το τυπώνω χωριστά, και στα min/max των υπολοίπων δεν μετράει:
    // στέλνει 0 στο max και LONG_MAX στο min.
    struct rusage ru;
    getrusage(RUSAGE_SELF, &ru);
    long my_kb  = ru.ru_maxrss;
    long for_max = (rank == 0) ? 0 : my_kb;
    long for_min = (rank == 0) ? LONG_MAX : my_kb;
    long max_kb, min_kb;
    MPI_Reduce(&for_max, &max_kb, 1, MPI_LONG, MPI_MAX, 0, MPI_COMM_WORLD);
    MPI_Reduce(&for_min, &min_kb, 1, MPI_LONG, MPI_MIN, 0, MPI_COMM_WORLD);
    if (rank == 0) {
        printf("memory: rank 0 %.1f MB", my_kb / 1024.0);
        if (p > 1)   // με ένα process δεν υπάρχουν «υπόλοιπα»
            printf(", other processes min %.1f MB, max %.1f MB", min_kb / 1024.0, max_kb / 1024.0);
        printf("\n");
    }
    MPI_Op_free(&op);
    MPI_Type_free(&T);
    MPI_Finalize();
    return 0;
}
 
