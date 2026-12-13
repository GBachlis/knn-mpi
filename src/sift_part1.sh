#!/bin/bash -l
#SBATCH --job-name=sift_part1
#SBATCH --partition=rome
#SBATCH --ntasks=64
#SBATCH --cpus-per-task=2
#SBATCH --mem-per-cpu=1G
#SBATCH --time=00:15:00
#SBATCH --output=%x-%j.out
# Part 1 στο sift1m (n = 1.000.000, d = 128): 64 × 2, progress thread on, B = 256.
# Μνήμη ανά process: X, cur, next ~16 MB το καθένα. Το rank 0 κρατάει
# επιπλέον ~160 MB για το gather (n × k × 16 bytes).
source /mnt/apps/share/pds-data/sw/env.sh
echo "job $SLURM_JOB_ID on $SLURM_JOB_NODELIST"

KNN_MODE=both MPIR_CVAR_ASYNC_PROGRESS=1 srun ./knn_part1 /mnt/apps/share/pds-data/sift1m.mat

sacct -j $SLURM_JOB_ID -o JobID,NTasks,NNodes,AllocCPUS,Elapsed,State
