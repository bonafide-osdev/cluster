//              ---- move.c ----
// this source code (making up part of the CLUSTER engine's test)
// is copyright 2026 Scott Parlane
// SPDX-License-Identifier: GPL-3.0-only

// Keep moving this program, whatever its other threads are doing

#include "stdio.h"
#include "stdlib.h"
#include "sys/os.h"
#include "extra/threads.h"

#include "test.h"

#define US ((cap_id){ 0 })
#define HERE 0
#define NOBODY 0xFFFFFFF0 // (no machine has this number)

static volatile bool moving, stopped = true;
static u32 moves, not_moves, others; // (others: for any other reason than that something was busy)
static u32 machines[3]; // (the first is ours)
static u32 away; // how many of the moves were to another machine
static u32 slowest; // the longest that one took (or that it took to say no), in 100ths of a second

#define ENOUGH 6000 // how much longer to try, if none have been to another machine, and to get back to ours (the same)

bool can_move(void){
	return process_move(US, NOBODY) == MOVE_NO_MACHINE;
}

static bool move(u32 machine){
	u64 start, end;
	get_time(&start);
	const u32 got = process_move(US, machine);
	get_time(&end);
	if(end - start > slowest){
		slowest = end - start;
	}
	if(got == MOVE_DONE){
		moves++;
	}else if(got == MOVE_BUSY || got == MOVE_SILENT){
		not_moves++;
	}else{
		printf("CLUSTERTEST: moving to machine %08x said %u\n", (unsigned)machine, (unsigned)got);
		others++;
	}
	return got == MOVE_DONE;
}

static void keep_moving(void *unused){
	(void)unused;
	u32 at = 0;
	u64 asked = 0, now = 0; // when it was asked to stop
	// (some take seconds to fail if messages are lost, so there could have been only a few, all to here)
	while(moving || (away == 0 && now - asked < ENOUGH)){
		get_time(&now);
		if(moving){
			asked = now;
		}
		// (that takes a second or two, so it isn't done as often)
		const u32 to = (rand() % 3 == 0) ? (u32)rand() % 3 : at;
		if(to == at || machines[to] == 0){
			move(HERE);
		}else if(move(machines[to])){
			at = to;
			away++;
		}
		thread_sleep(rand() % 8 * 10);
	}
	// (the others could still be moving, which can make this busy for seconds at a time)
	for(get_time(&asked), now = asked; at != 0 && now - asked < ENOUGH; get_time(&now)){
		if(move(machines[0])){
			at = 0;
		}
		thread_sleep(rand() % 8 * 10);
	}
	if(at != 0){
		printf("CLUSTERTEST: it couldn't get back to its own machine\n");
		others++;
	}
	stopped = true;
}

bool move_start(const u32 ids[3]){
	if(!stopped){
		return false;
	}
	for(int i = 0; i < 3; i++){
		machines[i] = ids[i];
	}
	moves = away = not_moves = others = slowest = 0;
	srand(ids[0]); // (so that they don't all do the same)
	moving = true;
	stopped = false;
	stopped = (create_thread(keep_moving, NULL, 0x4000).id == 0);
	return !stopped;
}

bool move_stop(u32 *moved, u32 *to_others, u32 *refused){
	moving = false;
	while(!stopped){
		thread_sleep(10);
	}
	printf("CLUSTERTEST: the slowest move took %u ms\n", (unsigned)slowest * 10);
	*moved = moves;
	*to_others = away;
	*refused = not_moves;
	return others == 0;
}
