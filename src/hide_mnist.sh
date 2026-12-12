#!/bin/bash -l
#SBATCH --job-name=hide_mnist
#SBATCH --partition=rome
#SBATCH --nodes=4
#SBATCH --ntasks-per-node=16
#SBATCH --cpus-per-task=2
#SBATCH --mem-per-cpu=1G
#SBATCH --time=00:10:00
#SBATCH --output=%x-%j.out
# Πόση επικοινωνία κρύβει το Part 1, στο mnist (n = 70000, d = 784).
# 64 processes × 2 πυρήνες, απλωμένα σε 4 κόμβους (16 ανά κόμβο), ώστε κάθε
# βήμα του ring να περνάει από το InfiniBand και όχι μόνο από κοινή μνήμη.
#   step 0: both,    thread on   (η κανονική περίπτωση)
#   step 1: both,    thread off
#   step 2: compute, thread off  (μόνο υπολογισμός)
#   step 3: compute, thread on   (μήπως το thread κοστίζει κι όταν δεν έχει μηνύματα;)
#   step 4: comm,    thread on   (μόνο επικοινωνία)
#   step 5: comm,    thread off
#   step 6: knn_ring (blocking Sendrecv), thread off
#   step 7: both, 128 × 1 (32 ανά κόμβο), thread off
source /mnt/apps/share/pds-data/sw/env.sh
DATA=/mnt/apps/share/pds-data/mnist.mat
echo "job $SLURM_JOB_ID on $SLURM_JOB_NODELIST"

KNN_MODE=both    MPIR_CVAR_ASYNC_PROGRESS=1 srun ./knn_part1 $DATA
KNN_MODE=both    MPIR_CVAR_ASYNC_PROGRESS=0 srun ./knn_part1 $DATA
KNN_MODE=compute MPIR_CVAR_ASYNC_PROGRESS=0 srun ./knn_part1 $DATA
KNN_MODE=compute MPIR_CVAR_ASYNC_PROGRESS=1 srun ./knn_part1 $DATA
KNN_MODE=comm    MPIR_CVAR_ASYNC_PROGRESS=1 srun ./knn_part1 $DATA
KNN_MODE=comm    MPIR_CVAR_ASYNC_PROGRESS=0 srun ./knn_part1 $DATA
MPIR_CVAR_ASYNC_PROGRESS=0 srun ./knn_ring $DATA
KNN_MODE=both    MPIR_CVAR_ASYNC_PROGRESS=0 srun --ntasks=128 --ntasks-per-node=32 --cpus-per-task=1 ./knn_part1 $DATA

sacct -j $SLURM_JOB_ID -o JobID,NTasks,NNodes,AllocCPUS,Elapsed,State
