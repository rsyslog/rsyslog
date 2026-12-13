# Native RHEL Daily Stable pilot

The artifact-only build entry point covers three separate x86_64 targets:
RHEL 8, RHEL 9 and RHEL 10. They are distinct from the CentOS Stream / EPEL
targets. This change does not add a schedule, signing, a publisher, or an
archive allowlist. The public pull-request job runs unprivileged fixtures;
do **not** make this public repository's PRs run on an entitled builder.

## Trusted test inputs

- A disposable x86_64 builder with Mock provisioned through the approved
  entitlement path. The selected Mock profile must actually boot the matching
  native RHEL userspace and use only Red Hat BaseOS, AppStream and optionally
  CodeReady Builder for that major. No EPEL, UBI substitutions, or legacy RPM
  repository dependencies. Do not mount production workspaces or output paths.
- The Red Hat-signed `rsyslog` source RPM for each target, from the approved
  native RHEL source repository. Record and review its SHA-256 per target.
  The builder must trust the appropriate Red Hat public signing keys. No
  entitlement credentials belong in the repository or artifacts.
- A release-quality upstream tarball from a single reviewed rsyslog commit,
  stamped using `daily-version.py` in a disposable checkout before
  `make dist`. Use the same Europe/Berlin build date and commit for all targets.
  Native spec patches, package split and requirements are preserved; an
  incompatible vendor patch or missing dependency must fail the build, not
  fall back to another distribution or silently disable optional modules.

Run `devtools/release/rhel-daily-stable.sh` (without arguments for its usage)
once for each of the three targets. Use a fresh artifact directory for each
target. Generate a distinct release for same-day repeats with
`daily-version.py revision <run-number> <attempt>`. If needed, set `PYTHON`
to a pre-provisioned supported Python 3 interpreter (3.8 or newer). The
script creates an isolated Mock root, verifies source signature and
identity, records enabled repository IDs, builds source and binary RPMs and
checks the expected package EVR and GSSAPI file ownership. Neither the script
nor the hosted preflight signs, uploads, publishes, or changes any live job.

## Gate before test-archive publication

For each named target, record the exact starting SRPM, verify built files
and dependencies against the native baseline, install the exact versions on
a clean matching native RHEL system, and test upgrades from the prior native
and legacy packages. If a candidate does not succeed, report the exact
target and cause. The fixtures are not a substitute for these builds or
installs. Allowlisting a target or enabling a job is a separate change
after those checks.
