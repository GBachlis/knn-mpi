# Part 1: knn_ring (blocking, MPI_Sendrecv) και knn_part1 (Isend/Irecv).
# Στο Aristotle πρώτα:  source /mnt/apps/share/pds-data/sw/env.sh
#   make && sbatch ring_test.sh
CC     = mpicc
CFLAGS ?= -O3 -Wall
LDLIBS  = -lmatio -lhdf5 -lopenblas -lm

all: knn_ring knn_part1 knn_part1_t256 knn_part1_t128 knn_part1_t512 knn_part2 knn_part3

knn_ring: knn_ring.c knnio.c knnio.h
	$(CC) $(CFLAGS) -o $@ knn_ring.c knnio.c $(LDLIBS)

knn_part1: knn_part1.c knnio.c knnio.h
	$(CC) $(CFLAGS) -o $@ knn_part1.c knnio.c $(LDLIBS)

knn_part1_t256: knn_part1.c knnio.c knnio.h
	$(CC) $(CFLAGS) -DTILE=256 -o $@ knn_part1.c knnio.c $(LDLIBS)

knn_part1_t128: knn_part1.c knnio.c knnio.h
	$(CC) $(CFLAGS) -DTILE=128 -o $@ knn_part1.c knnio.c $(LDLIBS)

knn_part1_t512: knn_part1.c knnio.c knnio.h
	$(CC) $(CFLAGS) -DTILE=512 -o $@ knn_part1.c knnio.c $(LDLIBS)

knn_part2: knn_part2.c knnio.c knnio.h
	$(CC) $(CFLAGS) -o $@ knn_part2.c knnio.c $(LDLIBS)

knn_part3: knn_part3.c knnio.c knnio.h
	$(CC) $(CFLAGS) -o $@ knn_part3.c knnio.c $(LDLIBS)

clean:
	rm -f knn_ring knn_part1 knn_part1_t256 knn_part1_t128 knn_part1_t512 knn_part2 knn_part3
.PHONY: all clean
