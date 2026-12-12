// knn_serial.c

// Ο πιο απλός k-NN που μπορούσα να γράψω, σειριακά και χωρίς MPI.

// Δεν τον θέλω για ταχύτητα. Τον κρατάω για να ελέγχω αργότερα αν η γρήγορη

// έκδοση με BLAS βγάζει τα ίδια αποτελέσματα.

//

// Μεταγλώττιση: gcc -O2 -Wall knn_serial.c -o knn_serial -lm

// Τρέξιμο:      ./knn_serial



#include <stdio.h>

#include <stdlib.h>

#include <stdint.h>

#include <math.h>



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



// Ανεξάρτητος έλεγχος ότι οι γείτονες του i είναι όντως οι πιο κοντινοί.

// Δεν χρησιμοποιώ καθόλου την insert_topk, απλώς μετράω με brute force

// πόσα σημεία είναι αυστηρά πιο κοντά από τον k-οστό γείτονα που βρήκα.

// Αν η λίστα είναι σωστή, αυτά είναι το πολύ k-1 (οι υπόλοιποι γείτονες).

// Αν βγουν περισσότερα, κάποιο κοντινό σημείο μου ξέφυγε.

int64_t count_closer(const double *X, int64_t n, int64_t d, int k,

                     const double *dist, int64_t i)

{

    double worst = dist[i * k + k - 1];   // η απόσταση του k-οστού γείτονα

    const double *xi = &X[i * d];

    int64_t closer = 0;



    for (int64_t j = 0; j < n; j++) {

        if (j == i)

            continue;



        // Υπολογίζω την απόσταση ακριβώς με τον ίδιο τρόπο όπως στην knn_naive,

        // ώστε να βγαίνει ίδια μέχρι το τελευταίο bit και η σύγκριση να είναι δίκαιη

        const double *xj = &X[j * d];

        double dd = 0.0;

        for (int64_t t = 0; t < d; t++) {

            double diff = xi[t] - xj[t];

            dd += diff * diff;

        }

        if (sqrt(dd) < worst)

            closer++;

    }

    return closer;

}



int main(void)

{

    // 1. Παράμετροι

    const int64_t n = 2000;

    const int64_t d = 20;

    const int     k = 10;



    // 2. Μνήμη

    double  *X    = malloc((size_t)(n * d) * sizeof(double));

    int64_t *idx  = malloc((size_t)(n * k) * sizeof(int64_t));

    double  *dist = malloc((size_t)(n * k) * sizeof(double));

    if (!X || !idx || !dist) {

        fprintf(stderr, "malloc failed\n");

        return 1;

    }



    // 3. Δεδομένα, με σταθερό seed

    srand(42);

    for (int64_t q = 0; q < n * d; q++)

        X[q] = rand() / (double)RAND_MAX;



    // 4. Αλγόριθμος

    knn_naive(X, n, d, k, idx, dist);



    // 5. Έλεγχοι

    int errors = 0;



    // γείτονες για τρία σημεία, για να τους δω με το μάτι

    int64_t show[3] = {0, 1, n - 1};

    for (int s = 0; s < 3; s++) {

        int64_t i = show[s];

        printf("Point %lld:\n", (long long)i);

        for (int m = 0; m < k; m++)

            printf("  %2d: j = %5lld   dist = %.6f\n",

                   m, (long long)idx[i * k + m], dist[i * k + m]);

    }



    for (int64_t i = 0; i < n; i++) {

        // μορφή της λίστας: όχι ο εαυτός του, όχι -1, αύξουσα σειρά

        for (int m = 0; m < k; m++) {

            int64_t j = idx[i * k + m];

            if (j == i) {

                errors++;

                printf("ERR: point %lld contains itself\n", (long long)i);

            }

            if (j < 0) {

                errors++;

                printf("ERR: point %lld has empty slot %d\n", (long long)i, m);

                continue;   // με j = -1 δεν μπορώ να κάνω τον έλεγχο απόστασης πιο κάτω

            }

            if (m > 0 && dist[i * k + m] < dist[i * k + m - 1]) {

                errors++;

                printf("ERR: point %lld not sorted at %d\n", (long long)i, m);

            }



            // το index συμφωνεί με την απόσταση: ξαναϋπολογίζω ||x_i - x_j||

            double dd = 0.0;

            for (int64_t t = 0; t < d; t++) {

                double diff = X[i * d + t] - X[j * d + t];

                dd += diff * diff;

            }

            if (fabs(sqrt(dd) - dist[i * k + m]) >= 1e-9) {

                errors++;

                printf("ERR: point %lld slot %d: idx %lld has distance %.12f, not %.12f\n",

                       (long long)i, m, (long long)j, sqrt(dd), dist[i * k + m]);

            }

        }



        // κανένα σημείο δεν ξέφυγε (για n = 2000 τον κάνω σε όλα τα σημεία)

        int64_t closer = count_closer(X, n, d, k, dist, i);

        if (closer > k - 1) {

            errors++;

            printf("ERR: point %lld: %lld points closer than its k-th neighbor (max %d)\n",

                   (long long)i, (long long)closer, k - 1);

        }

    }



    printf("\nChecks: %s (%d errors)\n", errors ? "FAILED" : "OK", errors);



    free(X);

    free(idx);

    free(dist);

    return errors ? 1 : 0;

}

