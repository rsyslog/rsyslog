# SPDX-License-Identifier: Apache-2.0
# Package archive spec for libfastjson on openSUSE Leap and SLES.  Same as
# ../libfastjson.spec, but with the openSUSE package names: the shared library
# is in libfastjson4, so that our newer package replaces the distribution's
# on update.  The helper prepends upstream_version (pkg_release may be
# set for rebuilds) and defines dist.
%{!?upstream_version:%{error:define upstream_version}}
%{!?pkg_release:%global pkg_release 1}

Name: libfastjson
Version: %{upstream_version}
Release: %{pkg_release}%{?dist}
Summary: A JSON implementation in C
License: MIT
URL: https://github.com/rsyslog/libfastjson
Source0: libfastjson-%{version}.tar.gz
BuildRequires: gcc make

%description
LIBFASTJSON implements a reference counting object model that allows you to
easily construct JSON objects in C, output them as JSON formatted strings and
parse JSON formatted strings back into the C representation of JSON objects.

%package -n libfastjson4
Summary: A JSON implementation in C

%description -n libfastjson4
LIBFASTJSON implements a reference counting object model that allows you to
easily construct JSON objects in C, output them as JSON formatted strings and
parse JSON formatted strings back into the C representation of JSON objects.

%package devel
Summary: Development headers and library for libfastjson
Requires: libfastjson4%{?_isa} = %{version}-%{release}
Requires: pkgconfig

%description devel
This package contains the development headers and library for libfastjson.

%prep
%setup -q -n libfastjson-%{version}

%build
%configure --enable-shared --disable-static
%make_build

%install
%make_install
rm -f %{buildroot}%{_libdir}/*.la

%post -n libfastjson4 -p /sbin/ldconfig
%postun -n libfastjson4 -p /sbin/ldconfig

%files -n libfastjson4
%license COPYING
%doc AUTHORS ChangeLog NEWS README README.html
%{_libdir}/libfastjson.so.*

%files devel
%{_includedir}/libfastjson
%{_libdir}/libfastjson.so
%{_libdir}/pkgconfig/libfastjson.pc

%changelog
* Thu Dec 24 2026 Rainer Gerhards <rgerhards@adiscon.com>
- Package archive build from the release tag (see the archive manifest
  for the exact version and source)
