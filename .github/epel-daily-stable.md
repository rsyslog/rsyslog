# Independent EPEL Daily Stable package pilot

This is a non-publishing candidate, not an enabled archive or a Fedora EPEL
submission. EPEL is a dependency repository, not a Linux distribution.
Each leg uses a distinct current AlmaLinux + EPEL x86_64 Mock target:

| Artifact target | Mock profile | AlmaLinux AppStream source baseline |
| --- | --- | --- |
| EPEL 8 | `alma+epel-8-x86_64` | `rsyslog-8.2102.0-15.el8_10.5.src.rpm` |
| EPEL 9 | `alma+epel-9-x86_64` | `rsyslog-8.2604.0-4.el9_9.1.src.rpm` |
| EPEL 10 | `alma+epel-10-x86_64` | `rsyslog-8.2604.0-5.el10_3.4.src.rpm` |

The EL8 leg uses maintained EL8, not archived CentOS Stream 8. Normal PR runs build EPEL 9 and 10 only. EL8 is an explicit manual pilot after downstream patch review. Against the candidate source, none of the 33 pinned EL8 patches applied or reversed with zero fuzz. The existing policy proved one through upstream history; code review, rebase or a proven equivalent is required for the remaining 32. Do not copy the legacy recipe as a shortcut: it needs extra dependencies outside standard AlmaLinux and EPEL and unpinned build-time source downloads. The EL10
leg is independent of the existing CentOS Stream 10 + EPEL generic build.
Native RHEL and legacy CI are separate. Pinned SRPM digests live in the
workflow; Mock version, source commit, package names, architectures, and
EVRs are recorded in the artifacts. The shared policy rejects unreviewed
distribution backports. An EL8 failure there is a migration blocker,
not a reason to bypass the patch policy.

Candidate packages are validated for the configured EVR and single
`lmnsd_gssapi.so` ownership by `rsyslog-gssapi`. All ordinary candidate
RPMs are then installed in disposable, matching AlmaLinux OCI images
pinned by digest with EPEL enabled. Clean install and upgrade from
AlmaLinux's published packages are independent transactions; both run the
YAML/module smoke checks.
These tests do not establish parity or upgrades from every legacy Adiscon
package split. Before enabling publication, compare actual native and
legacy package manifests, test legacy-to-new upgrades, and separately
review adding the three proposed `rpm/daily-stable/epel/<major>` archive
prefixes. This workflow does not sign, publish, activate a schedule, or
change production configuration.
