#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# imklog must use only the PRI that starts a kernel log line. A "<NN>"
# inside the text (for example a task name chosen by an unprivileged
# process) must not change facility or severity, also not after the
# kernel timestamp was stripped. A leading non-kernel PRI, as the kernel
# produces for /dev/kmsg writers, is still honored when permitted.
# Oracle: exact facility.severity and text of each message. Input comes
# from a regular file via LogPath, so the test does not need root.
# IMKLOG_KTEXT_YAML=YES loads the module through the YAML frontend.
. ${srcdir:=.}/diag.sh init
printf '<6><8>msgnum:1\n<6> <33>msgnum:2\n<6>[   12.345678] <8>msgnum:3\n<30>msgnum:4\n' > "$RSYSLOG_DYNNAME.kmsg"
generate_conf
if [ "${IMKLOG_KTEXT_YAML:-}" = YES ]; then
	require_yaml_support
	cat > "$RSYSLOG_DYNNAME.imklog.yaml" <<EOF
modules:
  - load: "../plugins/imklog/.libs/imklog"
    logpath: "$RSYSLOG_DYNNAME.kmsg"
    permitnonkernelfacility: "${IMKLOG_PERMIT_NONKERNEL:-on}"
EOF
	add_conf 'include(file="'${RSYSLOG_DYNNAME}'.imklog.yaml")'
else
	add_conf 'module(load="../plugins/imklog/.libs/imklog" logpath="'$RSYSLOG_DYNNAME'.kmsg"
       permitnonkernelfacility="'${IMKLOG_PERMIT_NONKERNEL:-on}'")'
fi
add_conf '
template(name="outfmt" type="string"
	 string="%syslogfacility-text%.%syslogseverity-text% %msg%\n")
if $syslogtag == "kernel:" then
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
if [ "${IMKLOG_PERMIT_NONKERNEL:-on}" == "on" ]; then
	wait_file_lines "$RSYSLOG_OUT_LOG" 4
	export EXPECTED='kern.info <8>msgnum:1
kern.info  <33>msgnum:2
kern.info  <8>msgnum:3
daemon.info msgnum:4'
else
	wait_file_lines "$RSYSLOG_OUT_LOG" 3
	export EXPECTED='kern.info <8>msgnum:1
kern.info  <33>msgnum:2
kern.info  <8>msgnum:3'
fi
shutdown_when_empty
wait_shutdown
cmp_exact
exit_test
