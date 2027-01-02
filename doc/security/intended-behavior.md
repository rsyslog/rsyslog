# Known and intended behavior

These are design decisions, not flaws. Please do not send security reports
about them.

## omfile: message fields in `dynaFile` names without escaping

A `dynaFile` template may use message fields in the path. Existing
installations need this, for example to sort logs by host. Without escaping,
the sender decides part of the path. Whoever uses this mode accepts that
risk. In the default mode (`compatibility.defaults.secure="warn"`), rsyslogd
logs a warning at startup, so that everybody who uses this mode is informed.

omfile checks that the text of the path stays below the fixed directory of
the template. This check is a safety net. It is not meant to catch every
special case, for example symbolic links, bind mounts or races, and there
will be tricks to get around it. We do not extend it further. A check on the
text of a path can never be complete, and stricter rules would break
existing installations.

This is about the path that the sender chooses. Links that another local user
puts into a log directory are a separate matter: if rsyslogd runs as root and
such a link does not belong to root, omfile warns about it. In strict mode, or
with `followSymlinks="off"`, omfile does not follow it.

**How to be safe:** use `secpath-replace` or `securePath="replace"` on every
message field, or set `global(compatibility.defaults.secure="strict")`. Run
rsyslogd without root rights where possible.

**Reports:** we close reports about ways around the check in this mode with
a link to this page. This also applies when the report shows a new way.
Reports are welcome if the attack works in spite of `secpath-replace` or
`strict`.

The same applies to `dynErrorFile` in omelasticsearch, which uses the same
check.
