#!/bin/bash -l
#SBATCH --job-name=scale_personal
#SBATCH --partition=rome
#SBATCH --ntasks=64
#SBATCH --cpus-per-task=2
#SBATCH --mem-per-cpu=1G
#SBATCH --time=00:10:00
#SBATCH --output=%x-%j.out
# Κλιμάκωση του Part 1 στο personal: ένα job για κάθε p, με thread on, B = 256.
# Το --ntasks δίνεται από τη γραμμή εντολών και αντικαθιστά το 64 από πάνω:
#   for p in 8 16 32 64; do sbatch --ntasks=$p scale_personal.sh; done
# Ξεχωριστά jobs, ώστε κάθε p να ζητάει μόνο τους πυρήνες που χρησιμοποιεί.
source /mnt/apps/share/pds-data/sw/env.sh
AEM=11297
echo "job $SLURM_JOB_ID on $SLURM_JOB_NODELIST, ntasks $SLURM_NTASKS"

KNN_MODE=both MPIR_CVAR_ASYNC_PROGRESS=1 srun ./knn_part1 personal $AEM

sacct -j $SLURM_JOB_ID -o JobID,NTasks,NNodes,AllocCPUS,Elapsed,State
