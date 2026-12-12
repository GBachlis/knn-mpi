#!/bin/bash -l

#SBATCH --job-name=serial

#SBATCH --partition=batch

#SBATCH --ntasks=1

#SBATCH --mem-per-cpu=1G

#SBATCH --time=00:02:00

#SBATCH --output=%x-%j.out

source /mnt/apps/share/pds-data/sw/env.sh

srun ./knn_serial
