#!/usr/bin/env bash

if [ $# -eq 0 ]; then
    ./build/bin/unit-tests r=1 & ./build/bin/unit-tests r=2
fi
if [ $# -eq 1 ]; then
    ./build/bin/unit-tests r=1 op=$1 & ./build/bin/unit-tests r=2 op=$1
fi
if [ $# -eq 2 ]; then
    ./build/bin/unit-tests r=1 op=$1 s=$2 & ./build/bin/unit-tests r=2 op=$1 s=$2
fi
if [ $# -eq 3 ]; then
    ./build/bin/unit-tests r=1 op=$1 s=$2 sz=$3 &
    ./build/bin/unit-tests r=2 op=$1 s=$2 sz=$3
fi
