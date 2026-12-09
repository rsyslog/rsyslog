# Distro Security Data

Two generated data sets help answer, for a security advisory, who is affected
by default and what protects them:

- `distro-component-package-map.json` maps upstream rsyslog module files to
  the public distribution packages that ship them. It answers "if an advisory
  names `mmpstrucdata`, which distro package, if any, ships that module?"
- `distro-exposure-profiles.json` (with the table
  `distro-exposure-summary.md`) describes, per distribution and for rsyslog's
  own packages and container images, how rsyslogd runs out of the box: the
  rsyslog version shipped, the modules and actions the shipped configuration
  activates, network listeners, whether rsyslogd keeps root or drops
  privileges, systemd hardening in the unit, and the AppArmor or SELinux
  default.

## Where the data lives

The weekly `distro security data` workflow
(`.github/workflows/distro_component_package_map.yml`) regenerates both data
sets and commits them to the `automation/distro-security-data` branch. Every
run commits, so the `generated_at` field shows when the data was last
refreshed. The data is not kept on `main` and is not part of release tarballs.

Generators:

- `scripts/generate_distro_component_map.py`
- `scripts/generate_distro_exposure_profiles.py` (unit tests:
  `devtools/tests/test_distro_exposure_profiles.py`)

## Exposure profile targets

Target keys match the distribution keys used for per-case exposure rows in
security assessments:

| Key | Source |
|---|---|
| `debian-12`, `debian-13` | deb.debian.org release, updates and security suites |
| `ubuntu-22.04`, `ubuntu-24.04`, `ubuntu-26.04` | archive.ubuntu.com release, updates and security pockets |
| `rhel-8`, `rhel-9`, `rhel-10` | AlmaLinux binary rebuilds (BaseOS and AppStream) as a stand-in for RHEL |
| `fedora-44`, `fedora-45` | Fedora release and updates repositories |
| `opensuse-leap-16.0`, `opensuse-tumbleweed` | download.opensuse.org |
| `alpine-3.23`, `alpine-3.24` | Alpine main repository |
| `arch` | Arch Linux extra repository (`not_found` while rsyslog is only in the AUR) |
| `adiscon-ppa` | Adiscon v8-stable PPA, Ubuntu 24.04 |
| `adiscon-daily` | packages.rsyslog.com daily stable, Ubuntu 26.04 |
| `adiscon-rpm` | rpms.adiscon.com v8-stable, EL 9 |
| `docker` | `packaging/docker/rsyslog` in this repository, one entry per image variant |

For each package target the generator picks the newest `rsyslog` package
across the listed repositories, downloads it and reads `/etc/rsyslog.conf`,
the files it includes from the same package, the systemd unit, any AppArmor
profile and, for deb packages, AppArmor handling in `postinst`. It never
installs or runs a package.

## Caveats

- The data is generated from public package metadata and is not authoritative
  for any distribution.
- `shipped` means public metadata lists the module file in a package;
  `not_shipped` means the searched repositories did not list it. A shipped
  module is not necessarily loaded.
- Exposure profiles cover only the `rsyslog` package itself. Configuration
  dropped into `rsyslog.d` by other packages or by administrators is not
  covered; `unresolved_includes` lists include patterns with no file in the
  package.
- `privileges: privdrop` means rsyslogd opens its inputs as root and then
  drops to the named user.
- `mac_default` (whether the distribution enables AppArmor or SELinux and the
  SELinux domain) is static knowledge kept in the generator, not read from the
  package. Whether confinement stops a specific attack must still be checked
  per case.
- Whether a distribution installs rsyslog by default is only partly visible:
  the deb `Priority` field and RPM comps groups are recorded where available.
- Custom builds, third-party repositories and downstream patches are outside
  this data. Confirm downstream-specific security claims with the relevant
  distribution security team before publication.
- A target whose repository could not be read is recorded with status
  `error` or `not_found` and its errors; it does not stop the other targets.
