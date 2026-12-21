CFLAGS := $(filter-out -Werror, ${CFLAGS})
PY_INCLUDES = -I$(srcdir)/../include \
	   -I$(top_srcdir)/rpc \
	   -I$(srcdir)/../src \
	   -I$(top_srcdir)/ods/include \
	   -I$(NUMPY_INCLUDE_PATH) \
	   -D "NPY_NO_DEPRECATED_API=NPY_1_7_API_VERSION"

# The package is installed where $(PYTHON) finds it; see configure.ac.
sosdbdir = $(SOS_PYTHON_SITEDIR)/sosdb
sosdb_LTLIBRARIES = Sos.la

Sos_la_SOURCES = Sos.pyx Sos.pxd
nodist_Sos_la_SOURCES = Sos.c
Sos_la_CFLAGS = -g -O0  $(PY_INCLUDES) $(PYTHON_CPPFLAGS)
Sos_la_LDFLAGS = $(PYTHON_LDFLAGS) -module -avoid-version -shared
Sos_la_LIBADD = $(top_builddir)/sos/src/libsos.la $(top_builddir)/rpc/libdsos.la

sosdb_PYTHON = __init__.py DataSet.py

EXTRA_DIST = python_sitedir.py

dist_bin_SCRIPTS = sos-db sos-part sos-schema sos-import-csv sos-monitor sos-index

Sos.c: Sos.pyx Sos.pxd
	$(AM_V_GEN)$(PYTHON) -m cython -3 --gdb --directive language_level=3 \
		-I $(NUMPY_PXD_PATH) $< -o $@

clean-local:
	rm -f Sos.c

dist_man8_MANS= sos-db.man sos-index.man sos-part.man sos-import-csv.man sos-schema.man sos-monitor.man

# Python imports Sos.so; libtool's .la file is not needed at run time.
install-data-hook:
	rm -f $(DESTDIR)$(sosdbdir)/Sos.la
