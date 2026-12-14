#!/bin/bash -l
#SBATCH --job-name=part2_data
#SBATCH --partition=rome
#SBATCH --ntasks=64
#SBATCH --cpus-per-task=2
#SBATCH --mem-per-cpu=1G
#SBATCH --time=00:15:00
#SBATCH --output=%x-%j.out
source /mnt/apps/share/pds-data/sw/env.sh
D=/mnt/apps/share/pds-data
AEM=11297
echo "job $SLURM_JOB_ID on $SLURM_JOB_NODELIST"
export MPIR_CVAR_ASYNC_PROGRESS=1

# Part 1 and Part 2 one after the other on the same nodes, for a fair comparison
echo "=== mnist part1";    srun ./knn_part1 $D/mnist.mat
echo "=== mnist part2";    srun ./knn_part2 $D/mnist.mat
echo "=== personal part1"; srun ./knn_part1 personal $AEM
echo "=== personal part2"; srun ./knn_part2 personal $AEM -o $SCRATCH/knn-personal-part2-$SLURM_JOB_ID.mat
echo "=== sift1m part1";   srun ./knn_part1 $D/sift1m.mat
echo "=== sift1m part2";   srun ./knn_part2 $D/sift1m.mat

sacct -j $SLURM_JOB_ID -o JobID,NTasks,NNodes,AllocCPUS,Elapsed,State
