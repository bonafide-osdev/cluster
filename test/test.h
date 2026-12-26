//              ---- test.h ----
// this source code (making up part of the CLUSTER engine's test)
// is copyright 2008 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

#ifndef test_h
#define test_h

#include "sys/types.h"
#include "sys/cap.h"

// A test is some steps, that one of the programs does or asks another one to: each of them has
// some numbered places to keep caps in. A numbered message has its number first, and what's in the rest
// of it depends on that
enum step_type {
	step_echo = 1, // nothing (but this message gets there and back, with size bytes of data)
	step_send, // send count messages of up to size bytes to place, numbered from first
	step_expect, // receive those
	step_part, // receive the first 4 bytes of one (from place)
	step_rest, // and the rest of it
	step_fill, // send messages until there's no room. count is how many that was
	step_pair, // make a connection: place and other get its ends
	step_put, // the cap that comes with this goes in place
	step_get, // send back the cap that's in place
	step_give, // send the cap that's in place to other
	step_take, // receive that from other, and put it in place. (If count isn't 0 there are 2, and that's where the second goes)
	step_create, // make a connection for whoever other goes to, and tell them its number there. Ours is place
	step_created, // receive that from other: it's place
	step_close, // destroy place
	step_gone, // wait for its other end to be gone
	step_sleep, // for count ms
	step_ended, // run a program, and wait for it to end: place gets the cap for its process
	step_move, // keep moving this program, or stop if count is 0. Mostly it's to the same machine, which holds all of its
	           // connections, but it goes to the machines with these ids too: first, place and size (0: there isn't one).
	           // When it's stopped it goes back to the first. Then count is how many times it was moved, place is how many of
	           // those were to another machine, and first is how many times it couldn't be
	step_die // stop this program
};

typedef struct step_s {
	u32 type;
	u32 place;
	u32 other;
	u32 first;
	u32 count;
	u32 size;
	u32 ok; // (this is the answer)
	u8 data[];
} step;

#define PLACES 8
#define SIZE_MAX_SENT 16000

typedef struct places_s {
	cap_id cap[PLACES];
} places;

// do.c: do a step. cap is what came with it, and what goes back
void step_do(places *p, step *s, cap_id *cap);

// move.c: do step_move
bool move_start(const u32 machines[3]);
bool move_stop(u32 *moved, u32 *away, u32 *refused);
bool can_move(void); // can this kernel ?

// main.c: end all of our threads, which ends the program
void program_die(void);

// tests.c: returns how many went wrong
#define PARTS 3 // us, and up to 2 on other machines
int tests_run(const cap_id *others, const u32 *machines, size_t count);

#endif
