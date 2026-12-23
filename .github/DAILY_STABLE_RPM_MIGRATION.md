# Daily Stable RPM migration candidates

This matrix is the compatibility scope for the new archive, not a list of
enabled builds. Do not mix it with Scheduled Stable or change a legacy job for
this rollout. Legacy parity is initially x86_64; other arches may be tested
separately where already available.

| Target | Legacy priority | Build baseline to verify |
| --- | --- | --- |
| RHEL 8 | critical | Native RHEL 8, no implicit EPEL or legacy repository dependencies |
| RHEL 9 | critical | Native RHEL 9, no implicit EPEL or legacy repository dependencies |
| RHEL 10 | critical | Native RHEL 10, no implicit EPEL or legacy repository dependencies |
| EPEL 8 | critical | Supported EL8 baseline plus EPEL 8; legacy Mock uses archived CentOS Stream 8, which is not the proposed new baseline |
| EPEL 9 | non-critical | EL9 plus EPEL 9 |
| EPEL 10 | non-critical | EL10 plus EPEL 10 |

The EL10 build (`el10_daily_stable.yml`) covers the EPEL 10 row. It keeps
the legacy Adiscon package layout: the spec comes from
`rsyslog/rsyslog-pkg-rhel-centos` (`v8-stable-el7.spec`, EPEL flavour) and
builds with Mock on AlmaLinux 10 + EPEL. Unlike the legacy job, it does not
build third-party libraries itself. It uses CRB librdkafka and EPEL
qpid-proton instead of bundled or downloaded copies, and it skips the HTML
manual, which the legacy job built with Sphinx from PyPI. The policy's
`spec_replacements` record each of these edits. This is not proof that the
produced RPMs install on native RHEL, nor does it cover EL8 or EL9. Do not
represent an EPEL build as a native RHEL artifact. The verification job
lists the subpackages that need EPEL or CRB on each EL10 rebuild.

For each row, record the baseline source RPM or dist-git commit, exact Mock
configuration and dependency repos. Verify the default dependency and module
ownership (including lmnsd_gssapi.so in rsyslog-gssapi where GSSAPI is
enabled), then install exact versions in clean matching environments. Test the
legacy-to-new upgrade against real installed packages and the public native
package set; compare versions before publishing. Any package-name or file
ownership transition needs its own review. A bundle adds one target-specific
artifact and prefix to the archive pull configuration only after the build,
package checks and review have succeeded. Publish to the test archive before
considering a schedule.
