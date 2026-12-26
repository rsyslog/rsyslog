# SPDX-License-Identifier: Apache-2.0
# Package archive spec for liblogging on openSUSE Leap and SLES.  Same as
# ../liblogging.spec, but with the openSUSE package names: the shared library
# is in liblogging0, so that our newer package replaces the distribution's
# on update.  The helper prepends upstream_version (pkg_release may be
# set for rebuilds) and defines dist.
%{!?upstream_version:%{error:define upstream_version}}
%{!?pkg_release:%global pkg_release 1}

Name: liblogging
Version: %{upstream_version}
Release: %{pkg_release}%{?dist}
Summary: Easy to use and lightweight signal-safe logging library
License: BSD-2-Clause
URL: https://github.com/rsyslog/liblogging
Source0: liblogging-%{version}.tar.gz
BuildRequires: gcc make chrpath pkgconfig(libsystemd)

%description
liblogging is an easy to use library for logging.  Its stdlog component
offers signal-safe logging to syslog, the systemd journal or files; the
rfc3195 component implements RFC 3195 (reliable syslog delivery).

%package -n liblogging0
Summary: Easy to use and lightweight signal-safe logging library

%description -n liblogging0
liblogging is an easy to use library for logging.  Its stdlog component
offers signal-safe logging to syslog, the systemd journal or files; the
rfc3195 component implements RFC 3195 (reliable syslog delivery).

%package devel
Summary: Development files for liblogging
Requires: liblogging0%{?_isa} = %{version}-%{release}
Requires: pkgconfig

%description devel
The liblogging-devel package includes header files and libraries for
developing programs which use liblogging.

%prep
%setup -q -n liblogging-%{version}

%build
%configure --disable-static --enable-stdlog --enable-rfc3195 \
  --enable-journal --disable-man-pages
%make_build

%install
%make_install
rm -f %{buildroot}%{_libdir}/*.la
for f in %{buildroot}%{_libdir}/liblogging-*.so.* %{buildroot}%{_bindir}/stdlogctl; do
  [ -f "$f" ] && [ ! -L "$f" ] && chrpath -d "$f" || :
done

%post -n liblogging0 -p /sbin/ldconfig
%postun -n liblogging0 -p /sbin/ldconfig

%files -n liblogging0
%license COPYING
%doc AUTHORS ChangeLog NEWS README
%{_libdir}/liblogging-stdlog.so.*
%{_libdir}/liblogging-rfc3195.so.*
%{_bindir}/stdlogctl

%files devel
%{_includedir}/liblogging
%{_libdir}/liblogging-stdlog.so
%{_libdir}/liblogging-rfc3195.so
%{_libdir}/pkgconfig/liblogging-stdlog.pc
%{_libdir}/pkgconfig/liblogging-rfc3195.pc

%changelog
* Sat Dec 26 2026 Rainer Gerhards <rgerhards@adiscon.com>
- Package archive build from the release tag (see the archive manifest
  for the exact version and source)
