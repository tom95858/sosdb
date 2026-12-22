D/SOS - Distributed Scalable Object Store
=========================================

SOS (pronuounced "sôs") -- Scalable Object Store -- is a high-performance,
indexed, object-oriented database designed to efficiently manage structured
data on persistent media. SOS refers to a deployment on a single node. DSOS
refers to a deployment on a number of nodes that act as a cluster offering
access to the SOS data located on each participating node.

D/SOS was created to solve performance and scalability problems unique to
very large HPC clusters.

D/SOS is strictly typed and uses _schema_ to define the objects stored in the
database. The _schema_ specifies the attributes that comprise the object and
which attributes or combinations of attributes are indexed.

Build & Install
===============

Compile Dependencies
--------------------

* If --enable-doc or --enable-html is specified
  * Doxygen

RPM Packages

- Build Tools
  - gcc
  - make
  - autotools
  - libtool
  - rpcgen
  - bison
  - flex
- Libraries
  - openssl-devel
  - libjansson-devel
  - uuid-devel
  - libuuid-devel
  - jansson-devel
  - libtirpc
  - libtirpc-devel
- Python
  - python
  - python-devel
  - Cython
  - Pandas
  - Numpy

Configuration Options
---------------------

- --prefix=PATH
  - The location in which libraries and executables will be installed
- --enable-doc
  - Man pages will be generated for SOS commands and API
- --enable-html
  - HTML documenation will be generated for SOS commands and API
- PYTHON=
  - to select which of the system Python installs to use

Clone and Build
---------------

```sh
git clone https://github.com/tom95858/sosdb.git
cd sosdb
./autogen.sh
mkdir build
cd build
# The prefix path can be whatever you like.
../configure --prefix=${PREFIX}
make && make install
```

If all pre-requisites are present, the binaries and libraries will be
installed in subdirectories of PREFIX. You must have read-write access
to PREFIX, or the `make install` will fail.

Python Versions
---------------

Many installations have numerous versions of Python installed on their system.

The build uses the system's default python3 (unless PYTHON= overrides it). SOS
requires Python 3.6 or later, and installs the SOS modules wherever the target
Python is installed on Debian, Ubuntu, RHEL and SLES.

PYTHON defaults to python3, and `configure` PYTHON=python3.12 overrides it.
The old list started with python, so a /usr/local, _venv_ or _conda_ python could
win. A missing interpreter, or one older than 3.6, now stops `configure`
instead of continuing with _PYTHON=:_. Cython must be importable by `${PYTHON}` and
meet the required_cython_version. Cython runs as `$(PYTHON) -m cython` instead
of whichever cython script is on PATH.

Cython gets -I <include-dir> pointing at the __numpy__ whose headers are used.
With several __numpy__ installs it could cimport an older __numpy__'s .pxd,
and Sos.c then fails to compile against numpy 2 headers.

pytest runs with $(PYTHON). The Python commands and libraries are installed
wherever the system Python finds it. Use `sos/python/python_sitedir.py` to
preview this location. For example:

```
python3 sos/python/python_sitedir.py /opt/ovis
/opt/ovis/lib64/python3.13/site-packages
```

and,

```
$ python3 sos/python/python_sitedir.py /usr/include
/usr/bin/lib64/python3.13/site-packages
```

The paths reported on your system may be different and are determined based on
the platform (RHEL, SLES, Ubuntu, and Debian) and the verion of python
configured as the default and/or used to run the script.

`configure` asks `$PYTHON` for the first directory under the prefix that it
actually searches: lib64/python3.X/site-packages (RHEL, SLES),
lib/python3/dist-packages (Debian and Ubuntu, /usr), then
lib/python3.X/dist-packages (Debian and Ubuntu, /usr/local), then
lib/python3.X/site-packages.

It warns when none is searched (a custom prefix needs PYTHONPATH).
`../configure` --with-python-sitedir=DIR overrides the choice.
