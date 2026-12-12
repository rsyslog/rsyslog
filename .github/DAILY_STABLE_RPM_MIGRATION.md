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

The generic EL10 build uses Mock with CentOS Stream 10 + EPEL and a CentOS
Stream packaging baseline. Treat its signed-pull migration as a pilot; it is
not proof that the produced RPMs install on native RHEL, nor does it cover
EL8 or EL9. Do not represent an EPEL build as a native RHEL artifact.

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
