# SPDX-License-Identifier: Apache-2.0
# Package archive spec for libfastjson on Enterprise Linux 8 and similar
# targets.  Derived from the legacy Adiscon spec in
# ../rpmbuild/SPECS/libfastjson4.spec and keeps its package name
# libfastjson4, which the legacy rsyslog spec requires on EL7 to EL9.
# The helper prepends upstream_version (pkg_release may be set for rebuilds).
%{!?upstream_version:%{error:define upstream_version}}
%{!?pkg_release:%global pkg_release 1}

Name: libfastjson4
Version: %{upstream_version}
Release: %{pkg_release}%{?dist}
Obsoletes: libfastjson <= 0.99.9
Summary: A JSON implementation in C
License: MIT
URL: https://github.com/rsyslog/libfastjson
Source0: libfastjson-%{version}.tar.gz
BuildRequires: gcc make

%description
LIBFASTJSON implements a reference counting object model that allows you to
easily construct JSON objects in C, output them as JSON formatted strings and
parse JSON formatted strings back into the C representation of JSON objects.

%package devel
Summary: Development headers and library for libfastjson
Requires: %{name}%{?_isa} = %{version}-%{release}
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

%ldconfig_scriptlets

%files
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
