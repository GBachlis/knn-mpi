#!/bin/bash -l
#SBATCH --job-name=ring_test
#SBATCH --partition=batch
#SBATCH --ntasks=4
#SBATCH --mem-per-cpu=1G
#SBATCH --time=00:05:00
#SBATCH --output=%x-%j.out
# Τεστ ορθότητας: 2000 τυχαία σημεία σε 1, 3 και 4 processes, σύγκριση με knn_naive.
source /mnt/apps/share/pds-data/sw/env.sh
srun --ntasks=1 ./knn_ring random 2000 20
srun --ntasks=3 ./knn_ring random 2000 20
srun --ntasks=4 ./knn_ring random 2000 20
srun --ntasks=3 ./knn_ring random 3001 50
srun --ntasks=1 ./knn_part1 random 2000 20
srun --ntasks=3 ./knn_part1 random 2000 20
srun --ntasks=4 ./knn_part1 random 2000 20
srun --ntasks=3 ./knn_part1 random 3001 50

