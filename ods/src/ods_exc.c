/*
 * Copyright (c) 2026 Open Grid Computing, Inc. All rights reserved.
 *
 * See the file COPYING at the top of this source tree for the terms
 * of the Copyright.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ods_exc.h"

/* Innermost TRY frame of this thread */
static _Thread_local exc_frame_t exc_top;
/*
 * The frame whose cleanups are running. A throw that would land in it
 * would leave the cleanup function, which is a bug. A cleanup may
 * still use a TRY of its own inside.
 */
static _Thread_local exc_frame_t exc_cleaning;
/* Where an exception lives when no frame is there to hold it */
static _Thread_local struct exc_info exc_uncaught_info;

static void exc_default_uncaught(const struct exc_info *e)
{
	fprintf(stderr, "Uncaught exception %d (%s) thrown at %s:%d in %s()%s%s\n",
		e->code, strerror(e->code), e->file, e->line, e->func,
		e->msg[0] ? ": " : "", e->msg);
	abort();
}

static exc_uncaught_fn_t exc_uncaught = exc_default_uncaught;

exc_uncaught_fn_t exc_set_uncaught_handler(exc_uncaught_fn_t fn)
{
	if (!fn)
		fn = exc_default_uncaught;
	return __atomic_exchange_n(&exc_uncaught, fn, __ATOMIC_ACQ_REL);
}

static void __attribute__((noreturn)) exc_bug(const char *what, const char *file, int line)
{
	fprintf(stderr, "exception API misuse: %s (TRY at %s:%d)\n",
		what, file ? file : "?", line);
	abort();
}

exc_frame_t exc__push(exc_frame_t f, const char *file, int line)
{
	f->prev = exc_top;
	f->stage = EXC_STAGE_BEGIN;
	f->jumped = 0;
	f->pending = 0;
	f->caught = 0;
	f->ncleanup = 0;
	f->file = file;
	f->line = line;
	f->exc.code = 0;
	f->exc.file = NULL;
	f->exc.line = 0;
	f->exc.func = NULL;
	f->exc.msg[0] = '\0';
	exc_top = f;
	return f;
}

int exc_depth(void)
{
	int depth = 0;
	exc_frame_t f;
	for (f = exc_top; f; f = f->prev)
		depth++;
	return depth;
}

static void exc_call_cleanup(exc_frame_t f, struct exc_cleanup c)
{
	exc_frame_t saved = exc_cleaning;
	exc_cleaning = f;
	c.fn(c.arg);
	exc_cleaning = saved;
}

static void exc_run_cleanups(exc_frame_t f)
{
	while (f->ncleanup > 0) {
		f->ncleanup--;
		exc_call_cleanup(f, f->cleanup[f->ncleanup]);
	}
}

/*
 * Deliver the exception now in f->exc to f: move f on to the stage
 * that runs next and jump back into its TRY loop.
 */
static void __attribute__((noreturn)) exc_raise(exc_frame_t f)
{
	switch (f->stage) {
	case EXC_STAGE_BEGIN:
	case EXC_STAGE_TRY:
		f->stage = EXC_STAGE_EXCEPT;	/* look for a clause */
		break;
	case EXC_STAGE_EXCEPT:
		f->stage = EXC_STAGE_FINALLY;	/* thrown by a clause */
		break;
	case EXC_STAGE_FINALLY:
		f->stage = EXC_STAGE_END;	/* thrown by FINALLY */
		break;
	case EXC_STAGE_END:
		exc_bug("throw to a finished frame", f->file, f->line);
	}
	f->pending = 1;
	f->caught = 0;
	f->jumped = 1;
	longjmp(f->env, 1);
}

/* Deliver *e to the innermost frame, or to the uncaught handler */
static void __attribute__((noreturn)) exc_deliver(const struct exc_info *e)
{
	exc_frame_t f = exc_top;

	if (f && f == exc_cleaning)
		exc_bug("throw out of a cleanup function", e->file, e->line);
	if (!f) {
		if (e != &exc_uncaught_info)
			exc_uncaught_info = *e;
		__atomic_load_n(&exc_uncaught, __ATOMIC_ACQUIRE)(&exc_uncaught_info);
		abort();	/* the handler must not return */
	}
	if (e != &f->exc)
		f->exc = *e;
	exc_raise(f);
}

void exc_throw_at(int code, const char *file, int line, const char *func,
		  const char *fmt, ...)
{
	/* Format first: fmt's arguments may point into a frame's exc */
	struct exc_info e;

	if (code == 0)
		exc_bug("THROW(0)", file, line);
	e.code = code;
	e.file = file;
	e.line = line;
	e.func = func;
	e.msg[0] = '\0';
	if (fmt) {
		va_list ap;
		va_start(ap, fmt);
		vsnprintf(e.msg, sizeof(e.msg), fmt, ap);
		va_end(ap);
	}
	exc_deliver(&e);
}

void exc__rethrow(exc_frame_t f)
{
	if (f != exc_top || f->stage != EXC_STAGE_EXCEPT || !f->caught)
		exc_bug("RETHROW outside an EXCEPT clause", f->file, f->line);
	exc_raise(f);
}

int exc__match(exc_frame_t f, int code)
{
	if (f->stage != EXC_STAGE_EXCEPT || !f->pending)
		return 0;
	if (code != EXC_ANY && code != f->exc.code)
		return 0;
	f->pending = 0;
	f->caught = 1;
	return 1;
}

/*
 * Called by the TRY loop before each pass. Returns 1 to run the branch
 * for f->stage, or 0 when the TRY is finished.
 */
int exc__next(exc_frame_t f)
{
	if (f->jumped) {
		/* exc_raise() already chose the stage */
		f->jumped = 0;
		exc_run_cleanups(f);
		if (f->stage != EXC_STAGE_END)
			return 1;
	} else {
		switch (f->stage) {
		case EXC_STAGE_BEGIN:
			f->stage = EXC_STAGE_TRY;
			return 1;
		case EXC_STAGE_TRY:
			/* body finished without throwing */
			exc_run_cleanups(f);
			f->stage = EXC_STAGE_FINALLY;
			return 1;
		case EXC_STAGE_EXCEPT:
			/* a clause ran, or none matched */
			exc_run_cleanups(f);
			f->stage = EXC_STAGE_FINALLY;
			return 1;
		case EXC_STAGE_FINALLY:
			exc_run_cleanups(f);
			f->stage = EXC_STAGE_END;
			break;
		case EXC_STAGE_END:
			exc_bug("TRY loop re-entered", f->file, f->line);
		}
	}

	/* EXC_STAGE_END: pop, and pass an uncaught exception outward */
	if (exc_top != f)
		exc_bug("TRY frames out of order", f->file, f->line);
	exc_top = f->prev;
	if (f->pending)
		exc_deliver(&f->exc);
	return 0;
}

/*
 * Runs when the TRY's scope is left (GCC/Clang cleanup attribute).
 * After a normal END_TRY the frame is already popped. Otherwise the
 * block was left by return, break or goto: pop it so the stack stays
 * correct, and report the bug.
 */
void exc__scope_exit(exc_frame_t *pf)
{
	exc_frame_t f = *pf;

	if (f->stage == EXC_STAGE_END)
		return;
#ifdef NDEBUG
	/* Release what the body pushed, then drop the frame */
	exc_run_cleanups(f);
	f->stage = EXC_STAGE_END;
	if (exc_top == f)
		exc_top = f->prev;
#else
	exc_bug("left a TRY block with return, break, continue or goto",
		f->file, f->line);
#endif
}

void exc_cleanup_push(exc_cleanup_fn_t fn, void *arg)
{
	exc_frame_t f = exc_top;

	if (!f)
		exc_bug("exc_cleanup_push() outside a TRY", NULL, 0);
	if (f->ncleanup >= EXC_CLEANUP_MAX)
		exc_bug("too many cleanups in one TRY", f->file, f->line);
	f->cleanup[f->ncleanup].fn = fn;
	f->cleanup[f->ncleanup].arg = arg;
	f->ncleanup++;
}

void exc_cleanup_pop(int execute)
{
	exc_frame_t f = exc_top;
	struct exc_cleanup c;

	if (!f || f->ncleanup == 0)
		exc_bug("exc_cleanup_pop() with nothing pushed",
			f ? f->file : NULL, f ? f->line : 0);
	f->ncleanup--;
	c = f->cleanup[f->ncleanup];
	if (execute)
		exc_call_cleanup(f, c);
}

void *exc_malloc(size_t size)
{
	void *p = malloc(size);
	if (!p && size)
		EXC_THROWF(ENOMEM, "malloc(%zu) failed", size);
	return p;
}

void *exc_calloc(size_t nmemb, size_t size)
{
	void *p = calloc(nmemb, size);
	if (!p && nmemb && size)
		EXC_THROWF(ENOMEM, "calloc(%zu, %zu) failed", nmemb, size);
	return p;
}

void *exc_realloc(void *ptr, size_t size)
{
	void *p = realloc(ptr, size);
	if (!p && size)
		EXC_THROWF(ENOMEM, "realloc(%zu) failed", size);
	return p;
}

char *exc_strdup(const char *s)
{
	char *p = strdup(s);
	if (!p)
		EXC_THROWF(ENOMEM, "strdup() failed");
	return p;
}
