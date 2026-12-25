#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <matio.h>

// Διαβάζω έναν πίνακα double από το αρχείο. Γράφω και τις διαστάσεις του.
static double *read_var(const char *file, const char *name, size_t *rows, size_t *cols)
{
    mat_t *f = Mat_Open(file, MAT_ACC_RDONLY);
    if (!f) {
        fprintf(stderr, "cannot open %s\n", file);
        exit(1);
    }
    matvar_t *v = Mat_VarRead(f, name);
    if (!v || v->rank != 2 || v->class_type != MAT_C_DOUBLE) {
        fprintf(stderr, "%s: no double matrix '%s'\n", file, name);
        exit(1);
    }
    *rows = v->dims[0];
    *cols = v->dims[1];
    size_t len = *rows * *cols;
    double *x = malloc(len * sizeof(double));
    if (!x) {
        fprintf(stderr, "out of memory\n");
        exit(1);
    }
    for (size_t q = 0; q < len; q++)
        x[q] = ((double *)v->data)[q];
    Mat_VarFree(v);
    Mat_Close(f);
    return x;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: %s a.mat b.mat\n", argv[0]);
        return 1;
    }

    size_t n1, k1, n2, k2, n3, k3, n4, k4;
    double *ia = read_var(argv[1], "idx",  &n1, &k1);
    double *da = read_var(argv[1], "dist", &n2, &k2);
    double *ib = read_var(argv[2], "idx",  &n3, &k3);
    double *db = read_var(argv[2], "dist", &n4, &k4);

    if (n1 != n3 || k1 != k3 || n2 != n4 || k2 != k4 || n1 != n2 || k1 != k2) {
        fprintf(stderr, "sizes differ: %zu x %zu vs %zu x %zu\n", n1, k1, n3, k3);
        return 1;
    }
    size_t len = n1 * k1;
    printf("n = %zu, k = %zu\n", n1, k1);

    double max_dist = 0, max_dist_where_idx_differ = 0;
    size_t idx_differ = 0, bad = 0;
    for (size_t q = 0; q < len; q++) {
        double diff = fabs(da[q] - db[q]);
        if (diff > max_dist)
            max_dist = diff;
        if (!(diff < 1e-9))
            bad++;
        if (ia[q] != ib[q]) {
            idx_differ++;
            if (diff > max_dist_where_idx_differ)
                max_dist_where_idx_differ = diff;
        }
    }

    printf("max |dist diff|            %.3e\n", max_dist);
    printf("distances over 1e-9        %zu\n", bad);
    printf("different idx              %zu of %zu\n", idx_differ, len);
    if (idx_differ)
        printf("max |dist diff| there      %.3e  (small = ties, not errors)\n",
               max_dist_where_idx_differ);
    printf("Result: %s\n", bad ? "DIFFERENT" : "SAME");

    free(ia); free(da); free(ib); free(db);
    return bad ? 1 : 0;
}
