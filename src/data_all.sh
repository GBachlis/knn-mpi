#!/bin/bash -l
#SBATCH --job-name=data_all
#SBATCH --partition=rome
#SBATCH --ntasks=64
#SBATCH --cpus-per-task=2
#SBATCH --mem-per-cpu=1G
#SBATCH --time=00:20:00
#SBATCH --output=%x-%j.out
source /mnt/apps/share/pds-data/sw/env.sh
D=/mnt/apps/share/pds-data
AEM=11297
echo "job $SLURM_JOB_ID on $SLURM_JOB_NODELIST"
export MPIR_CVAR_ASYNC_PROGRESS=1
# Parts 1, 2, 3 one after the other on the same nodes, for a fair comparison
for P in 1 2 3; do echo "=== mnist part$P"; srun ./knn_part$P $D/mnist.mat; done
echo "=== personal part1"; srun ./knn_part1 personal $AEM
echo "=== personal part2"; srun ./knn_part2 personal $AEM -o $SCRATCH/knn-personal-part2-$SLURM_JOB_ID.mat
echo "=== personal part3"; srun ./knn_part3 personal $AEM -o $SCRATCH/knn-personal-part3-$SLURM_JOB_ID.mat
for P in 1 2 3; do echo "=== sift1m part$P"; srun ./knn_part$P $D/sift1m.mat; done
sacct -j $SLURM_JOB_ID -o JobID,NTasks,NNodes,AllocCPUS,Elapsed,State
