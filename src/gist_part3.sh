#!/bin/bash -l
#SBATCH --job-name=gist_part3
#SBATCH --partition=rome
#SBATCH --ntasks=64
#SBATCH --cpus-per-task=2
#SBATCH --mem-per-cpu=1G
#SBATCH --time=00:20:00
#SBATCH --output=%x-%j.out
source /mnt/apps/share/pds-data/sw/env.sh
D=/mnt/apps/share/pds-data
echo "job $SLURM_JOB_ID on $SLURM_JOB_NODELIST"
export MPIR_CVAR_ASYNC_PROGRESS=1
# gist1m (n = 10^6, d = 960): Part 3 only
echo "=== gist1m part3"; srun ./knn_part3 $D/gist1m.mat
sacct -j $SLURM_JOB_ID -o JobID,NTasks,NNodes,AllocCPUS,Elapsed,State
