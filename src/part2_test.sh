#!/bin/bash -l
#SBATCH --job-name=part2_test
#SBATCH --partition=batch
#SBATCH --ntasks=5
#SBATCH --mem-per-cpu=1G
#SBATCH --time=00:05:00
#SBATCH --output=%x-%j.out
source /mnt/apps/share/pds-data/sw/env.sh
echo "job $SLURM_JOB_ID on $SLURM_JOB_NODELIST"

for p in 1 2 3 4 5; do
    echo "=== p = $p"
    srun --ntasks=$p ./knn_part2 random 3001 50
done
