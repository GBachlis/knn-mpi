// knn_blas.c

// kNN με BLAS, ακόμα σειριακά και χωρίς MPI.

// Η knn_block υπολογίζει τις αποστάσεις ενός block queries Q με ένα block

// υποψηφίων C με ένα cblas_dgemm και ενημερώνει τους k καλύτερους.

// Η knn_naive (ίδια με το knn_serial.c) μένει μόνο για σύγκριση.

//

// Μεταγλώττιση: gcc -O2 -Wall knn_blas.c -o knn_blas -lopenblas -lm

//   (στο Aristotle πρώτα: source /mnt/apps/share/pds-data/sw/env.sh)

// Τρέξιμο:      ./knn_blas            (n = 2000, d = 20)

//               ./knn_blas 4000 784



#include <stdio.h>

#include <stdlib.h>

#include <stdint.h>

#include <math.h>

#include <time.h>

#include <cblas.h>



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



// χρόνος σε δευτερόλεπτα

static double now(void)

{

    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);

    return ts.tv_sec + ts.tv_nsec * 1e-9;

}



// idx = -1 και dist = INFINITY παντού (άδειες λίστες)

static void init_topk(int64_t n, int k, int64_t *idx, double *dist)

{

    for (int64_t q = 0; q < n * k; q++) {

        idx[q]  = -1;

        dist[q] = INFINITY;

    }

}



// sqrt σε όλες τις αποστάσεις, μία φορά στο τέλος

static void sqrt_all(int64_t n, int k, double *dist)

{

    for (int64_t q = 0; q < n * k; q++)

        dist[q] = sqrt(dist[q]);

}



// Συγκρίνει το αποτέλεσμα του BLAS με το naive.

// Επιστρέφει πόσες αποστάσεις διαφέρουν πάνω από 1e-9.

static int64_t compare(const char *name, int64_t n, int k,

                       const int64_t *idx1, const double *dist1,

                       const int64_t *idx2, const double *dist2)

{

    double maxdiff = 0.0;

    int64_t bad = 0, idxdiff = 0;

    for (int64_t q = 0; q < n * k; q++) {

        double diff = fabs(dist1[q] - dist2[q]);

        if (diff > maxdiff)

            maxdiff = diff;

        if (!(diff < 1e-9))   // πιάνει και NaN / INFINITY

            bad++;

        if (idx1[q] != idx2[q])

            idxdiff++;

    }

    printf("%s: max |dist1 - dist2| = %.3e, %lld distances over 1e-9, "

           "%lld indices differ\n",

           name, maxdiff, (long long)bad, (long long)idxdiff);

    return bad;

}



int main(int argc, char **argv)

{

    // n και d από argv, αλλιώς 2000 και 20

    int64_t n = argc > 1 ? atoll(argv[1]) : 2000;

    int64_t d = argc > 2 ? atoll(argv[2]) : 20;

    const int k = 10;

    const int64_t B = 700;   // μέγεθος κομματιού στο τεστ 2

    printf("n = %lld, d = %lld, k = %d\n", (long long)n, (long long)d, k);



    double  *X     = malloc((size_t)(n * d) * sizeof(double));

    int64_t *idx1  = malloc((size_t)(n * k) * sizeof(int64_t));

    double  *dist1 = malloc((size_t)(n * k) * sizeof(double));

    int64_t *idx2  = malloc((size_t)(n * k) * sizeof(int64_t));

    double  *dist2 = malloc((size_t)(n * k) * sizeof(double));

    if (!X || !idx1 || !dist1 || !idx2 || !dist2) {

        fprintf(stderr, "malloc failed\n");

        return 1;

    }



    srand(42);

    for (int64_t q = 0; q < n * d; q++)

        X[q] = rand() / (double)RAND_MAX;



    // σημείο αναφοράς: naive

    double t0 = now();

    knn_naive(X, n, d, k, idx1, dist1);

    double t_naive = now() - t0;



    int64_t bad = 0;



    // Τεστ 1: ένα block, όλα με όλα

    init_topk(n, k, idx2, dist2);

    t0 = now();

    knn_block(X, n, 0, X, n, 0, d, k, idx2, dist2);

    sqrt_all(n, k, dist2);

    double t_blas1 = now() - t0;

    bad += compare("Test 1 (one block)  ", n, k, idx1, dist1, idx2, dist2);



    // Τεστ 2: queries και corpus σε κομμάτια των B (το τελευταίο μικρότερο)

    init_topk(n, k, idx2, dist2);

    t0 = now();

    for (int64_t qf = 0; qf < n; qf += B) {

        int64_t mq = (qf + B <= n) ? B : n - qf;

        for (int64_t cf = 0; cf < n; cf += B) {

            int64_t mc = (cf + B <= n) ? B : n - cf;

            knn_block(&X[qf * d], mq, qf, &X[cf * d], mc, cf, d, k,

                      &idx2[qf * k], &dist2[qf * k]);

        }

    }

    sqrt_all(n, k, dist2);

    double t_blas2 = now() - t0;

    bad += compare("Test 2 (blocks of 700)", n, k, idx1, dist1, idx2, dist2);



    printf("\nTimes: naive %.3f s, BLAS one block %.3f s, BLAS blocks %.3f s\n",

           t_naive, t_blas1, t_blas2);

    printf("Checks: %s\n", bad ? "FAILED" : "OK");



    free(X);

    free(idx1);

    free(dist1);

    free(idx2);

    free(dist2);

    return bad ? 1 : 0;

}

