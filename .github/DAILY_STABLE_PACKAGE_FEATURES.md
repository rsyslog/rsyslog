# Daily stable package feature contract

Daily stable packages start with the target distribution's native rsyslog
packaging. The shared contract in `daily-stable-package-features.yml` adds the
small Adiscon-maintained feature delta without replacing the native package
layout.

The contract requires:

- libyaml-backed YAML configuration support in the base `rsyslog` package;
- separately installable OpenSSL, GnuTLS, `omhttp`, `omotel`, and `omazuredce`
  module packages;
- an `rsyslog-standard` and an `rsyslog-full` profile package; and
- published-package smoke tests that parse YAML and load every profile module.

The overlay fails when a native baseline disables YAML, omits the distribution's
YAML development dependency, or no longer contains a unique structural anchor.
This makes native packaging drift a review event instead of silently generating
a different package.

The names of these five module packages follow native conventions:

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

## Add-on packages on Debian and Ubuntu

The goal is a best-practice distribution that stays close to each
distribution's own packaging and still covers unusual needs.  The rules below
apply to the `deb` family; RPM targets follow one by one and Alpine has its
own per-plugin form, see below.

A package boundary is a foreign library.  A module that needs a library the
`rsyslog` package does not already depend on gets its own package, so that
library is installed only for users who want the module.  Modules without such
a library are grouped, because a package of its own costs more metadata than
the module is large:

| Package | Content | Notes |
| --- | --- | --- |
| `rsyslog-extras` | `omstdout`, `imbeats`, `mmsnareparse`, `omsendertrack`, `mmaudit`, `mmsnmptrapd`, `fmhttp`, `pmnull` | project-maintained, no extra library |
| `rsyslog-contrib` | `mmjsontransform`, `omruleset`, `omkinesis`, `improg`, `mmcount` | contributed, experimental or deprecated; best effort |
| `rsyslog-mmnormalize` | `mmnormalize`, `pmnormalize` | liblognorm; only where the distribution does not ship it |
| `rsyslog-mmdblookup` | `mmdblookup` | libmaxminddb |
| `rsyslog-udpspoof` | `omudpspoof` | libnet |
| `rsyslog-impcap` | `impcap` | libpcap; contributed |
| `rsyslog-rabbitmq` | `omrabbitmq` | librabbitmq; contributed |
| `rsyslog-omazureeventhubs` | `omazureeventhubs` | Qpid Proton |
| `rsyslog-imhttp` | `imhttp` | civetweb, APR-util |

In the contract, a `bundles` entry defines a shared package and a module joins
it with `"bundle": "<name>"`.  Alpine packages one plugin per subpackage
natively, so a bundled module must either exclude `apk` in `families` or carry
its own apk package name.

The overlay never changes what a native package contains:

- A module the native packaging already installs stays in its native package
  and gets no add-on package.
- A module that a wildcard entry of a native manifest (for example `pm*.so`)
  would pick up is not built at all.  On current Debian and Ubuntu this
  affects `pmnull` and `pmnormalize`.
- A native `--disable-<module>` configure line is removed when the contract
  enables that module; any other spelling fails the overlay.
- An entry with `"optional_build_dependency": true` is built only where the
  target's policy declares its `build_dependencies` package (a list names
  alternative spellings).  A target without the library gets no package
  instead of a self-built library.  Other entries fail the overlay when their
  build dependency is missing.

`legacy_package_names` lists the one-module package names of the older
channels.  The package that now carries the module declares them as
`Provides`, `Conflicts` and `Replaces`, so `apt install rsyslog-imbeats` keeps
working.  A baseline that still declares one of these names as a real package
is a legacy-layout target (the PPA-compatible Ubuntu builds): no bundle is
built there, its users keep the split they know.

## Add-on packages on RPM targets

RPM targets get the same bundles, optional single-library packages and
resolved profiles when their policy sets `"addon_packages": true`; the build
script then passes `--addons` to the overlay. Fedora 44 and 45, Amazon Linux
2023 and openSUSE Leap 16.0 do so; the EL targets keep the legacy layout.
Amazon Linux has no civetweb, so `rsyslog-imhttp` is not built there, and
Leap 16.0 gets the bundles and profiles only until its library build
dependencies are declared. Without the switch a target keeps the five module packages and the
fixed profile lists, so each target moves over together with its publication
checks.

The rules match the Debian ones: a module a `%files` section of the native
spec already lists stays in that package, a spec that still declares one of
the `legacy_package_names` gets no bundle, and former one-module names become
`Provides` and `Obsoletes`. A package the spec builds only under an `%if` is
required by `rsyslog-full` under the same condition. The profile module lists
are written in `%install` and owned by the profile packages.

## Add-on modules on Alpine

Alpine already packages one plugin, or one small group, per subpackage, so no
bundle is built there. A contract module the baseline lacks (currently
`imbeats`, `mmsnareparse`, `omsendertrack` and `pmnull`) becomes its own
`rsyslog-<module>` package. A module a native plugin package ships stays
there, and a bundled module the baseline builds into the base package stays in
the base package. A library module is only taken over from the baseline; the
overlay does not add one. `rsyslog-imhttp` is not built on Alpine yet.

The profiles are resolved against the resulting plugin list. `rsyslog-full`
depends on every plugin package except `rsyslog-testing`, and both profiles
install their module lists as on the other families.

## Profiles

`rsyslog-standard` is a support promise: the same project-maintained set on
every native-layout Debian and Ubuntu target, each module load-tested after
publication.  It covers the TLS drivers, RELP, `omhttp`, `omotel`,
Elasticsearch output, `mmnormalize` and `rsyslog-extras`.  The overlay fails if
one of these is unavailable on a native-layout target (`"strict": true`).

`rsyslog-full` depends on every `rsyslog-*` package the target builds,
including `rsyslog-contrib`, except documentation.  `rsyslog-mysql` and
`rsyslog-pgsql` are only suggested, because they ask configuration questions
during installation.

A profile names modules, not packages.  The overlay resolves each module to
the package that ships it on the target (an add-on, a bundle, or a native
package named through `native_modules`), so the same profile yields correct
dependencies under every package split.  Each profile package installs the
list of modules it covers as `/usr/share/rsyslog/profiles/<package>.modules`;
`package-feature-smoke.sh` loads every module listed there.
A module that cannot pass a bare load in a config check is marked
`"load_test": false` and left out of the list; this applies to `impcap`,
which refuses a configuration without an interface.

Both profiles depend on the exact build version of the base and their selected
packages. Published verification installs `standard` before `full`, then checks
the installed version, version-locked dependencies, module ownership, YAML
parsing, and module loading.
Scheduled workflow failures continue to create or update the
distribution-specific daily-stable failure issue.
