# SPDX-License-Identifier: Apache-2.0
# Package archive spec for libestr on openSUSE Leap and SLES.  Same as
# ../libestr.spec, but with the openSUSE package names: the shared library
# is in libestr0, so that our newer package replaces the distribution's
# on update.  The helper prepends upstream_version (pkg_release may be
# set for rebuilds) and defines dist.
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

%package -n libestr0
Summary: Some essentials for string handling (and a bit more)

%description -n libestr0
Libestr - Some essentials for string handling (and a bit more)

%package devel
Summary: Development files for the %{name} package
Requires: libestr0%{?_isa} = %{version}-%{release}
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

%post -n libestr0 -p /sbin/ldconfig
%postun -n libestr0 -p /sbin/ldconfig

%files -n libestr0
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
