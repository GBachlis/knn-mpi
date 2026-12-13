#!/bin/bash -l
#SBATCH --job-name=part1_personal
#SBATCH --partition=rome
#SBATCH --ntasks=64
#SBATCH --cpus-per-task=2
#SBATCH --mem-per-cpu=1G
#SBATCH --time=00:10:00
#SBATCH --output=%x-%j.out
# Part 1 στο personal dataset, πάντα στους ίδιους 128 πυρήνες:
#   0. knn_ring (blocking Sendrecv): δεν κρύβει τίποτα, το σημείο αναφοράς
#   1. knn_part1, 64 × 2, με progress thread
#   2. knn_part1, 64 × 2, χωρίς progress thread
#   3. knn_part1, 128 × 1, χωρίς progress thread
# Το output πάει στο $SCRATCH με το job id, ώστε jobs που τρέχουν μαζί να μη γράφουν στο ίδιο αρχείο.
# Το MPIR_CVAR_ASYNC_PROGRESS μπροστά από το srun ισχύει μόνο για εκείνο το srun.
source /mnt/apps/share/pds-data/sw/env.sh
AEM=11297
echo "job $SLURM_JOB_ID on $SLURM_JOB_NODELIST"

MPIR_CVAR_ASYNC_PROGRESS=0 srun ./knn_ring  personal $AEM
MPIR_CVAR_ASYNC_PROGRESS=1 srun ./knn_part1 personal $AEM -o $SCRATCH/knn-personal-$SLURM_JOB_ID.mat
MPIR_CVAR_ASYNC_PROGRESS=0 srun ./knn_part1 personal $AEM
MPIR_CVAR_ASYNC_PROGRESS=0 srun --ntasks=128 --cpus-per-task=1 ./knn_part1 personal $AEM

sacct -j $SLURM_JOB_ID -o JobID,NTasks,AllocCPUS,Elapsed,MaxRSS,State
