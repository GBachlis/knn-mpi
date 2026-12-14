#!/bin/bash -l
#SBATCH --job-name=part2_mnist
#SBATCH --partition=rome
#SBATCH --ntasks=128
#SBATCH --cpus-per-task=1
#SBATCH --mem-per-cpu=1G
#SBATCH --time=00:05:00
#SBATCH --output=%x-%j.out
source /mnt/apps/share/pds-data/sw/env.sh
echo "job $SLURM_JOB_ID on $SLURM_JOB_NODELIST"
export MPIR_CVAR_ASYNC_PROGRESS=0
srun ./knn_part1 /mnt/apps/share/pds-data/mnist.mat
srun ./knn_part2 /mnt/apps/share/pds-data/mnist.mat
