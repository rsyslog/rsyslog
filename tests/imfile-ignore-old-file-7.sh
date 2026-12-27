#! /bin/bash
# SPDX-License-Identifier: Apache-2.0
# Read a file and ignore another one from an old symlink
echo [imfile-ignore-old-file-7.sh]
. ${srcdir:=.}/diag.sh init
. $srcdir/diag.sh check-inotify
generate_conf
add_conf '
module(load="../plugins/imfile/.libs/imfile")
input(type="imfile"
      File="./'$RSYSLOG_DYNNAME'.symlink/'$RSYSLOG_DYNNAME'.input.ignore3.*"
      ignoreolderthan="86400"
      Tag="file:"
      ruleset="ruleset")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
ruleset(name="ruleset") {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'

# create a log for testing
mkdir ./$RSYSLOG_DYNNAME.source
./inputfilegen -m 1000 > ./$RSYSLOG_DYNNAME.source/${RSYSLOG_DYNNAME}.input.ignore3.1
touch -m -t 201806010000.00 ./$RSYSLOG_DYNNAME.source/${RSYSLOG_DYNNAME}.input.ignore3.1

./inputfilegen -m 1000 -i 1000 > ./$RSYSLOG_DYNNAME.source/${RSYSLOG_DYNNAME}.input.ignore3.2

echo "source file date: "
ls -alth ./$RSYSLOG_DYNNAME.source/${RSYSLOG_DYNNAME}.input.ignore3.* #DEBUG

# create symlink
ln -sf ./$RSYSLOG_DYNNAME.source/ ./$RSYSLOG_DYNNAME.symlink

# apply old date to symlink
touch -h -t 201806010000.00 ./$RSYSLOG_DYNNAME.symlink

echo "symlink date"
ls -alth ./$RSYSLOG_DYNNAME.symlink #DEBUG

echo "File dates:"
ls -alth ./$RSYSLOG_DYNNAME.symlink/${RSYSLOG_DYNNAME}.input.ignore3.* #DEBUG

startup
# shutdown_when_empty only proves empty queues, not that imfile has read
# the data written above, so wait for the expected output first.
wait_file_lines $RSYSLOG_OUT_LOG 1000
# shut down rsyslogd when done processing messages
shutdown_when_empty 
# we need to wait until rsyslogd is finished!
wait_shutdown
# check log file
seq_check 1000 1999

# cleanup
unlink ./$RSYSLOG_DYNNAME.symlink
rm -rf ./$RSYSLOG_DYNNAME.source

exit_test
