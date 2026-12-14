/*
 * Copyright (c) 2026 Open Grid Computing, Inc. All rights reserved.
 *
 * See the file COPYING at the top of this source tree for the terms
 * of the Copyright.
 */
/**
 * \file ods_exc.h
 * \brief Thread-safe TRY / EXCEPT / FINALLY exceptions for C.
 *
 * Built on setjmp()/longjmp(). Every thread has its own stack of
 * exception frames (a _Thread_local linked list). TRY pushes a frame,
 * THROW() longjmps to the frame on top of the stack, and an exception
 * nobody catches is passed to the next frame out after the FINALLY
 * block has run. With no frame left, the uncaught handler runs
 * (by default it prints the exception and calls abort()).
 *
 * \code
 *	TRY {
 *		p = exc_malloc(sz);		// throws ENOMEM
 *		exc_cleanup_push(free, p);	// freed if anything below throws
 *		fill(p);			// may THROW(EINVAL)
 *		exc_cleanup_pop(0);		// success: keep p
 *	} EXCEPT(ENOMEM) {
 *		rc = ENOMEM;
 *	} EXCEPT_ANY {
 *		rc = EXC_CODE;
 *	} FINALLY {
 *		pthread_mutex_unlock(&lock);
 *	} END_TRY;
 * \endcode
 *
 * Execution order. The TRY body runs. If it throws, the cleanups it
 * pushed run (newest first), then the first EXCEPT clause that matches
 * runs. FINALLY always runs, whether the body threw or not, and whether
 * or not a clause caught the exception. If no clause caught it, or a
 * clause or FINALLY threw a new one, it is re-thrown to the enclosing
 * TRY once FINALLY is done.
 *
 * Rules
 *
 * - Locals that the TRY body changes and that EXCEPT, FINALLY or the
 *   code after END_TRY reads must be declared volatile. C leaves the
 *   value of other locals indeterminate after a longjmp().
 *
 * - Never leave a TRY block with return, break or goto. The frame
 *   would stay on the stack and FINALLY would not run. With GCC or
 *   Clang the frame is popped when its scope is left: the early exit
 *   is reported and abort()s, or with NDEBUG the frame's cleanups run
 *   and it is popped quietly. Set a status variable and fall through
 *   to END_TRY instead. A bare continue (not inside a loop of your own)
 *   ends the current block as if it had reached its closing brace.
 *
 * - Do not throw across code you do not own: libc callbacks (qsort,
 *   bsearch), Python/Cython, the RPC library, LDMS, or a signal handler.
 *   Catch with EXCEPT_ANY at the boundary and return EXC_CODE as an
 *   errno. Public APIs keep returning errno.
 *
 * - A lock held when a throw happens is not released unless you say
 *   so: release it in FINALLY, or exc_cleanup_push() its unlock.
 *
 * - Exception codes are ints. Use errno values (ENOMEM, EINVAL, ...)
 *   so a caught exception can be returned as-is. 0 cannot be thrown.
 *
 * - The TRY/EXCEPT/FINALLY/END_TRY/THROW names are macros. Define
 *   EXC_NO_SHORT_NAMES before including this header to get only the
 *   EXC_-prefixed spellings (EXC_TRY, EXC_EXCEPT, ...).
 */
#ifndef _ODS_EXC_H_
#define _ODS_EXC_H_

#include <setjmp.h>
#include <stddef.h>
#include <stdarg.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Most cleanups one frame can hold. Pushing more abort()s. */
#define EXC_CLEANUP_MAX		16
/** Longest exception message kept, including the terminating '\0'. */
#define EXC_MSG_MAX		256

/** Matches any exception in EXC_EXCEPT() */
#define EXC_ANY			0

typedef void (*exc_cleanup_fn_t)(void *arg);

enum exc_stage {
	EXC_STAGE_BEGIN,	/* frame pushed, nothing run yet */
	EXC_STAGE_TRY,		/* running the TRY body */
	EXC_STAGE_EXCEPT,	/* looking for / running an EXCEPT clause */
	EXC_STAGE_FINALLY,	/* running FINALLY */
	EXC_STAGE_END,		/* done; frame will be popped */
};

struct exc_cleanup {
	exc_cleanup_fn_t fn;
	void *arg;
};

/*
 * One per TRY, on the caller's stack. The members that change after
 * setjmp() are volatile so their values survive the longjmp().
 */
/* An exception */
struct exc_info {
	int code;
	const char *file;	/* where it was thrown */
	int line;
	const char *func;
	char msg[EXC_MSG_MAX];
};

/*
 * One per TRY, on the caller's stack. The members that change after
 * setjmp() are volatile so their values survive the longjmp(). The
 * exception itself (exc) is only ever written through the pointer that
 * exc__push() stored in thread-local storage, by code in another
 * translation unit, so the compiler cannot keep it in registers.
 */
typedef struct exc_frame {
	jmp_buf env;
	struct exc_frame *prev;
	volatile enum exc_stage stage;
	volatile int jumped;	/* we got here by longjmp() */
	volatile int pending;	/* an exception has not been caught yet */
	volatile int caught;	/* an EXCEPT clause took the exception */
	volatile int ncleanup;
	struct exc_cleanup cleanup[EXC_CLEANUP_MAX];
	const char *file;	/* where the TRY is */
	int line;
	struct exc_info exc;	/* the exception this frame is handling */
} *exc_frame_t;

typedef void (*exc_uncaught_fn_t)(const struct exc_info *exc);

/* ---- Public API ---- */

/**
 * \brief Throw \c code from the current thread.
 *
 * Does not return. \c code must not be 0. The message is formatted
 * into a per-thread buffer, so throwing never allocates memory.
 */
#define EXC_THROW(code) \
	exc_throw_at((code), __FILE__, __LINE__, __func__, NULL)
#define EXC_THROWF(code, ...) \
	exc_throw_at((code), __FILE__, __LINE__, __func__, __VA_ARGS__)

/**
 * \brief Throw the exception being handled again, from an EXCEPT
 * clause, so the enclosing TRY sees it once FINALLY has run.
 */
#define EXC_RETHROW()	exc__rethrow(exc__f_)

void exc_throw_at(int code, const char *file, int line, const char *func,
		  const char *fmt, ...)
	__attribute__((noreturn, format(printf, 5, 6)));

/**
 * The exception this TRY is handling. Use them inside EXCEPT and
 * FINALLY; they do not compile outside a TRY. EXC_CODE is 0 in a
 * FINALLY that runs after a body that did not throw.
 */
#define EXC_INFO	((const struct exc_info *)&exc__f_->exc)
#define EXC_CODE	(EXC_INFO->code)
#define EXC_MSG		(EXC_INFO->msg)

/**
 * \brief Run \c fn(arg) if the enclosing TRY body is left by a throw.
 *
 * Cleanups belong to the innermost TRY on this thread, wherever they
 * are pushed from, so a helper with no TRY of its own can push one.
 * They run newest first, before the EXCEPT clauses. A cleanup that is
 * still pushed when the body ends normally also runs then, so every
 * push is undone exactly once. Use exc_cleanup_pop() to drop or run
 * the newest one early, like pthread_cleanup_pop().
 *
 * A cleanup must not throw. Pushing with no TRY on the stack abort()s.
 */
void exc_cleanup_push(exc_cleanup_fn_t fn, void *arg);
void exc_cleanup_pop(int execute);

/** malloc(), calloc(), realloc() and strdup() that throw ENOMEM. */
void *exc_malloc(size_t size);
void *exc_calloc(size_t nmemb, size_t size);
void *exc_realloc(void *ptr, size_t size);
char *exc_strdup(const char *s);

/** Number of TRY frames on this thread's stack. For tests and asserts. */
int exc_depth(void);

/**
 * \brief Set the function called for an exception no TRY catches.
 *
 * The handler must not return; if it does, abort() is called. Pass
 * NULL to restore the default, which prints the exception to stderr
 * and calls abort(). Returns the previous handler. Process-wide.
 */
exc_uncaught_fn_t exc_set_uncaught_handler(exc_uncaught_fn_t fn);

/* ---- Implementation, used by the macros ---- */

exc_frame_t exc__push(exc_frame_t f, const char *file, int line);
int exc__next(exc_frame_t f);
int exc__match(exc_frame_t f, int code);
void exc__rethrow(exc_frame_t f) __attribute__((noreturn));
void exc__scope_exit(exc_frame_t *pf);

#if defined(__GNUC__) || defined(__clang__)
#define EXC__SCOPE_GUARD __attribute__((cleanup(exc__scope_exit)))
#else
#define EXC__SCOPE_GUARD
#endif

/*
 * TRY expands to a loop that calls exc__next() once per stage. Each
 * pass runs the one branch of the if/else chain that belongs to the
 * current stage. THROW() moves the frame to its next stage and
 * longjmps back to the setjmp() below, which re-enters the loop.
 */
#define EXC_TRY								\
	do {								\
		struct exc_frame exc__frame_;				\
		exc_frame_t exc__f_ EXC__SCOPE_GUARD =			\
			exc__push(&exc__frame_, __FILE__, __LINE__);	\
		setjmp(exc__f_->env);					\
		while (exc__next(exc__f_))				\
			if (exc__f_->stage == EXC_STAGE_TRY) {

#define EXC_EXCEPT(code)						\
			} else if (exc__match(exc__f_, (code))) {

#define EXC_EXCEPT_ANY	EXC_EXCEPT(EXC_ANY)

#define EXC_FINALLY							\
			} else if (exc__f_->stage == EXC_STAGE_FINALLY) {

#define EXC_END_TRY							\
			}						\
	} while (0)

#ifndef EXC_NO_SHORT_NAMES
#define TRY		EXC_TRY
#define EXCEPT(code)	EXC_EXCEPT(code)
#define EXCEPT_ANY	EXC_EXCEPT_ANY
#define FINALLY		EXC_FINALLY
#define END_TRY		EXC_END_TRY
#define THROW(code)	EXC_THROW(code)
#define THROWF(code, ...) EXC_THROWF(code, __VA_ARGS__)
#define RETHROW()	EXC_RETHROW()
#endif

#ifdef __cplusplus
}
#endif

#endif /* _ODS_EXC_H_ */
