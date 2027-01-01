#!/bin/bash -l
#SBATCH -J shared_part3
#SBATCH -p rome
#SBATCH -A aristotle-users
#SBATCH -N 2
#SBATCH --ntasks-per-node=32
#SBATCH -c 2
#SBATCH --mem-per-cpu=1G
#SBATCH --exclude=cn32,cn43
#SBATCH -t 00:20:00
#SBATCH -o ../results/shared_part3-%j.out
source /mnt/apps/share/pds-data/sw/env.sh
AEM=11297
echo "job $SLURM_JOB_ID on $SLURM_JOB_NODELIST"
# ποιοι άλλοι τρέχουν στα ίδια nodes (απόδειξη ότι είναι κοινόχρηστα)
squeue -w $SLURM_JOB_NODELIST -o "%i %u %C %N"
export MPIR_CVAR_ASYNC_PROGRESS=1
export KNN_MODE=both
for r in 1 2 3 4 5; do
  echo "=== run $r $(date +%T)"
  srun -n 64 -c 2 ./knn_part3 personal $AEM
done
