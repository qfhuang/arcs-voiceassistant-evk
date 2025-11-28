rm -rf ring/tone.h
rm -rf ring/tone.bin
./cmd/tone_tool ring/
cp ring/tone.h ../../src/tone/tone.h
cp ring/tone.bin ../../res/tone.bin