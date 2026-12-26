# SPDX-License-Identifier: Apache-2.0
# Package archive spec for liblognorm on openSUSE Leap and SLES.  Same as
# ../liblognorm.spec, but with the openSUSE package names: the shared library
# is in liblognorm5, so that our newer package replaces the distribution's
# on update.  The helper prepends upstream_version (pkg_release may be
# set for rebuilds) and defines dist.
%{!?upstream_version:%{error:define upstream_version}}
%{!?pkg_release:%global pkg_release 1}

Name: liblognorm
Version: %{upstream_version}
Release: %{pkg_release}%{?dist}
Summary: Fast samples-based log normalization library
License: LGPL-2.1-or-later AND Apache-2.0
URL: https://github.com/rsyslog/liblognorm
Source0: liblognorm-%{version}.tar.gz
BuildRequires: gcc make chrpath
BuildRequires: libestr-devel
BuildRequires: libfastjson-devel

%description
Briefly described, liblognorm is a tool to normalize log data.

People who need to take a look at logs often have a common problem. Logs from
different machines (from different vendors) usually have different formats.
Even if it is the same type of log (e.g. from firewalls), the log entries are
so different, that it is pretty hard to read these. This is where liblognorm
comes into the game. With this tool you can normalize all your logs. All you
need is liblognorm and its dependencies and a sample database that fits the
logs you want to normalize.

%package -n liblognorm5
Summary: Fast samples-based log normalization library

%description -n liblognorm5
Briefly described, liblognorm is a tool to normalize log data.

People who need to take a look at logs often have a common problem. Logs from
different machines (from different vendors) usually have different formats.
Even if it is the same type of log (e.g. from firewalls), the log entries are
so different, that it is pretty hard to read these. This is where liblognorm
comes into the game. With this tool you can normalize all your logs. All you
need is liblognorm and its dependencies and a sample database that fits the
logs you want to normalize.

%package devel
Summary: Development tools for programs using liblognorm library
Requires: liblognorm5%{?_isa} = %{version}-%{release}
Requires: pkgconfig

%description devel
The liblognorm-devel package includes header files, libraries necessary for
developing programs which use liblognorm library.

%prep
%setup -q -n liblognorm-%{version}

%build
%configure --disable-static --disable-docs
%make_build

%install
%make_install
rm -f %{buildroot}%{_libdir}/*.la
chrpath -d %{buildroot}%{_bindir}/lognormalizer
for f in %{buildroot}%{_libdir}/liblognorm.so.*; do
  [ -f "$f" ] && [ ! -L "$f" ] && chrpath -d "$f" || :
done

%post -n liblognorm5 -p /sbin/ldconfig
%postun -n liblognorm5 -p /sbin/ldconfig

%files -n liblognorm5
%license COPYING COPYING.ASL20
%doc AUTHORS ChangeLog NEWS README
%{_libdir}/liblognorm.so.*
%{_bindir}/lognormalizer

%files devel
%{_includedir}/liblognorm.h
%{_includedir}/lognorm-features.h
%{_includedir}/lognorm-turbo.h
%{_libdir}/liblognorm.so
%{_libdir}/pkgconfig/lognorm.pc


%changelog
* Thu Dec 24 2026 Rainer Gerhards <rgerhards@adiscon.com>
- Package archive build from the release tag (see the archive manifest
  for the exact version and source)
