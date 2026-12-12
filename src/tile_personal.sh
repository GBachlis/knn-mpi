#!/bin/bash -l
#SBATCH --job-name=tile_personal
#SBATCH --partition=rome
#SBATCH --ntasks=64
#SBATCH --cpus-per-task=2
#SBATCH --mem-per-cpu=1G
#SBATCH --time=00:15:00
#SBATCH --output=%x-%j.out
# Σάρωση του tile B = 128, 256, 512, 1024, σε 64 x 2 και 128 x 1,
# όλα χωρίς progress thread, στους ίδιους κόμβους.
source /mnt/apps/share/pds-data/sw/env.sh
AEM=11297
echo "job $SLURM_JOB_ID on $SLURM_JOB_NODELIST"
export MPIR_CVAR_ASYNC_PROGRESS=0

for B in 128 256 512 1024; do
    if [ $B = 1024 ]; then prog=./knn_part1; else prog=./knn_part1_t$B; fi
    srun $prog personal $AEM
    srun --ntasks=128 --cpus-per-task=1 $prog personal $AEM
done

sacct -j $SLURM_JOB_ID -o JobID,NTasks,AllocCPUS,Elapsed,MaxRSS,State
