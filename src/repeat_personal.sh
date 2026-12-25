#!/bin/bash -l
#SBATCH --job-name=repeat_personal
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

# 5 repeats of Parts 1, 2, 3 on personal, same nodes, to see the spread
for r in 1 2 3 4 5; do
    for P in 1 2 3; do
        echo "=== run $r part$P"
        srun ./knn_part$P personal $AEM
    done
done

sacct -j $SLURM_JOB_ID -o JobID,NTasks,NNodes,AllocCPUS,Elapsed,State
