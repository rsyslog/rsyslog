# Daily stable package feature contract

Daily stable packages start with the target distribution's native rsyslog
packaging. The shared contract in `daily-stable-package-features.yml` adds the
small Adiscon-maintained feature delta without replacing the native package
layout.

The prototype contract requires:

- libyaml-backed YAML configuration support in the base `rsyslog` package;
- separately installable OpenSSL, GnuTLS, `omhttp`, `omotel`, and `omazuredce`
  module packages;
- an `rsyslog-standard` profile that pulls in the TLS drivers and `omotel`;
- an `rsyslog-full` profile that extends `standard` with `omazuredce`; and
- published-package smoke tests that parse YAML and load every profile module.

The overlay fails when a native baseline disables YAML, omits the distribution's
YAML development dependency, or no longer contains a unique structural anchor.
This makes native packaging drift a review event instead of silently generating
a different package.

The module package names follow native conventions:

| Packaging family | OpenSSL | GnuTLS | omhttp | omotel | omazuredce |
| --- | --- | --- | --- | --- | --- |
| Debian, Ubuntu | `rsyslog-openssl` | `rsyslog-gnutls` | `rsyslog-omhttp` | `rsyslog-omotel` | `rsyslog-omazuredce` |
| Fedora, EL, Amazon Linux | `rsyslog-openssl` | `rsyslog-gnutls` | `rsyslog-omhttp` | `rsyslog-omotel` | `rsyslog-omazuredce` |
| openSUSE | `rsyslog-module-ossl` | `rsyslog-module-gtls` | `rsyslog-module-omhttp` | `rsyslog-module-omotel` | `rsyslog-module-omazuredce` |
| Alpine | `rsyslog-openssl` | `rsyslog-gnutls` | `rsyslog-omhttp` | `rsyslog-omotel` | `rsyslog-omazuredce` |

A module entry may limit itself to packaging families with `families`
(`deb`, `rpm`, `apk`) and may name a required `build_dependencies` package per
family; the overlay fails when the native baseline does not declare it.  On
Debian and Ubuntu, a module that the native packaging already installs in
another package is left there and gets no add-on package.

`mmnormalize` is such an entry, limited to `deb`.  Debian ships it natively;
Ubuntu 26.04 drops it because liblognorm is in universe, so the archive
offers it there as the add-on package `rsyslog-mmnormalize`, the same name
the legacy Ubuntu PPA uses.  It is not part of a profile.

Both profiles depend on the exact build version of the base and their selected
modules. Published verification installs `standard` before `full`, then checks
the installed version, module ownership, YAML parsing, and module loading.
Scheduled workflow failures continue to create or update the
distribution-specific daily-stable failure issue.
