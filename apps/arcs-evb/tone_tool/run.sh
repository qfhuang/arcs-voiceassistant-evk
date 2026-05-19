#!/bin/sh
set -e

rm -f ring/tone.h
rm -f ring/tone.bin
./cmd/tone_tool ring/
