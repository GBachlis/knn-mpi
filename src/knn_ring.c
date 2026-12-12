// knn_ring.c -- Part 1, πρώτη έκδοση: ring με απλό MPI_Sendrecv,

// χωρίς κρυφή επικοινωνία ακόμα.

//

// Κάθε process κρατάει μόνιμα τα δικά του σημεία X (m × d, global first..first+m-1)

// και τα idx/dist τους (m × k). Ένα buffer με υποψήφιους (cur) γυρίζει

// γύρω από τον κύκλο: p βήματα υπολογισμού, p-1 ανταλλαγές.

//

//   srun ./knn_ring /mnt/apps/share/pds-data/mnist.mat [-o out.mat]

//   srun ./knn_ring personal 11297 [-o knn-personal.mat]

//   srun ./knn_ring random 2000 20      (τεστ: σύγκριση με knn_naive)



#include "knnio.h"

#include <mpi.h>

#include <cblas.h>

#include <stdio.h>

#include <stdlib.h>

#include <stdint.h>

#include <string.h>

#include <math.h>



#define K 10      // k γείτονες

#define B 1024    // μέγεθος tile για την knn_block (ο G πιάνει B*B*8 = 8 MB)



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



// Ενημερώνει τους k καλύτερους των queries Q με υποψήφιους από το C.

//   Q: mq σημεία (queries), το πρώτο έχει global index qfirst

//   C: mc σημεία (υποψήφιοι γείτονες), το πρώτο έχει global index cfirst

// Τα idx και dist έχουν k θέσεις για κάθε query (mq * k).

// ΠΡΟΣΟΧΗ: δεν βάζει INFINITY και δεν κάνει sqrt. Αυτά γίνονται μία φορά

// πριν και μία φορά μετά, έξω από αυτήν, γιατί καλείται πολλές φορές

// για τα ίδια queries με διαφορετικά C.

void knn_block(const double *Q, int64_t mq, int64_t qfirst,

               const double *C, int64_t mc, int64_t cfirst,

               int64_t d, int k, int64_t *idx, double *dist)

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

    cblas_dgemm(CblasRowMajor, CblasNoTrans, CblasTrans,

                mq, mc, d, -2.0, Q, d, C, d, 0.0, G, mc);



    // d. τετράγωνα αποστάσεων και ενημέρωση των k καλύτερων

    for (int64_t a = 0; a < mq; a++) {

        for (int64_t b = 0; b < mc; b++) {

            if (cfirst + b == qfirst + a)

                continue;   // είναι ο εαυτός του

            double dd = qn[a] + cn[b] + G[a * mc + b];

            if (dd < 0)

                dd = 0;     // ο τύπος μπορεί να βγάλει μικρό αρνητικό

            insert_topk(&dist[a * k], &idx[a * k], k, dd, cfirst + b);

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



int main(int argc, char **argv)

{

    int provided, rank, p;   // MPI_THREAD_MULTIPLE για το progress thread αργότερα

    MPI_Init_thread(&argc, &argv, MPI_THREAD_MULTIPLE, &provided);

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

    double  *cur  = malloc((size_t)(max_m * d) * sizeof(double));

    double  *next = malloc((size_t)(max_m * d) * sizeof(double));

    int64_t *idx  = malloc((size_t)(m * K) * sizeof(int64_t));

    double  *dist = malloc((size_t)(m * K) * sizeof(double));

    if (!cur || !next || !idx || !dist) {

        fprintf(stderr, "rank %d: malloc failed\n", rank);

        MPI_Abort(MPI_COMM_WORLD, 3);

    }

    for (int64_t q = 0; q < m * K; q++) {

        idx[q]  = -1;

        dist[q] = INFINITY;

    }



    int right = (rank + 1) % p;

    int left  = (rank - 1 + p) % p;



    // ---- Ring ----

    MPI_Barrier(MPI_COMM_WORLD);   // όλοι ξεκινάνε μαζί, χωρίς την ανάγνωση

    double t0 = MPI_Wtime();

    double t_comp = 0, t_comm = 0;



    // βήμα 0: ο buffer είναι αντίγραφο των δικών μου σημείων

    memcpy(cur, X, (size_t)(m * d) * sizeof(double));



    for (int s = 0; s < p; s++) {

        // ποιανού είναι το κομμάτι που κρατάω τώρα

        int     owner  = (rank - s + p) % p;

        int64_t cfirst = share_first(n, p, owner);

        int64_t mc     = share_size(n, p, owner);



        // υπολογισμός με tiling

        double tc = MPI_Wtime();

        for (int64_t qf = 0; qf < m; qf += B) {

            int64_t mq2 = (qf + B <= m) ? B : m - qf;

            for (int64_t cf = 0; cf < mc; cf += B) {

                int64_t mc2 = (cf + B <= mc) ? B : mc - cf;

                knn_block(&X[qf * d], mq2, first + qf,

                          &cur[cf * d], mc2, cfirst + cf,

                          d, K, &idx[qf * K], &dist[qf * K]);

            }

        }

        t_comp += MPI_Wtime() - tc;



        // ανταλλαγή: δεν χρειάζεται μετά τον τελευταίο υπολογισμό

        if (s < p - 1) {

            int     nowner = (rank - (s + 1) + p) % p;   // ποιανού κομμάτι έρχεται

            int64_t mnext  = share_size(n, p, nowner);

            double tm = MPI_Wtime();

            MPI_Sendrecv(cur,  (int)(mc * d),    MPI_DOUBLE, right, 0,

                         next, (int)(mnext * d), MPI_DOUBLE, left,  0,

                         MPI_COMM_WORLD, MPI_STATUS_IGNORE);

            t_comm += MPI_Wtime() - tm;

            double *tmp = cur; cur = next; next = tmp;   // swap

        }

    }



    // ---- Τέλος: sqrt και συλλογή στο rank 0 ----

    for (int64_t q = 0; q < m * K; q++)

        dist[q] = sqrt(dist[q]);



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



    double t_total = MPI_Wtime() - t0, t_max, comp_max, comm_max;

    MPI_Reduce(&t_total, &t_max,    1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);

    MPI_Reduce(&t_comp,  &comp_max, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);

    MPI_Reduce(&t_comm,  &comm_max, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);



    if (rank == 0) {

        const char *job  = getenv("SLURM_JOB_ID");

        const char *step = getenv("SLURM_STEP_ID");

        printf("%s: n = %lld, d = %lld, p = %d, k = %d\n",

               argv[1], (long long)n, (long long)d, p, K);

        printf("total %.3f s (compute max %.3f s, communication max %.3f s)\n",

               t_max, comp_max, comm_max);

        printf("job %s step %s\n", job ? job : "-", step ? step : "-");

        if (provided < MPI_THREAD_MULTIPLE)

            printf("note: MPI gave thread level %d, not MPI_THREAD_MULTIPLE\n", provided);



        // τεστ: σύγκριση με knn_naive σε όλα τα σημεία

        if (is_random) {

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

            printf("vs naive: max |dist1 - dist2| = %.3e, %lld distances over 1e-9, "

                   "%lld indices differ\nChecks: %s\n",

                   maxdiff, (long long)bad, (long long)idxdiff, bad ? "FAILED" : "OK");

            free(idx1); free(dist1);

        }



        if (out && !write_knn(out, n, K, idx_all, dist_all))

            printf("wrote %s\n", out);

        free(counts); free(displs); free(idx_all); free(dist_all);

    }



    free(X); free(Xall); free(cur); free(next); free(idx); free(dist);

    MPI_Finalize();

    return 0;

}

