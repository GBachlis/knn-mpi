#!/bin/bash -l
#SBATCH -J hidden_personal
#SBATCH -p rome
#SBATCH -A aristotle-users
#SBATCH -N 1
#SBATCH -n 128
#SBATCH --mem-per-cpu=1G
#SBATCH --exclusive
#SBATCH -t 00:30:00
#SBATCH -o ../results/hidden_personal_%j.out
source /mnt/apps/share/pds-data/sw/env.sh
AEM=11297
echo "job $SLURM_JOB_ID on $SLURM_JOB_NODELIST"
# procs cores thread
for r in 1 2 3; do
  for cfg in "64 2 1" "64 2 0" "128 1 0"; do
    set -- $cfg
    export MPIR_CVAR_ASYNC_PROGRESS=$3
    for mode in compute comm both; do
      export KNN_MODE=$mode
      echo "=== run $r p=$1 c=$2 thread=$3 mode=$mode"
      srun -n $1 -c $2 ./knn_part1 personal $AEM
    done
  done
done
