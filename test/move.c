//              ---- move.c ----
// this source code (making up part of the CLUSTER engine's test)
// is copyright 2008 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

// Keep moving this program

#include "stdlib.h"
#include "sys/os.h"
#include "extra/threads.h"

#include "test.h"

#define US ((cap_id){ 0 })
#define HERE 0
#define NOBODY 0xFFFFFFF0 // (no machine has this number)

static volatile bool moving, stopped = true;
static u32 moves, not_moves, others; // (others: for any other reason than that something was busy)

bool can_move(void){
	return process_move(US, NOBODY) == MOVE_NO_MACHINE;
}

static void keep_moving(void *unused){
	(void)unused;
	while(moving){
		const u32 got = process_move(US, HERE);
		if(got == MOVE_DONE){
			moves++;
		}else if(got == MOVE_BUSY || got == MOVE_SILENT){
			not_moves++;
		}else{
			others++;
		}
		thread_sleep(rand() % 8 * 10);
	}
	stopped = true;
}

bool move_start(void){
	if(!stopped){
		return false;
	}
	moves = not_moves = others = 0;
	moving = true;
	stopped = false;
	stopped = (create_thread(keep_moving, NULL, 0x4000).id == 0);
	return !stopped;
}

bool move_stop(u32 *moved, u32 *refused){
	moving = false;
	while(!stopped){
		thread_sleep(10);
	}
	*moved = moves;
	*refused = not_moves;
	return others == 0;
}
