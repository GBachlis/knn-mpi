#!/bin/bash -l
#SBATCH --job-name=part3_personal
#SBATCH --partition=rome
#SBATCH --ntasks=64
#SBATCH --cpus-per-task=2
#SBATCH --mem-per-cpu=1G
#SBATCH --time=00:10:00
#SBATCH --output=%x-%j.out
source /mnt/apps/share/pds-data/sw/env.sh
AEM=11297
echo "job $SLURM_JOB_ID on $SLURM_JOB_NODELIST"
export MPIR_CVAR_ASYNC_PROGRESS=1

srun ./knn_part3 personal $AEM -o $SCRATCH/knn-personal-part3-$SLURM_JOB_ID.mat

sacct -j $SLURM_JOB_ID -o JobID,NTasks,NNodes,AllocCPUS,Elapsed,State
