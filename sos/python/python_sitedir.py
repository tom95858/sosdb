"""Print the directory to install the sosdb Python package into.

Usage: python3 python_sitedir.py PREFIX

configure runs this with the interpreter the bindings are built for.
The package holds a compiled extension (Sos.so), so it goes in the
interpreter's platform-specific directory under PREFIX. Distros lay
these out differently:

  RHEL, SLES:     PREFIX/lib64/python3.X/site-packages
  Debian, Ubuntu: /usr/lib/python3/dist-packages for PREFIX=/usr,
                  /usr/local/lib/python3.X/dist-packages for /usr/local

The first candidate that this interpreter searches (sys.path, or
site.getsitepackages(), which also lists site dirs that do not exist
yet, such as /usr/local/lib64/... on RHEL) is printed, so the installed
package can be imported without PYTHONPATH. If none is searched (e.g. a
custom PREFIX), the interpreter's own layout under PREFIX is printed
and the exit status is 1, so configure can warn that PYTHONPATH will
be needed.
"""
import os
import site
import sys
import sysconfig


def candidates(prefix):
    ver = sysconfig.get_python_version()
    dirs = []
    try:
        # Python's own layout for PREFIX; lib64 on RHEL and SLES.
        dirs.append(sysconfig.get_path('platlib', 'posix_prefix',
                                       vars={'base': prefix,
                                             'platbase': prefix}))
    except KeyError:
        pass
    # Debian and Ubuntu.
    dirs.append(os.path.join(prefix, 'lib', 'python3', 'dist-packages'))
    dirs.append(os.path.join(prefix, 'lib', 'python' + ver, 'dist-packages'))
    dirs.append(os.path.join(prefix, 'lib', 'python' + ver, 'site-packages'))
    return dirs


def main():
    if len(sys.argv) != 2:
        sys.stderr.write('usage: %s PREFIX\n' % sys.argv[0])
        return 2
    prefix = os.path.normpath(sys.argv[1])
    searched = [p for p in sys.path if p]
    if hasattr(site, 'getsitepackages'):
        searched += site.getsitepackages()
    on_path = set(os.path.normpath(p) for p in searched)
    dirs = candidates(prefix)
    for d in dirs:
        if os.path.normpath(d) in on_path:
            print(d)
            return 0
    print(dirs[0])
    return 1


if __name__ == '__main__':
    sys.exit(main())
