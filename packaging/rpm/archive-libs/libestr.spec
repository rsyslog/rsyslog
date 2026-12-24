# SPDX-License-Identifier: Apache-2.0
# Package archive spec for libestr on Enterprise Linux and similar targets.
# Derived from the legacy Adiscon spec in ../rpmbuild/SPECS/libestr.spec;
# the package names stay those of the old Adiscon RPM repository.  The
# helper prepends upstream_version (pkg_release may be set for rebuilds).
%{!?upstream_version:%{error:define upstream_version}}
%{!?pkg_release:%global pkg_release 1}

Summary: Some essentials for string handling (and a bit more)
Name: libestr
Version: %{upstream_version}
Release: %{pkg_release}%{?dist}
License: LGPL-2.1-or-later
URL: https://github.com/rsyslog/libestr
Source0: %{name}-%{version}.tar.gz
BuildRequires: gcc make

%description
Libestr - Some essentials for string handling (and a bit more)

%package devel
Summary: Development files for the %{name} package
Requires: %{name}%{?_isa} = %{version}-%{release}
Requires: pkgconfig

%description devel
Libestr - Some essentials for string handling (and a bit more)
The libestr-devel package contains the header files and libraries
needed to develop applications using libestr.

%prep
%setup -q -n %{name}-%{version}

%build
%configure --disable-static
%make_build

%install
%make_install
rm -f %{buildroot}%{_libdir}/*.la

%ldconfig_scriptlets

%files
%license COPYING
%doc AUTHORS ChangeLog README
%{_libdir}/libestr.so.*

%files devel
%{_includedir}/libestr.h
%{_libdir}/libestr.so
%{_libdir}/pkgconfig/libestr.pc

%changelog
* Thu Dec 24 2026 Rainer Gerhards <rgerhards@adiscon.com>
- Package archive build from the release tag (see the archive manifest
  for the exact version and source)
