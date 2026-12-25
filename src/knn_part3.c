// knn_part3.c -- Part 3: συμμετρία (όπως το Part 2), αλλά οι λίστες ταξιδεύουν μαζί με τα σημεία.

// Σχεδιασμός:
//  - Δεν υπάρχει ο πίνακας L με λίστες για όλα τα n σημεία. Κάθε process κρατάει:
//      mine[m]        τις λίστες των δικών του σημείων (μένουν σπίτι)
//      in[2][max_m]   τις λίστες του κομματιού που ταξιδεύει (εναλλάσσονται σαν cur/next)
//      delta[max_m]   ό,τι βρίσκω σε αυτόν τον γύρο για τα ξένα σημεία, σε άδειες λίστες
//    Μνήμη για λίστες: (m + 3 max_m) × 160 bytes, ~5 MB στο personal με p = 64 (αντί για 84 MB).
//  - Ring με p/2 + 1 βήματα, όπως στο Part 2 (βήμα 0 τρίγωνο, split στο p/2 για άρτιο p).
//    Γραμμές = τα δικά μου σημεία -> mine, στήλες = το ξένο κομμάτι -> delta.
//  - Τα σημεία δεν αλλάζουν, άρα φεύγουν ΠΡΙΝ τον υπολογισμό (tag 0). Οι λίστες αλλάζουν,
//    άρα φεύγουν ΜΕΤΑ (tag 1). Ο παραλήπτης δεν τις περιμένει: γράφει στο delta όσο
//    έρχονται, και μετά τον υπολογισμό κάνει list_merge(delta, in) και στέλνει το in.
//    Έτσι κρύβεται και η αποστολή των λιστών πίσω από τον υπολογισμό.
//  - Ο buffer in[s%2] που στέλνω στον γύρο s ξαναγεμίζει στον γύρο s+2. Το Wait του Isend
//    του αφορά ένα μήνυμα που έφυγε έναν ολόκληρο υπολογισμό νωρίτερα.
//  - Γύρος 1: το κομμάτι που έρχεται δεν έχει ακόμα λίστες (του βήματος 0 είναι όλες στο
//    mine του ιδιοκτήτη), οπότε αντί για Irecv κάνω list_init.
//  - Τέλος: οι λίστες των σημείων μου είναι στο (rank + last) % p, και εγώ κρατάω του
//    (rank - last + p) % p. Ένα Sendrecv (tag 2) τις γυρίζει στον ιδιοκτήτη, που τις
//    ενώνει με το mine. Για άρτιο p, rank ± p/2 είναι ο partner του split.
//  - Το merge δεν χρειάζεται έλεγχο για ίδιο j: in και delta (και στο τέλος mine και
//    η λίστα που γυρίζει) έχουν γείτονες από ξένα μεταξύ τους σύνολα σημείων.
//
//   srun ./knn_part3 /mnt/apps/share/pds-data/mnist.mat [-o out.mat]
//   srun ./knn_part3 personal 11297 [-o knn-personal.mat]
//   srun ./knn_part3 random 2000 20      (τεστ: σύγκριση με knn_naive)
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
// Δεν χρειάζεται έλεγχος για ίδιο j στις δύο λίστες: κάθε ζεύγος υπολογίζεται
// μία φορά, και οι δύο λίστες έχουν γείτονες από ξένα μεταξύ τους κομμάτια.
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


// Ενημερώνει τους k καλύτερους των queries Q με υποψήφιους από το C,
// και με both = 1 και των υποψηφίων C με τα queries.
//   Q: mq σημεία (queries), το πρώτο έχει global index qfirst, λίστες στο LQ
//   C: mc σημεία (υποψήφιοι γείτονες), το πρώτο έχει global index cfirst, λίστες στο LC
// Γράφει στις λίστες με την ΤΟΠΙΚΗ θέση (LQ[a], LC[b]), αλλά ο γείτονας που
// αποθηκεύεται είναι το GLOBAL index (cfirst + b, qfirst + a).
// ΠΡΟΣΟΧΗ: δεν βάζει INFINITY και δεν κάνει sqrt. Αυτά γίνονται έξω από αυτήν.
// Χρόνος μέσα στο dgemm, αθροισμένος σε όλα τα tiles και βήματα.
// Ό,τι μένει από το compute (νόρμες + inserts + merge) είναι compute - t_gemm.
static double t_gemm = 0;

void knn_block(const double *Q, int64_t mq, int64_t qfirst,
               const double *C, int64_t mc, int64_t cfirst,
               int64_t d, list_t *LQ, list_t *LC, int both)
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
            list_insert(&LQ[a], dd, cfirst + b);       // ο b γείτονας του a
            if (both)
                list_insert(&LC[b], dd, qfirst + a);   // και ο a γείτονας του b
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

// Ένα βήμα του ring: τα queries X (m σημεία, global first.., λίστες rowL) με τους
// υποψήφιους του cur (mc σημεία, global cfirst.., λίστες colL), σε tiles B × B.
// Τα qf, cf είναι δείκτες σημείων, και κάθε list_t είναι μία λίστα ανά σημείο,
// άρα το tile (qf, cf) παίρνει &rowL[qf] και &colL[cf].
static void compute_step(const double *X, int64_t m, int64_t first,
                         const double *cur, int64_t mc, int64_t cfirst,
                         int64_t d, list_t *rowL, list_t *colL, int both)
{
    for (int64_t qf = 0; qf < m; qf += B) {
        int64_t mq2 = (qf + B <= m) ? B : m - qf;
        for (int64_t cf = 0; cf < mc; cf += B) {
            int64_t mc2 = (cf + B <= mc) ? B : mc - cf;
            knn_block(&X[qf * d], mq2, first + qf,
                      &cur[cf * d], mc2, cfirst + cf,
                      d, &rowL[qf], &colL[cf], both);
        }
    }
}

// Βήμα 0: το δικό μου block με τον εαυτό του (cur = X, mc = m, cfirst = first).
// Μόνο η διαγώνιος και το πάνω τρίγωνο των tiles, όλα στις δικές μου λίστες L (= mine):
//   cf == qf: διαγώνιο tile ολόκληρο, both = 0 (γράφει μόνο στις γραμμές)
//   cf >  qf: μία φορά, both = 1 (γράφει και στις γραμμές και στις στήλες)
// Το cf ξεκινάει από το qf, που είναι πολλαπλάσιο του B (και mc = m), άρα πέφτει σε όριο tile.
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
                      d, &L[qf], &L[cf], cf != qf);
        }
    }
}

int main(int argc, char **argv)
{
    int provided, rank, p;   // MPI_THREAD_MULTIPLE για το progress thread
    MPI_Init_thread(&argc, &argv, MPI_THREAD_MULTIPLE, &provided);

    // Ο τύπος μιας λίστας για το MPI: 160 συνεχόμενα bytes (όπως στο Part 2).
    MPI_Datatype T;
    MPI_Type_contiguous(sizeof(list_t), MPI_BYTE, &T);
    MPI_Type_commit(&T);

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
    // Λίστες: μόνο m + 3 max_m, όχι n
    list_t *mine  = malloc((size_t)m * sizeof(list_t));
    list_t *in[2] = { malloc((size_t)max_m * sizeof(list_t)),
                      malloc((size_t)max_m * sizeof(list_t)) };
    list_t *delta = malloc((size_t)max_m * sizeof(list_t));
    if (!cur || !next || !idx || !dist || !mine || !in[0] || !in[1] || !delta) {
        fprintf(stderr, "rank %d: malloc failed\n", rank);
        MPI_Abort(MPI_COMM_WORLD, 3);
    }
    list_init(mine, m);
    list_init(in[0], max_m);   // στο mode compute δεν λαμβάνονται ποτέ: να μην έχουν σκουπίδια
    list_init(in[1], max_m);
    list_init(delta, max_m);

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

    MPI_Request req[2];                          // σημεία: Irecv next, Isend cur
    MPI_Status  stats[2];                        // αντί για MPI_STATUSES_IGNORE (warning του gcc 14)
    MPI_Request lrecv = MPI_REQUEST_NULL;        // λίστες: Irecv του τωρινού γύρου
    MPI_Request lsend[2] = { MPI_REQUEST_NULL, MPI_REQUEST_NULL };  // λίστες: Isend του in[0] / in[1]
    // Τελευταίο βήμα: p/2 (για περιττό p, (p-1)/2). Βλ. Part 2 για το γιατί καλύπτει κάθε ζεύγος.
    int last = p / 2;
    for (int s = 0; s <= last; s++) {
        int owner = (rank - s + p) % p;          // τι έχω τώρα στο cur
        int64_t cfirst = share_first(n, p, owner);
        int64_t mc     = share_size(n, p, owner);
        list_t *lin    = in[s % 2];              // οι λίστες του κομματιού του owner

        // Σημεία: φεύγουν πριν τον υπολογισμό (δεν αλλάζουν), μόνο αν υπάρχει επόμενο βήμα
        if (do_comm && s < last) {
            int nowner = (rank - s - 1 + p) % p; // τι θα έρθει στο next
            int64_t nmc = share_size(n, p, nowner);
            MPI_Irecv(next, (int)(nmc * d), MPI_DOUBLE, left,  0, MPI_COMM_WORLD, &req[0]);
            MPI_Isend(cur,  (int)(mc  * d), MPI_DOUBLE, right, 0, MPI_COMM_WORLD, &req[1]);
        }

        // Λίστες του κομματιού: στον γύρο 1 δεν υπάρχουν ακόμα (άδειες), από τον 2 και
        // μετά έρχονται από τον αριστερό όσο υπολογίζω. Πριν το Irecv, ο lin πρέπει να
        // έχει φύγει από το Isend του γύρου s-2 (MPI_REQUEST_NULL στους πρώτους γύρους).
        if (s == 1)
            list_init(lin, mc);
        else if (s >= 2 && do_comm) {
            double tw = MPI_Wtime();
            MPI_Wait(&lsend[s % 2], MPI_STATUS_IGNORE);
            t_comm += MPI_Wtime() - tw;
            MPI_Irecv(lin, (int)mc, T, left, 1, MPI_COMM_WORLD, &lrecv);
        }

        // υπολογισμός: γραμμές (δικά μου) -> mine, στήλες (ξένο κομμάτι) -> delta
        double tc = MPI_Wtime();
        if (do_comp) {   // στο compute το cur είναι πάντα τα δικά μου σημεία, αλλά με το mc
                         // του owner, ώστε η δουλειά να είναι ίδια με το both
            if (s == 0)
                compute_step0(X, m, first, cur, mc, cfirst, d, mine);
            else if (p % 2 == 0 && s == last) {
                // Split στο p/2 (άρτιο p), A = σημεία του μικρότερου rank, h = m_A / 2:
                //   lo: A[0:h] × B, γραμμές -> mine[0:h], στήλες (B) -> όλο το delta
                //   hi: A[h:]  × B, γραμμές (A[h:]) -> &delta[h], στήλες (B) -> mine
                // Κάθε σημείο του A παίρνει τους γείτονες από το B μία φορά (A[0:h] μέσω
                // mine του lo, A[h:] μέσω της λίστας που γυρίζει από τον hi), και ανάποδα.
                if (rank < last) {
                    int64_t h = m / 2;       // m = m_A
                    compute_step(X, h, first, cur, mc, cfirst, d, mine, delta, 1);
                } else {
                    int64_t h = mc / 2;      // mc = m_A (το cur είναι τα σημεία του lo)
                    compute_step(&cur[h * d], mc - h, cfirst + h, X, m, first, d,
                                 &delta[h], mine, 1);
                }
            } else
                compute_step(X, m, first, cur, mc, cfirst, d, mine, delta, 1);
        }
        t_comp += MPI_Wtime() - tc;

        if (s >= 1) {
            // Οι λίστες του κομματιού έχουν (σχεδόν σίγουρα) φτάσει
            if (s >= 2 && do_comm) {
                double tw = MPI_Wtime();
                MPI_Wait(&lrecv, MPI_STATUS_IGNORE);
                t_comm += MPI_Wtime() - tw;
            }
            // merge στο lin (όχι στο delta), ώστε το delta να είναι αμέσως ελεύθερο για
            // τον επόμενο γύρο. Χωρίς έλεγχο για ίδιο j: ξένα σύνολα σημείων.
            if (do_comp) {
                double tm = MPI_Wtime();
                for (int64_t b = 0; b < mc; b++)
                    list_merge(&delta[b], &lin[b]);
                list_init(delta, mc);
                t_comp += MPI_Wtime() - tm;
            }
            // Στον δεξιό, αν υπάρχει επόμενος γύρος. Στον τελευταίο πάνε στον ιδιοκτήτη (πιο κάτω).
            if (do_comm && s < last)
                MPI_Isend(lin, (int)mc, T, right, 1, MPI_COMM_WORLD, &lsend[s % 2]);
        }

        if (do_comm && s < last) {
            double tw = MPI_Wtime();
            MPI_Waitall(2, req, stats);
            t_comm += MPI_Wtime() - tw;          // ό,τι ΔΕΝ κρύφτηκε
            double *tmp = cur; cur = next; next = tmp;
        }
    }
    double t_ring = MPI_Wtime() - t0;

    // ---- Επιστροφή των λιστών στους ιδιοκτήτες (tag 2) ----
    // Κρατάω (στο in[last%2]) τις λίστες του (rank - last + p) % p, και οι δικές μου
    // είναι στο (rank + last) % p. Λαμβάνω στον άλλο buffer, αφού τελειώσει το Isend του.
    // Μεγέθη: στέλνω mc του ιδιοκτήτη, λαμβάνω m δικές μου (όχι πάντα ίσα).
    if (last >= 1 && do_comm) {
        int to   = (rank - last + p) % p;
        int from = (rank + last) % p;
        int64_t mto = share_size(n, p, to);
        list_t *back = in[(last + 1) % 2];
        MPI_Wait(&lsend[(last + 1) % 2], MPI_STATUS_IGNORE);
        MPI_Sendrecv(in[last % 2], (int)mto, T, to,   2,
                     back,         (int)m,   T, from, 2,
                     MPI_COMM_WORLD, MPI_STATUS_IGNORE);
        if (do_comp)
            for (int64_t a = 0; a < m; a++)
                list_merge(&back[a], &mine[a]);
    }
    MPI_Status lstats[2];
    MPI_Waitall(2, lsend, lstats);  // κανένα Isend λιστών να μη μείνει ανοιχτό
    double t_back = MPI_Wtime() - t0 - t_ring;

    // ---- Τέλος: sqrt και συλλογή στο rank 0 ----
    for (int64_t a = 0; a < m; a++)
        for (int t = 0; t < K; t++) {
            idx[a * K + t]  = mine[a].i[t];
            dist[a * K + t] = sqrt(mine[a].d[t]);
        }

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

    double t_total = MPI_Wtime() - t0, t_max, comp_max, comm_max, ring_max, back_max;
    MPI_Reduce(&t_total, &t_max,    1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
    MPI_Reduce(&t_ring,  &ring_max, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
    MPI_Reduce(&t_back,  &back_max, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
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
        printf("total %.3f s (ring %.3f s, lists back + merge %.3f s, compute max %.3f s, waiting max %.3f s)\n",
               t_max, ring_max, back_max, comp_max, comm_max);
        printf("gemm max %.3f s, rest of compute (norms + inserts + merges) max %.3f s\n",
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
    free(mine); free(in[0]); free(in[1]); free(delta);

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
    MPI_Type_free(&T);
    MPI_Finalize();
    return 0;
}
