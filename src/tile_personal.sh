#!/bin/bash -l
#SBATCH --job-name=tile_personal
#SBATCH --partition=rome
#SBATCH --ntasks=64
#SBATCH --cpus-per-task=2
#SBATCH --mem-per-cpu=1G
#SBATCH --time=00:15:00
#SBATCH --output=%x-%j.out
# Μέγεθος tile B: {1024, 256} x {64 x 2, 128 x 1}, όλα χωρίς progress thread,
# στους ίδιους κόμβους για δίκαιη σύγκριση.
source /mnt/apps/share/pds-data/sw/env.sh
AEM=11297
echo "job $SLURM_JOB_ID on $SLURM_JOB_NODELIST"

MPIR_CVAR_ASYNC_PROGRESS=0 srun ./knn_part1 personal $AEM
MPIR_CVAR_ASYNC_PROGRESS=0 srun --ntasks=128 --cpus-per-task=1 ./knn_part1 personal $AEM
MPIR_CVAR_ASYNC_PROGRESS=0 srun ./knn_part1_t256 personal $AEM
MPIR_CVAR_ASYNC_PROGRESS=0 srun --ntasks=128 --cpus-per-task=1 ./knn_part1_t256 personal $AEM

sacct -j $SLURM_JOB_ID -o JobID,NTasks,AllocCPUS,Elapsed,MaxRSS,State
