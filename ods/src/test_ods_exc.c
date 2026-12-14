/*
 * Copyright (c) 2026 Open Grid Computing, Inc. All rights reserved.
 *
 * See the file COPYING at the top of this source tree for the terms
 * of the Copyright.
 */
/*
 * Tests for ods_exc.h. Exits 0 when every test passes.
 */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "ods_exc.h"

static int failures;
static int checks;

#define CHECK(cond) do {						\
	__atomic_add_fetch(&checks, 1, __ATOMIC_RELAXED);		\
	if (!(cond)) {							\
		fprintf(stderr, "%s:%d: CHECK(%s) failed\n",		\
			__FILE__, __LINE__, #cond);			\
		__atomic_add_fetch(&failures, 1, __ATOMIC_RELAXED);	\
	}								\
} while (0)

/* ------------------------------------------------------------------ */

static void test_no_throw(void)
{
	volatile int body = 0, except = 0, finally = 0;

	TRY {
		body = 1;
	} EXCEPT_ANY {
		except = 1;
	} FINALLY {
		finally = 1;
		CHECK(EXC_CODE == 0);
	} END_TRY;
	CHECK(body && !except && finally);
	CHECK(exc_depth() == 0);

	/* EXCEPT and FINALLY are optional */
	body = 0;
	TRY {
		body = 1;
	} END_TRY;
	CHECK(body == 1);
	CHECK(exc_depth() == 0);
}

static void test_catch_first_match(void)
{
	volatile int which = 0, finally = 0, after = 0;

	TRY {
		THROW(EINVAL);
		after = 1;
	} EXCEPT(ENOMEM) {
		which = 1;
	} EXCEPT(EINVAL) {
		which = 2;
		CHECK(EXC_CODE == EINVAL);
	} EXCEPT(EINVAL) {
		which = 3;
	} EXCEPT_ANY {
		which = 4;
	} FINALLY {
		finally = 1;
		CHECK(EXC_CODE == EINVAL);
	} END_TRY;
	CHECK(after == 0);
	CHECK(which == 2);
	CHECK(finally == 1);
	CHECK(exc_depth() == 0);

	which = 0;
	TRY {
		THROW(E2BIG);
	} EXCEPT(ENOMEM) {
		which = 1;
	} EXCEPT_ANY {
		which = 4;
		CHECK(EXC_CODE == E2BIG);
	} END_TRY;
	CHECK(which == 4);
}

static void test_message(void)
{
	volatile int caught = 0;
	TRY {
		THROWF(ENOENT, "schema '%s' not found", "meminfo");
	} EXCEPT(ENOENT) {
		caught = 1;
		CHECK(strcmp(EXC_MSG, "schema 'meminfo' not found") == 0);
		CHECK(strcmp(EXC_INFO->func, "test_message") == 0);
		CHECK(EXC_INFO->line > 0);
	} END_TRY;
	CHECK(caught);

	/* A message longer than EXC_MSG_MAX is truncated, not overrun */
	char big[EXC_MSG_MAX * 2];
	memset(big, 'x', sizeof(big) - 1);
	big[sizeof(big) - 1] = '\0';
	TRY {
		THROWF(EINVAL, "%s", big);
	} EXCEPT_ANY {
		CHECK(strlen(EXC_MSG) == EXC_MSG_MAX - 1);
	} END_TRY;
}

static void thrower(int code)
{
	THROWF(code, "from thrower");
}

static int middle(int code, volatile int *finally)
{
	TRY {
		thrower(code);
	} EXCEPT(ENOMEM) {
		/* handled here */
	} FINALLY {
		*finally += 1;
	} END_TRY;
	return 0;
}

static void test_propagate(void)
{
	volatile int inner_finally = 0, outer = 0;

	/* EINVAL is not caught by middle(): FINALLY runs, then it moves out */
	TRY {
		middle(EINVAL, &inner_finally);
		CHECK(0);
	} EXCEPT(EINVAL) {
		outer = 1;
		CHECK(strcmp(EXC_MSG, "from thrower") == 0);
		CHECK(exc_depth() == 1);
	} END_TRY;
	CHECK(inner_finally == 1);
	CHECK(outer == 1);
	CHECK(exc_depth() == 0);

	/* ENOMEM is caught by middle() and does not reach us */
	outer = 0;
	TRY {
		CHECK(middle(ENOMEM, &inner_finally) == 0);
	} EXCEPT_ANY {
		outer = 1;
	} END_TRY;
	CHECK(inner_finally == 2);
	CHECK(outer == 0);
}

static void test_throw_from_except_and_finally(void)
{
	volatile int finally = 0, outer_code = 0;

	/* A throw from a clause still runs FINALLY, then propagates */
	TRY {
		TRY {
			THROW(EINVAL);
		} EXCEPT(EINVAL) {
			THROW(EPERM);
		} EXCEPT(EPERM) {
			CHECK(0);	/* clauses of the same TRY don't see it */
		} FINALLY {
			finally++;
			CHECK(EXC_CODE == EPERM);
		} END_TRY;
		CHECK(0);
	} EXCEPT_ANY {
		outer_code = EXC_CODE;
	} END_TRY;
	CHECK(finally == 1);
	CHECK(outer_code == EPERM);

	/* A throw from FINALLY replaces the pending exception */
	outer_code = 0;
	TRY {
		TRY {
			THROW(EINVAL);
		} FINALLY {
			finally++;
			THROW(EIO);
		} END_TRY;
	} EXCEPT_ANY {
		outer_code = EXC_CODE;
	} END_TRY;
	CHECK(finally == 2);
	CHECK(outer_code == EIO);
	CHECK(exc_depth() == 0);
}

static void test_rethrow(void)
{
	volatile int inner = 0, finally = 0, outer_code = 0;

	TRY {
		TRY {
			THROWF(ENOSPC, "disk");
		} EXCEPT(ENOSPC) {
			inner = 1;
			RETHROW();
		} FINALLY {
			finally = 1;
		} END_TRY;
	} EXCEPT_ANY {
		outer_code = EXC_CODE;
		CHECK(strcmp(EXC_MSG, "disk") == 0);
	} END_TRY;
	CHECK(inner && finally);
	CHECK(outer_code == ENOSPC);
}

static void test_nested_in_handler(void)
{
	/* A TRY inside a clause keeps its own exception separate */
	volatile int seen = 0;
	TRY {
		THROWF(EINVAL, "outer");
	} EXCEPT(EINVAL) {
		TRY {
			THROWF(ENOMEM, "inner");
		} EXCEPT(ENOMEM) {
			CHECK(strcmp(EXC_MSG, "inner") == 0);
		} END_TRY;
		CHECK(EXC_CODE == EINVAL);
		CHECK(strcmp(EXC_MSG, "outer") == 0);
		seen = 1;
	} END_TRY;
	CHECK(seen);
}

static void test_volatile_locals(void)
{
	volatile int counter = 0;
	volatile char *volatile p = NULL;

	TRY {
		counter = 41;
		p = malloc(16);
		counter++;
		THROW(EINVAL);
	} EXCEPT(EINVAL) {
		CHECK(counter == 42);
		CHECK(p != NULL);
	} FINALLY {
		free((void *)p);
	} END_TRY;
}

/* ------------------------------------------------------------------ */
/* Cleanups */

static int order[8];
static int norder;
static void record(void *arg)
{
	order[norder++] = (int)(intptr_t)arg;
}

static void helper_pushes(void)
{
	/* No TRY here: belongs to the caller's frame */
	exc_cleanup_push(record, (void *)3);
}

static void cleanup_with_try(void *arg)
{
	TRY {
		THROW(EINVAL);
	} EXCEPT_ANY {
		record((void *)9);
	} END_TRY;
}

static void test_cleanups(void)
{
	volatile int caught_saw = 0;

	/* LIFO, and before the EXCEPT clause runs */
	norder = 0;
	TRY {
		exc_cleanup_push(record, (void *)1);
		exc_cleanup_push(record, (void *)2);
		helper_pushes();
		THROW(EINVAL);
	} EXCEPT(EINVAL) {
		caught_saw = norder;
	} END_TRY;
	CHECK(caught_saw == 3);
	CHECK(norder == 3 && order[0] == 3 && order[1] == 2 && order[2] == 1);

	/* Still pushed at the end of a normal body: run once there */
	norder = 0;
	TRY {
		exc_cleanup_push(record, (void *)7);
	} FINALLY {
		CHECK(norder == 1);
	} END_TRY;
	CHECK(norder == 1 && order[0] == 7);

	/* pop(0) drops, pop(1) runs now */
	norder = 0;
	TRY {
		exc_cleanup_push(record, (void *)1);
		exc_cleanup_push(record, (void *)2);
		exc_cleanup_pop(1);
		CHECK(norder == 1 && order[0] == 2);
		exc_cleanup_pop(0);
		THROW(EINVAL);
	} EXCEPT_ANY {
	} END_TRY;
	CHECK(norder == 1);

	/* Cleanups belong to the innermost frame only */
	norder = 0;
	TRY {
		exc_cleanup_push(record, (void *)1);
		TRY {
			exc_cleanup_push(record, (void *)2);
			THROW(EINVAL);
		} EXCEPT_ANY {
			CHECK(norder == 1 && order[0] == 2);
		} END_TRY;
		CHECK(norder == 1);
		THROW(EIO);
	} EXCEPT_ANY {
		CHECK(norder == 2 && order[1] == 1);
	} END_TRY;

	/* A cleanup may use a TRY of its own */
	norder = 0;
	TRY {
		exc_cleanup_push(cleanup_with_try, NULL);
		THROW(EINVAL);
	} EXCEPT_ANY {
		CHECK(EXC_CODE == EINVAL);
	} END_TRY;
	CHECK(norder == 1 && order[0] == 9);
	CHECK(exc_depth() == 0);
}

/* ------------------------------------------------------------------ */
/*
 * The intended use: a deep builder that allocates with exc_*alloc(),
 * frees its partial result on any throw, and an API entry point that
 * turns the exception back into an errno. A fault injector makes the
 * Nth allocation fail, for every N, and the test checks that nothing
 * leaks and nothing is freed twice.
 */
static _Thread_local long alloc_fail_at = -1;	/* -1: never fail */
static _Thread_local long alloc_count;
static _Thread_local long live_blocks;

static void *t_alloc(size_t sz)
{
	if (alloc_fail_at >= 0 && alloc_count++ == alloc_fail_at)
		THROWF(ENOMEM, "injected failure");
	void *p = exc_calloc(1, sz);
	live_blocks++;
	return p;
}

static void t_free(void *p)
{
	if (p) {
		live_blocks--;
		free(p);
	}
}

struct node {
	struct node *left, *right;
	char *name;
};

static void node_free(void *arg)
{
	struct node *n = arg;
	if (!n)
		return;
	node_free(n->left);
	node_free(n->right);
	t_free(n->name);
	t_free(n);
}

/* No TRY at all: relies on the caller's frame */
static struct node *build(int depth)
{
	struct node *n = t_alloc(sizeof(*n));
	exc_cleanup_push(node_free, n);		/* frees children too */
	n->name = t_alloc(16);
	snprintf(n->name, 16, "d%d", depth);
	if (depth > 0) {
		n->left = build(depth - 1);
		n->right = build(depth - 1);
	}
	exc_cleanup_pop(0);			/* n is complete */
	return n;
}

/*
 * The subtrees build() returns are already complete and owned by
 * their parent, so the parent's cleanup frees them on a later throw.
 */
static int api_build(int depth, struct node **out)
{
	volatile int rc = 0;
	struct node *volatile root = NULL;

	TRY {
		root = build(depth);
	} EXCEPT_ANY {
		rc = EXC_CODE;
	} END_TRY;
	*out = root;
	return rc;
}

static void test_enomem_unwind(void)
{
	struct node *root;
	long total, n;

	/* Count the allocations a full build makes */
	alloc_fail_at = -1;
	alloc_count = 0;
	live_blocks = 0;
	CHECK(api_build(4, &root) == 0);
	CHECK(root && strcmp(root->name, "d4") == 0);
	total = live_blocks;
	CHECK(total == 2 * 31);
	node_free(root);
	CHECK(live_blocks == 0);

	for (n = 0; n < total; n++) {
		alloc_fail_at = n;
		alloc_count = 0;
		live_blocks = 0;
		root = (void *)1;
		int rc = api_build(4, &root);
		CHECK(rc == ENOMEM);
		CHECK(root == NULL);
		CHECK(live_blocks == 0);
		CHECK(exc_depth() == 0);
	}
	alloc_fail_at = -1;

	/* A real allocator failure */
	TRY {
		void *p = exc_malloc(SIZE_MAX / 2);
		free(p);
		CHECK(0);
	} EXCEPT(ENOMEM) {
		CHECK(strstr(EXC_MSG, "malloc") != NULL);
	} END_TRY;
}

/* ------------------------------------------------------------------ */
/* Uncaught exceptions and misuse */

static _Thread_local sigjmp_buf uncaught_env;
static _Thread_local int uncaught_code;

static void test_uncaught_handler(const struct exc_info *e)
{
	uncaught_code = e->code;
	siglongjmp(uncaught_env, 1);
}

static void test_uncaught(void)
{
	volatile int finally = 0;
	exc_uncaught_fn_t prev = exc_set_uncaught_handler(test_uncaught_handler);

	uncaught_code = 0;
	if (sigsetjmp(uncaught_env, 0) == 0) {
		TRY {
			THROW(EDOM);
		} EXCEPT(EINVAL) {
			CHECK(0);
		} FINALLY {
			finally = 1;
		} END_TRY;
		CHECK(0);
	}
	CHECK(finally == 1);
	CHECK(uncaught_code == EDOM);
	CHECK(exc_depth() == 0);
	exc_set_uncaught_handler(prev);
}

/* Run fn in a child and report whether it died with SIGABRT */
static int aborts(void (*fn)(void))
{
	fflush(NULL);
	pid_t pid = fork();
	if (pid == 0) {
		/* keep the expected error message out of the test log */
		if (!freopen("/dev/null", "w", stderr))
			_exit(2);
		fn();
		_exit(0);
	}
	int status;
	waitpid(pid, &status, 0);
	return WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT;
}

static int early_return(void)
{
	TRY {
		exc_cleanup_push(record, (void *)5);
		return 1;
	} END_TRY;
	return 0;
}
static void do_break(void)
{
	TRY {
		break;
	} END_TRY;
}
#ifndef NDEBUG
static void do_early_return(void) { early_return(); }
#endif

static void do_default_uncaught(void) { THROW(EINVAL); }

static void throwing_cleanup(void *arg) { THROW(EINVAL); }
static void do_throw_in_cleanup(void)
{
	TRY {
		exc_cleanup_push(throwing_cleanup, NULL);
		THROW(EIO);
	} EXCEPT_ANY {
	} END_TRY;
}

static void do_push_outside(void) { exc_cleanup_push(record, NULL); }

static void test_misuse(void)
{
	CHECK(aborts(do_default_uncaught));
	CHECK(aborts(do_throw_in_cleanup));
	CHECK(aborts(do_push_outside));
#if defined(__GNUC__) || defined(__clang__)
#ifndef NDEBUG
	/* Reported and abort()ed */
	CHECK(aborts(do_early_return));
	CHECK(aborts(do_break));
#else
	/* Frame popped and its cleanups run, so later TRYs still work */
	norder = 0;
	CHECK(early_return() == 1);
	CHECK(norder == 1 && order[0] == 5);
	CHECK(exc_depth() == 0);
	do_break();
	CHECK(exc_depth() == 0);
#endif
#endif
}

/* ------------------------------------------------------------------ */
/*
 * Multithreaded: every thread runs nested TRYs that throw at random
 * depths, across function calls, while also taking a shared mutex and
 * relying on a cleanup to release it. If one thread saw another's
 * frames, or a cleanup were lost, the counts would not add up or the
 * timed lock would expire.
 */
#define NTHREADS	8
#define ITERATIONS	20000

static pthread_mutex_t shared_lock = PTHREAD_MUTEX_INITIALIZER;
static long shared_counter;
static pthread_barrier_t start_barrier;

struct thr {
	pthread_t tid;
	unsigned seed;
	long thrown, caught, finally, unlocked, max_depth_seen;
	int lock_timeouts;
};

static void unlock_shared(void *arg)
{
	struct thr *t = arg;
	t->unlocked++;
	pthread_mutex_unlock(&shared_lock);
}

static void lock_shared(struct thr *t)
{
	struct timespec ts;
	clock_gettime(CLOCK_REALTIME, &ts);
	ts.tv_sec += 5;
	if (pthread_mutex_timedlock(&shared_lock, &ts)) {
		t->lock_timeouts++;
		THROW(ETIMEDOUT);
	}
	exc_cleanup_push(unlock_shared, t);
}

static void recurse(struct thr *t, int depth, int throw_at, int code)
{
	if (exc_depth() > t->max_depth_seen)
		t->max_depth_seen = exc_depth();
	if (depth == throw_at) {
		lock_shared(t);
		shared_counter++;
		t->thrown++;
		THROWF(code, "tid %lu depth %d", (unsigned long)t->tid, depth);
	}
	TRY {
		recurse(t, depth + 1, throw_at, code);
	} EXCEPT(EAGAIN) {
		/* caught at the innermost frame and re-thrown as EINTR */
		THROW(EINTR);
	} FINALLY {
		t->finally++;
	} END_TRY;
}

static void *thread_main(void *arg)
{
	struct thr *t = arg;
	static const int codes[] = { ENOMEM, EINVAL, EAGAIN, EIO };
	int i;

	pthread_barrier_wait(&start_barrier);
	for (i = 0; i < ITERATIONS; i++) {
		int throw_at = rand_r(&t->seed) % 6;
		int code = codes[rand_r(&t->seed) % 4];
		volatile int got = 0;

		TRY {
			recurse(t, 0, throw_at, code);
		} EXCEPT_ANY {
			got = EXC_CODE;
			char expect[64];
			snprintf(expect, sizeof(expect), "tid %lu depth %d",
				 (unsigned long)t->tid, throw_at);
			/* EAGAIN was replaced by EINTR, with no message */
			if (code != EAGAIN && strcmp(EXC_MSG, expect) != 0)
				__atomic_add_fetch(&failures, 1, __ATOMIC_RELAXED);
		} END_TRY;
		if (exc_depth() != 0)
			__atomic_add_fetch(&failures, 1, __ATOMIC_RELAXED);
		if (code == EAGAIN && throw_at > 0) {
			if (got != EINTR)
				__atomic_add_fetch(&failures, 1, __ATOMIC_RELAXED);
		} else if (got != code) {
			__atomic_add_fetch(&failures, 1, __ATOMIC_RELAXED);
		}
		t->caught++;
		/* every frame from depth 0 to throw_at-1 ran FINALLY */
		t->finally -= throw_at;
	}
	return NULL;
}

static void test_threads(void)
{
	struct thr t[NTHREADS];
	int i;

	memset(t, 0, sizeof(t));
	shared_counter = 0;
	pthread_barrier_init(&start_barrier, NULL, NTHREADS);
	for (i = 0; i < NTHREADS; i++) {
		t[i].seed = 1234 + i;
		CHECK(pthread_create(&t[i].tid, NULL, thread_main, &t[i]) == 0);
	}
	for (i = 0; i < NTHREADS; i++)
		pthread_join(t[i].tid, NULL);
	pthread_barrier_destroy(&start_barrier);

	for (i = 0; i < NTHREADS; i++) {
		CHECK(t[i].thrown == ITERATIONS);
		CHECK(t[i].caught == ITERATIONS);
		CHECK(t[i].unlocked == ITERATIONS);
		CHECK(t[i].finally == 0);
		CHECK(t[i].lock_timeouts == 0);
		CHECK(t[i].max_depth_seen <= 6);
	}
	CHECK(shared_counter == (long)NTHREADS * ITERATIONS);
	/* the lock is free again */
	CHECK(pthread_mutex_trylock(&shared_lock) == 0);
	pthread_mutex_unlock(&shared_lock);
}

/* ------------------------------------------------------------------ */

/* With arguments, run only the tests named on the command line */
int main(int argc, char **argv)
{
	static const struct {
		const char *name;
		void (*fn)(void);
	} tests[] = {
		{ "no_throw", test_no_throw },
		{ "catch_first_match", test_catch_first_match },
		{ "message", test_message },
		{ "propagate", test_propagate },
		{ "throw_from_except_and_finally", test_throw_from_except_and_finally },
		{ "rethrow", test_rethrow },
		{ "nested_in_handler", test_nested_in_handler },
		{ "volatile_locals", test_volatile_locals },
		{ "cleanups", test_cleanups },
		{ "enomem_unwind", test_enomem_unwind },
		{ "uncaught", test_uncaught },
		{ "misuse", test_misuse },
		{ "threads", test_threads },
	};
	size_t i;

	for (i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
		int before = failures, a, run = argc < 2;
		for (a = 1; a < argc; a++)
			run |= !strcmp(argv[a], tests[i].name);
		if (!run)
			continue;
		tests[i].fn();
		printf("%-32s %s\n", tests[i].name,
		       failures == before ? "ok" : "FAILED");
	}
	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
