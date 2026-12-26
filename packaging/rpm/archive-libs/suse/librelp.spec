# SPDX-License-Identifier: Apache-2.0
# Package archive spec for librelp on openSUSE Leap and SLES.  Same as
# ../librelp.spec, but with the openSUSE package names: the shared library
# is in librelp0, so that our newer package replaces the distribution's
# on update.  The helper prepends upstream_version (pkg_release may be
# set for rebuilds) and defines dist.
%{!?upstream_version:%{error:define upstream_version}}
%{!?pkg_release:%global pkg_release 1}

Summary: The Reliable Event Logging Protocol library
Name: librelp
Version: %{upstream_version}
Release: %{pkg_release}%{?dist}
License: Apache-2.0
URL: https://github.com/rsyslog/librelp
Source0: %{name}-%{version}.tar.gz
BuildRequires: gcc make pkgconfig
BuildRequires: pkgconfig(gnutls)
BuildRequires: pkgconfig(openssl)

%description
Librelp is an easy to use library for the RELP protocol. RELP (stands
for Reliable Event Logging Protocol) is a general-purpose, extensible
logging protocol.

%package -n librelp0
Summary: The Reliable Event Logging Protocol library

%description -n librelp0
Librelp is an easy to use library for the RELP protocol. RELP (stands
for Reliable Event Logging Protocol) is a general-purpose, extensible
logging protocol.

%package devel
Summary: Development files for the %{name} package
Requires: librelp0%{?_isa} = %{version}-%{release}
Requires: pkgconfig

%description devel
Librelp is an easy to use library for the RELP protocol. The
librelp-devel package contains the header files and libraries needed
to develop applications using librelp.

%prep
%setup -q

%build
%configure --disable-static --enable-tls --enable-tls-openssl
%make_build

%install
%make_install
rm -f %{buildroot}%{_libdir}/*.la

%post -n librelp0 -p /sbin/ldconfig
%postun -n librelp0 -p /sbin/ldconfig

%files -n librelp0
%license COPYING COPYING.ASL20
%doc AUTHORS ChangeLog NEWS README
%{_libdir}/librelp.so.*

%files devel
%{_includedir}/librelp.h
%{_libdir}/librelp.so
%{_libdir}/pkgconfig/relp.pc

%changelog
* Thu Dec 24 2026 Rainer Gerhards <rgerhards@adiscon.com>
- Package archive build from the release tag (see the archive manifest
  for the exact version and source)
