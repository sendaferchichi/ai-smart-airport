CFLAGS=-O2 -Wall -pthread
all: rt/airport_rt rt/race
rt/airport_rt: rt/airport_rt.c rt/common.c rt/common.h
	gcc $(CFLAGS) rt/airport_rt.c rt/common.c -o $@ -lm
rt/race: rt/race.c rt/common.c rt/common.h
	gcc $(CFLAGS) rt/race.c rt/common.c -o $@ -lm
clean:
	rm -f rt/airport_rt rt/race
