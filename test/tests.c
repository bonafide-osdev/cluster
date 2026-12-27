//              ---- tests.c ----
// this source code (making up part of the CLUSTER engine's test)
// is copyright 2008 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

#include "stdio.h"
#include "stdlib.h"
#include "string.h"
#include "sys/os.h"

#include "test.h"

static places ours;
static cap_id parts[PARTS]; // (0 is us)
static size_t part_count;
static u32 ids[PARTS]; // which machine each of them is on
static cap_id came; // the cap that came with the last answer

static bool failed; // (then the rest of that test isn't done)
static const char *test_name;

static bool wrong(const char *what, size_t part, const step *s){
	printf("CLUSTERTEST: '%s' has failed: %s (step %u on %u, place %u, from %u)\n", test_name, what, (unsigned)s->type,
		(unsigned)part, (unsigned)s->place, (unsigned)s->first);
	failed = true;
	return false;
}

// Ask for a step to be done, with this cap
static bool start_with(size_t part, step s, cap_id cap){
	if(!failed && !ipc_reply(parts[part], &s, sizeof(s), &cap, (cap.id != 0) ? 1 : 0)){
		wrong("couldn't ask for it", part, &s);
	}
	return !failed;
}

// and wait for the answer, which can be that it didn't work
static step finish_any(size_t part){
	step s = { 0 };
	cap_id from = parts[part];
	came.id = 0;
	if(!failed && ipc_recv(&from, &s, sizeof(s), &came, 1, true) != sizeof(s)){
		wrong("no answer", part, &s);
	}
	return s;
}

// or it can't. Returns what count is in it
static u32 finish(size_t part){
	const step s = finish_any(part);
	if(!failed && !s.ok){
		wrong("it didn't work", part, &s);
	}
	return s.count;
}

static u32 do_with(size_t part, step s, cap_id cap){
	if(failed){
		return 0;
	}
	if(part != 0){
		start_with(part, s, cap);
		return finish(part);
	}
	came = cap;
	step_do(&ours, &s, &came);
	if(!s.ok){
		wrong("it didn't work", part, &s);
	}
	return s.count;
}

#define DO(PART, ...) do_with(PART, (step){ __VA_ARGS__ }, (cap_id){ 0 })
#define START(PART, ...) start_with(PART, (step){ __VA_ARGS__ }, (cap_id){ 0 })

// Move a cap to the same place somewhere else
static void move(size_t from, size_t to, u32 place){
	DO(from, .type = step_get, .place = place);
	do_with(to, (step){ .type = step_put, .place = place }, came);
}

// Do both ends of a connection work ?
static void check_pair(size_t a, u32 place_a, size_t b, u32 place_b){
	DO(a, .type = step_send, .place = place_a, .first = 100, .count = 5, .size = 300);
	DO(b, .type = step_send, .place = place_b, .first = 200, .count = 5, .size = 300);
	DO(b, .type = step_expect, .place = place_b, .first = 100, .count = 5, .size = 300);
	DO(a, .type = step_expect, .place = place_a, .first = 200, .count = 5, .size = 300);
}

static void close_pair(size_t a, u32 place_a, size_t b, u32 place_b){
	DO(a, .type = step_close, .place = place_a);
	DO(b, .type = step_gone, .place = place_b);
	DO(b, .type = step_close, .place = place_b);
}

static void test_echo(void){
	u64 start, end;
	get_time(&start);
	for(int i = 0; i < 100 && !failed; i++){
		DO(1, .type = step_echo);
	}
	get_time(&end);
	printf("CLUSTERTEST: 100 messages there and back took %u ms\n", (unsigned)(end - start) * 10);
}

// The biggest that there can be, both ways
static void test_big(void){
	static union {
		step s;
		u8 space[SIZE_MAX_SENT];
	} m;
	for(size_t size = SIZE_MAX_SENT; size > 1000 && !failed; size -= 1501){
		memset(&m, size, sizeof(m));
		m.s = (step){ .type = step_echo };
		if(ipc_send(parts[1], &m, size, NULL, 0) != size || !m.s.ok || m.space[size - 1] != (u8)size){
			wrong("a big one's wrong", 1, &m.s);
		}
	}
}

// Lots of messages at once: they're all there, in order
static void test_order(void){
	u64 start, end;
	DO(0, .type = step_pair, .place = 0, .other = 1);
	move(0, 1, 1);
	get_time(&start);
	START(1, .type = step_expect, .place = 1, .first = 1, .count = 1000, .size = 2000);
	DO(0, .type = step_send, .place = 0, .first = 1, .count = 1000, .size = 2000);
	finish(1);
	get_time(&end);
	printf("CLUSTERTEST: 1000 messages (1 MB) took %u ms\n", (unsigned)(end - start) * 10);
	START(1, .type = step_send, .place = 1, .first = 5000, .count = 1000, .size = 8);
	DO(0, .type = step_expect, .place = 0, .first = 5000, .count = 1000, .size = 8);
	finish(1);
	close_pair(0, 0, 1, 1);
}

// Only so much can wait, and then there's room again once it's been received
static void test_full(void){
	step fill = { .type = step_fill, .place = 0, .first = 1, .size = 2000 };
	u32 local, sent;
	DO(0, .type = step_pair, .place = 0, .other = 1);
	local = do_with(0, fill, (cap_id){ 0 });
	DO(0, .type = step_expect, .place = 1, .first = 1, .count = local, .size = 2000);
	close_pair(0, 0, 0, 1);
	DO(0, .type = step_pair, .place = 0, .other = 1);
	move(0, 1, 1);
	sent = do_with(0, fill, (cap_id){ 0 });
	if(!failed && sent != local){
		wrong("there's room for a different amount", 0, &fill);
	}
	DO(1, .type = step_expect, .place = 1, .first = 1, .count = sent, .size = 2000);
	DO(0, .type = step_send, .place = 0, .first = 1, .count = sent, .size = 2000);
	DO(1, .type = step_expect, .place = 1, .first = 1, .count = sent, .size = 2000);
	// what's sent can still be received once this end's gone
	DO(0, .type = step_send, .place = 0, .first = 1, .count = sent, .size = 2000);
	DO(0, .type = step_close, .place = 0);
	DO(1, .type = step_expect, .place = 1, .first = 1, .count = sent, .size = 2000);
	DO(1, .type = step_gone, .place = 1);
	DO(1, .type = step_close, .place = 1);
}

// A cap goes there with messages waiting for it, and comes back with some more
static void test_waiting(void){
	DO(0, .type = step_pair, .place = 0, .other = 1);
	DO(0, .type = step_send, .place = 0, .first = 1, .count = 10, .size = 1000);
	DO(0, .type = step_expect, .place = 1, .first = 1, .count = 2, .size = 1000);
	DO(0, .type = step_part, .place = 1, .first = 3);
	move(0, 1, 1);
	DO(0, .type = step_send, .place = 0, .first = 11, .count = 3, .size = 1000);
	DO(1, .type = step_rest, .place = 1, .first = 3, .size = 1000);
	DO(1, .type = step_expect, .place = 1, .first = 4, .count = 3, .size = 1000);
	DO(1, .type = step_part, .place = 1, .first = 7);
	move(1, 0, 1);
	DO(0, .type = step_send, .place = 0, .first = 14, .count = 3, .size = 1000);
	DO(0, .type = step_rest, .place = 1, .first = 7, .size = 1000);
	DO(0, .type = step_expect, .place = 1, .first = 8, .count = 9, .size = 1000);
	check_pair(0, 0, 0, 1);
	close_pair(0, 0, 0, 1);
}

// Caps go over a connection that isn't the one that we ask with, and wait there for a while. Then the
// one that they're waiting for is closed
static void test_give(void){
	DO(0, .type = step_pair, .place = 0, .other = 1);
	move(0, 1, 1);
	DO(0, .type = step_pair, .place = 2, .other = 3);
	DO(0, .type = step_give, .place = 3, .other = 0);
	DO(0, .type = step_send, .place = 2, .first = 1, .count = 3, .size = 50);
	DO(1, .type = step_take, .place = 3, .other = 1);
	DO(1, .type = step_expect, .place = 3, .first = 1, .count = 3, .size = 50);
	DO(1, .type = step_give, .place = 3, .other = 1);
	DO(0, .type = step_take, .place = 3, .other = 0);
	check_pair(0, 2, 0, 3);
	DO(0, .type = step_give, .place = 3, .other = 0);
	DO(1, .type = step_close, .place = 1);
	DO(0, .type = step_gone, .place = 2);
	DO(0, .type = step_gone, .place = 0);
	DO(0, .type = step_close, .place = 0);
	DO(0, .type = step_close, .place = 2);
}

// Caps go there and back once what they're for has gone: whoever has them can still receive what was sent, and then finds that out
static void test_gone(void){
	for(size_t part = 0; part < 2; part++){
		DO(part, .type = step_pair, .place = 0, .other = 1);
		DO(part, .type = step_send, .place = 0, .first = 1, .count = 3, .size = 500);
		DO(part, .type = step_close, .place = 0);
		move(part, !part, 1);
		DO(!part, .type = step_expect, .place = 1, .first = 1, .count = 3, .size = 500);
		DO(!part, .type = step_gone, .place = 1);
		move(!part, part, 1);
		DO(part, .type = step_gone, .place = 1);
		DO(part, .type = step_close, .place = 1);
		DO(part, .type = step_ended, .place = 2);
		DO(part, .type = step_gone, .place = 2);
		move(part, !part, 2);
		DO(!part, .type = step_gone, .place = 2);
		move(!part, part, 2);
		DO(part, .type = step_gone, .place = 2);
		DO(part, .type = step_close, .place = 2);
	}
}

// Both ends of a connection go in one message (from there: DO's only have room for one)
static void test_both(u32 waiting){
	cap_id caps[2];
	step s = { .type = step_take, .ok = waiting };
	DO(0, .type = step_pair, .place = 0, .other = 1);
	move(0, 1, 1);
	DO(0, .type = step_pair, .place = 2, .other = 3);
	if(waiting > 0){
		DO(0, .type = step_send, .place = 2, .first = 1, .count = waiting, .size = 700);
		DO(0, .type = step_send, .place = 3, .first = 50, .count = waiting, .size = 700);
	}
	caps[0] = ours.cap[2];
	caps[1] = ours.cap[3];
	if(!failed && !ipc_reply(ours.cap[0], &s, sizeof(s), caps, 2)){
		wrong("couldn't send both", 0, &s);
	}
	DO(1, .type = step_take, .place = 2, .other = 1, .count = 3);
	if(waiting > 0){
		DO(1, .type = step_expect, .place = 3, .first = 1, .count = waiting, .size = 700);
		DO(1, .type = step_expect, .place = 2, .first = 50, .count = waiting, .size = 700);
	}
	check_pair(1, 2, 1, 3);
	close_pair(1, 3, 1, 2);
	close_pair(0, 0, 1, 1);
}

// create_cap makes one end of a connection there
static void test_create(void){
	DO(0, .type = step_pair, .place = 0, .other = 1);
	move(0, 1, 1);
	for(int i = 0; i < 5 && !failed; i++){
		DO(0, .type = step_create, .place = 2, .other = 0);
		DO(1, .type = step_created, .place = 2, .other = 1);
		check_pair(0, 2, 1, 2);
		close_pair(1, 2, 0, 2);
	}
	// (the program that asks finds out if it can't be done)
	DO(1, .type = step_close, .place = 1);
	DO(0, .type = step_gone, .place = 0);
	cap_id caps[2];
	if(!failed && create_cap(ours.cap[0], caps)){
		wrong("made a cap for nobody", 0, &(step){ .type = step_create });
	}
	DO(0, .type = step_close, .place = 0);
}

// The two ends of a connection change places, at about the same time
static void test_swap(void){
	for(u32 i = 0; i < 40 && !failed; i++){
		DO(0, .type = step_pair, .place = 0, .other = 1);
		move(0, 1, 1);
		DO(0, .type = step_send, .place = 0, .first = 1, .count = 3, .size = 100);
		DO(1, .type = step_send, .place = 1, .first = 1, .count = 3, .size = 100);
		START(1, .type = step_get, .place = 1);
		for(volatile u32 wait = 0; wait < i * i * 20000; wait++) ;
		start_with(1, (step){ .type = step_put, .place = 0 }, ours.cap[0]);
		finish(1);
		ours.cap[1] = came;
		finish(1);
		DO(0, .type = step_expect, .place = 1, .first = 1, .count = 3, .size = 100);
		DO(1, .type = step_expect, .place = 0, .first = 1, .count = 3, .size = 100);
		check_pair(0, 1, 1, 0);
		close_pair(i % 2, !(i % 2), !(i % 2), i % 2);
	}
}

// One of the ends goes there when a message with a cap in it could be on its way here
static void test_meet(void){
	u32 before = 0;
	for(u32 i = 0; i < 40 && !failed; i++){
		DO(0, .type = step_pair, .place = 0, .other = 1);
		move(0, 1, 1);
		DO(1, .type = step_pair, .place = 2, .other = 3);
		DO(1, .type = step_send, .place = 2, .first = 1, .count = 2, .size = 100);
		START(1, .type = step_give, .place = 3, .other = 1);
		for(volatile u32 wait = 0; wait < i * i * 20000; wait++) ;
		start_with(1, (step){ .type = step_put, .place = 0 }, ours.cap[0]);
		finish(1);
		if(finish_any(1).ok){
			before++;
			DO(1, .type = step_take, .place = 3, .other = 0);
			DO(1, .type = step_expect, .place = 3, .first = 1, .count = 2, .size = 100);
			check_pair(1, 2, 1, 3);
			close_pair(1, 2, 1, 3);
			close_pair(1, 0, 1, 1);
		}else{ // (it was here already, and then it has to be received before that end can go)
			DO(0, .type = step_take, .place = 3, .other = 0);
			DO(0, .type = step_expect, .place = 3, .first = 1, .count = 2, .size = 100);
			check_pair(1, 2, 0, 3);
			close_pair(1, 2, 0, 3);
			close_pair(0, 0, 1, 1);
		}
	}
	printf("CLUSTERTEST: %u of 40 ends went before the message came\n", (unsigned)before);
}

// Lots of connections come and go. (More than fit in a page of the table that they're in)
static void test_many(void){
	for(int i = 0; i < 300 && !failed; i++){
		DO(0, .type = step_pair, .place = 0, .other = 1);
		move(0, 1, 1);
		if(i % 3 == 0){
			DO(0, .type = step_send, .place = 0, .first = i, .count = 1, .size = 20);
			DO(1, .type = step_expect, .place = 1, .first = i, .count = 1, .size = 20);
		}
		if(i % 2 == 0){
			close_pair(0, 0, 1, 1);
		}else{
			close_pair(1, 1, 0, 0);
		}
	}
}

// With 3 machines: we pass on what the other two say to each other
static void test_three(void){
	DO(0, .type = step_pair, .place = 0, .other = 1);
	DO(0, .type = step_send, .place = 0, .first = 1, .count = 4, .size = 900);
	move(0, 1, 1);
	DO(1, .type = step_expect, .place = 1, .first = 1, .count = 1, .size = 900);
	move(0, 2, 0);
	DO(2, .type = step_send, .place = 0, .first = 5, .count = 4, .size = 900);
	DO(1, .type = step_expect, .place = 1, .first = 2, .count = 7, .size = 900);
	START(1, .type = step_expect, .place = 1, .first = 1, .count = 300, .size = 1000);
	DO(2, .type = step_send, .place = 0, .first = 1, .count = 300, .size = 1000);
	finish(1);
	// they send each other caps, with ends on each of the machines
	DO(1, .type = step_pair, .place = 2, .other = 3);
	DO(1, .type = step_send, .place = 2, .first = 1, .count = 3, .size = 60);
	DO(1, .type = step_give, .place = 3, .other = 1);
	DO(2, .type = step_take, .place = 3, .other = 0);
	DO(2, .type = step_expect, .place = 3, .first = 1, .count = 3, .size = 60);
	check_pair(1, 2, 2, 3);
	DO(2, .type = step_give, .place = 3, .other = 0); // (and back)
	DO(1, .type = step_take, .place = 3, .other = 1);
	check_pair(1, 2, 1, 3);
	close_pair(1, 2, 1, 3);
	DO(2, .type = step_create, .place = 4, .other = 0);
	DO(1, .type = step_created, .place = 4, .other = 1);
	check_pair(1, 4, 2, 4);
	close_pair(2, 4, 1, 4);
	// one of the ends comes back here, and then goes to where the other one is
	move(2, 0, 0);
	check_pair(0, 0, 1, 1);
	move(0, 1, 0);
	check_pair(1, 0, 1, 1);
	close_pair(1, 0, 1, 1);
}

// The program there ends
static void test_die(void){
	DO(0, .type = step_pair, .place = 0, .other = 1);
	DO(0, .type = step_pair, .place = 2, .other = 3);
	move(0, 1, 1);
	move(0, 1, 3);
	START(1, .type = step_die);
	DO(0, .type = step_gone, .place = 0);
	DO(0, .type = step_gone, .place = 2);
	step s = { .type = step_echo };
	if(!failed && ipc_send(parts[1], &s, sizeof(s), NULL, 0) != 0){
		wrong("it's still there", 1, &s);
	}
	DO(0, .type = step_close, .place = 0);
	DO(0, .type = step_close, .place = 2);
}

static int run(const char *name, void (*test)(void)){
	failed = false;
	test_name = name;
	test();
	if(!failed){
		printf("CLUSTERTEST: %s: ok\n", name);
	}
	return failed;
}

static void test_both_empty(void){
	test_both(0);
}

static void test_both_waiting(void){
	test_both(3);
}

static const struct {
	const char *name;
	void (*test)(void);
	size_t parts; // how many machines it needs
} tests[] = {
	{ "there and back", test_echo, 2 },
	{ "big messages", test_big, 2 },
	{ "order", test_order, 2 },
	{ "no room", test_full, 2 },
	{ "a cap with messages waiting", test_waiting, 2 },
	{ "caps in messages", test_give, 2 },
	{ "caps for what's gone", test_gone, 2 },
	{ "both ends", test_both_empty, 2 },
	{ "both ends, with messages waiting", test_both_waiting, 2 },
	{ "create_cap", test_create, 2 },
	{ "swapping ends", test_swap, 2 },
	{ "a cap meeting a message", test_meet, 2 },
	{ "many connections", test_many, 2 },
	{ "three machines", test_three, 3 },
};

static int run_all(void){
	int wrong_count = 0;
	for(size_t i = 0; i < sizeof(tests) / sizeof(*tests); i++){
		if(part_count >= tests[i].parts){
			wrong_count += run(tests[i].name, tests[i].test);
		}
	}
	return wrong_count;
}

// The programs are all being moved, at any time
static int run_moving(void){
	int wrong_count = 0;
	failed = false;
	test_name = "moving";
	for(size_t i = 0; i < part_count; i++){
		DO(i, .type = step_move, .count = 1, .first = ids[i], .place = ids[(i + 1) % PARTS], .size = ids[(i + 2) % PARTS]);
	}
	wrong_count += failed ? 1 : run_all();
	failed = false;
	test_name = "moving";
	bool any_failed = false;
	for(size_t i = 0; i < part_count; i++){
		step s = { .type = step_move };
		failed = false; // (the others have to stop too)
		if(i == 0){
			step_do(&ours, &s, &came);
		}else if(start_with(i, s, (cap_id){ 0 })){
			s = finish_any(i);
		}
		printf("CLUSTERTEST: part %u was moved %u times (%u to another machine), and couldn't be %u times\n",
			(unsigned)i, (unsigned)s.count, (unsigned)s.place, (unsigned)s.first);
		if(!s.ok || s.count == 0 || s.place == 0){
			wrong("it wasn't moved", i, &s);
		}
		any_failed = any_failed || failed;
	}
	return wrong_count + any_failed;
}

int tests_run(const cap_id *others, const u32 *machines, size_t count){
	part_count = 1;
	ids[0] = machines[0];
	for(size_t i = 0; i < count && part_count < PARTS; i++){
		ids[part_count] = machines[i + 1];
		parts[part_count++] = others[i];
	}
	int wrong_count = run_all();
	if(can_move()){
		printf("CLUSTERTEST: again, while they're all being moved\n");
		wrong_count += run_moving();
	}
	return wrong_count + run("the other program ending", test_die);
}
