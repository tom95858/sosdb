AC_PREREQ(2.63)
AC_INIT([sosdb], 5.1.1, tom@ogc.us)
AM_SILENT_RULES([yes])
AC_CONFIG_SRCDIR([rpc/sosapi.x])
AC_CONFIG_MACRO_DIR([m4])
AC_CONFIG_AUX_DIR(config)
AC_CONFIG_HEADERS([config.h])
AM_INIT_AUTOMAKE([foreign tar-pax silent-rules subdir-objects])
LT_INIT

COMMIT_ID="$(git rev-parse HEAD 2>/dev/null)"
if test -z "$COMMIT_ID"; then
	dnl Git OK from ovis repo.
	AC_MSG_RESULT([The git command is not available, commit_id is "00..."])
	COMMIT_ID="0000000000000000000000000000000000000000"
fi
AC_DEFINE_UNQUOTED([ODS_COMMIT_ID],["$COMMIT_ID"], [Git commit id])
AC_SUBST([ODS_COMMIT_ID],["$COMMIT_ID"])


dnl Checks for programs
AC_PROG_CC
AC_ARG_VAR([BISON], [bison command])
AC_CHECK_PROG([BISON], [bison], [bison], [no])
AS_IF([test "x$BISON" = "xno"], [AC_MSG_ERROR([You need to install bison to build DSOS])])
AC_PROG_LEX([noyywrap])
AS_IF([test "x$LEX" != "xflex"], [AC_MSG_ERROR([You need to install flex to build SOS])])

AX_LIB_READLINE
if test "$ax_cv_lib_readline" = "no"; then
   AC_MSG_ERROR("You need to install libreadline to build SOS")
fi

dnl this will add document options. Please see m4/options.m4.
OPTION_DOC

OPTION_DEFAULT_DISABLE([debug], [ENABLE_DEBUG])

dnl --enable-asan builds everything with AddressSanitizer, for testing.
dnl make check then fails on any ASan report from dsosd or the test
dnl programs (make check DSOS_TEST_LEAKS=1 adds exit-time leak reports).
AC_ARG_ENABLE([asan],
	[AS_HELP_STRING([--enable-asan], [Build with AddressSanitizer (testing only) @<:@default=no@:>@])],
	[], [enable_asan=no])
if test "x$enable_asan" = xyes; then
	CFLAGS="$CFLAGS -fsanitize=address -fno-omit-frame-pointer"
	LDFLAGS="$LDFLAGS -fsanitize=address"
	ASAN_LIB=`$CC -print-file-name=libasan.so`
	AC_SUBST([ASAN_LIB])
fi
AM_CONDITIONAL([ENABLE_ASAN], [test "x$enable_asan" = xyes])
OPTION_DEFAULT_ENABLE([python], [ENABLE_PYTHON])
if test -z "$ENABLE_PYTHON_TRUE"; then
	dnl Use the system's default Python 3 (python3 on PATH) unless the
	dnl user names one with PYTHON=, e.g. ./configure PYTHON=python3.12.
	dnl Everything below (headers, numpy, Cython, install dir) follows it.
	test -n "$PYTHON" || PYTHON=python3
	AM_PATH_PYTHON([3.6])
	AX_PYTHON_DEVEL([>='3.6'])
	dnl Cython < 3 expects Python's imp module, which is absent on
	dnl newer interpreters. If importing imp fails, require Cython >= 3.0.
	required_cython_version=0.25
	AS_IF([$PYTHON -c 'import warnings
warnings.filterwarnings("ignore", category=DeprecationWarning)
try:
    import imp
except ImportError:
    raise SystemExit(0)
raise SystemExit(1)' >/dev/null 2>&1],
		[required_cython_version=3.0])
	AC_MSG_CHECKING([for Cython >= $required_cython_version in $PYTHON])
	cython_version=`$PYTHON -c 'import Cython; print(Cython.__version__)' 2>/dev/null`
	AS_IF([test -z "$cython_version"],
		[AC_MSG_RESULT([no])
		 AC_MSG_ERROR([Cython is not installed for $PYTHON. Install it, or use --disable-python.])])
	AS_IF([$PYTHON -c "import re, sys
v = lambda s: tuple(map(int, re.match(r'(\d+)\.(\d+)', s).groups()))
sys.exit(v('$cython_version') < v('$required_cython_version'))" >/dev/null 2>&1],
		[AC_MSG_RESULT([$cython_version])],
		[AC_MSG_RESULT([$cython_version, too old])
		 AC_MSG_ERROR([$PYTHON needs Cython >= $required_cython_version.])])
	AC_MSG_CHECKING([for numpy in $PYTHON])
	NUMPY_INCLUDE_PATH=`$PYTHON -c "import numpy; print(numpy.get_include())" 2>/dev/null`
	test -n "$NUMPY_INCLUDE_PATH" || AC_MSG_ERROR([numpy is not installed for $PYTHON. Install it, or use --disable-python.])
	AC_MSG_RESULT([${NUMPY_INCLUDE_PATH}])
	dnl Directory holding the numpy package, so that Cython cimports the
	dnl numpy .pxd that matches these headers rather than another numpy
	dnl it may find first on its own path.
	NUMPY_PXD_PATH=`$PYTHON -c "import os, numpy; print(os.path.dirname(os.path.dirname(numpy.[__file__])))"`
	AC_SUBST([NUMPY_PXD_PATH])
	AC_SUBST([NUMPY_INCLUDE_PATH])

	dnl Install the sosdb package where $PYTHON looks for it. The
	dnl layout differs between RHEL/SLES and Debian/Ubuntu; see
	dnl sos/python/python_sitedir.py. --with-python-sitedir overrides it.
	AC_ARG_WITH([python-sitedir],
		[AS_HELP_STRING([--with-python-sitedir=DIR],
			[Install the sosdb Python package in DIR/sosdb @<:@default: where $PYTHON finds it under PREFIX@:>@])],
		[SOS_PYTHON_SITEDIR=$withval],
		[sos_py_prefix=$prefix
		 test "x$sos_py_prefix" = xNONE && sos_py_prefix=$ac_default_prefix
		 AC_MSG_CHECKING([where to install the sosdb Python package])
		 sos_py_dir=`$PYTHON $srcdir/sos/python/python_sitedir.py "$sos_py_prefix"`
		 sos_py_on_path=$?
		 AC_MSG_RESULT([$sos_py_dir/sosdb])
		 AS_IF([test $sos_py_on_path -ne 0],
			[AC_MSG_WARN([$sos_py_dir is not on $PYTHON's sys.path; set PYTHONPATH to import sosdb after installing.])])
		 dnl Keep it relative to ${prefix}, like the other install dirs.
		 case $sos_py_dir in
		 "$sos_py_prefix"/*) SOS_PYTHON_SITEDIR='${prefix}'"${sos_py_dir#$sos_py_prefix}" ;;
		 *) SOS_PYTHON_SITEDIR=$sos_py_dir ;;
		 esac])
	AC_SUBST([SOS_PYTHON_SITEDIR])
fi

distdir=${PACKAGE_NAME}-${PACKAGE_VERSION}
AC_SUBST(ac_configure_args)
AC_SUBST(prefix)
AC_SUBST(distdir)


AC_HEADER_DIRENT
AC_PREFIX_DEFAULT(/usr)
AC_CHECK_HEADERS([arpa/inet.h fcntl.h libintl.h limits.h locale.h netdb.h netinet/in.h stddef.h stdint.h stdlib.h string.h sys/ioctl.h sys/param.h sys/socket.h sys/time.h syslog.h unistd.h features.h])
AC_CHECK_LIB([pthread], [pthread_create])

AC_CHECK_LIB(jansson, json_loads,
		[],
		AC_MSG_FAILURE(libjansson not found),
		[ $JSON_LIB64DIR_FLAG $JSON_LIBDIR_FLAG ]
	    )

AC_CHECK_LIB(uuid, uuid_generate,
		[],
		AC_MSG_FAILURE(libuuid not found),
		[ $UUID_LIB64DIR_FLAG $UUID_LIBDIR_FLAG ]
	    )

AC_SUBST([SOS_SUBST_RULE],["sed \
-e 's,[[@]]mandir[[@]],\$(mandir),g' \
-e 's,[[@]]localedir[[@]],\$(localedir),g' \
-e 's,[[@]]libdir[[@]],\$(libdir),g' \
-e 's,[[@]]psdir[[@]],\$(psdir),g' \
-e 's,[[@]]pdfdir[[@]],\$(pdfdir),g' \
-e 's,[[@]]dvidir[[@]],\$(dvidir),g' \
-e 's,[[@]]htmldir[[@]],\$(htmldir),g' \
-e 's,[[@]]infodir[[@]],\$(infodir),g' \
-e 's,[[@]]docdir[[@]],\$(docdir),g' \
-e 's,[[@]]includedir[[@]],\$(includedir),g' \
-e 's,[[@]]localstatedir[[@]],\$(localstatedir),g' \
-e 's,[[@]]sharedstatedir[[@]],\$(sharedstatedir),g' \
-e 's,[[@]]sysconfdir[[@]],\$(sysconfdir),g' \
-e 's,[[@]]datadir[[@]],\$(datadir),g' \
-e 's,[[@]]datarootdir[[@]],\$(datarootdir),g' \
-e 's,[[@]]libexecdir[[@]],\$(libexecdir),g' \
-e 's,[[@]]sbindir[[@]],\$(sbindir),g' \
-e 's,[[@]]bindir[[@]],\$(bindir),g' \
-e 's,[[@]]prefix[[@]],\$(prefix),g' \
-e 's,[[@]]exec_prefix[[@]],\$(exec_prefix),g' \
-e 's,[[@]]pkglibdir[[@]],\$(pkglibdir),g' \
-e 's,[[@]]PYTHON[[@]],\$(PYTHON),g' \
-e 's,[[@]]pythondir[[@]],\$(pythondir),g' \
"
])

dnl D/SOS uses the system ONC RPC library (libtirpc) and rpcgen
PKG_CHECK_MODULES([TIRPC], [libtirpc >= 1.0], [],
	[AC_MSG_ERROR([libtirpc not found. Install libtirpc-devel (RPM) or libtirpc-dev (deb).])])
AC_PATH_PROG([RPCGEN], [rpcgen])
if test -z "$RPCGEN"; then
	AC_MSG_ERROR([rpcgen not found. Install rpcgen (RPM) or rpcsvc-proto (deb).])
fi

AC_CONFIG_FILES([
		Makefile
		doc/Doxyfile
		doc/Makefile
		ods/Makefile
		ods/include/Makefile
		ods/src/Makefile
		sos/Makefile
		sos/include/Makefile
		sos/src/Makefile
		sos/python/Makefile
		rpc/Makefile
		test/Makefile
		rpm/sosdb.spec
])

AC_OUTPUT
