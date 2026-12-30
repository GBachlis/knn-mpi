#!/bin/bash -l
#SBATCH --job-name=shared1
#SBATCH --partition=rome
#SBATCH --account=aristotle-users
#SBATCH --nodes=1
#SBATCH --ntasks=64
#SBATCH --cpus-per-task=1
#SBATCH --mem-per-cpu=1G
#SBATCH --time=00:10:00
#SBATCH --output=../results/shared1_%j.out
source /mnt/apps/share/pds-data/sw/env.sh
export MPIR_CVAR_ASYNC_PROGRESS=0
echo "job $SLURM_JOB_ID on $SLURM_JOB_NODELIST"

for r in 1 2 3 4 5; do
  echo "=== run $r $(date +%T)"
  # πυρήνες: σε χρήση/ελεύθεροι/άλλο/σύνολο
  sinfo -h -N -p rome -n $SLURM_JOB_NODELIST -o "%N %C"
  srun -n 64 -c 1 ./knn_part3 personal 11297
done
