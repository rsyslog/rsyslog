#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Rotate three generations of an exact-path input. A renamed file can
# disappear from the watched namespace before the reader opens it.
# Require output and a published state file for the current inode before
# each rename, then check every ID and the final one-file upper bound.
. "${srcdir:=.}/diag.sh" check-inotify-only
. ${srcdir:=.}/diag.sh init
export TESTMESSAGES=1000
TESTMESSAGESFULL=$((3 * $TESTMESSAGES - 1))
export TESTMESSAGESFULL
# export RSYSLOG_DEBUG="debug nostdout noprintmutexaction"
# export RSYSLOG_DEBUGLOG="log"

generate_conf
add_conf '
$WorkDirectory '$RSYSLOG_DYNNAME'.spool

# Enable debug for state file operations
global(
	debug.whitelist="on"
	debug.files=["imfile.c"]
)

module(	load="../plugins/imfile/.libs/imfile"
	mode="inotify"
)

input(type="imfile"
	File="./'$RSYSLOG_DYNNAME'.input.log"
	Tag="file:"
	Severity="error"
	Facility="local7"
	addMetadata="on"
	PersistStateInterval="100"
	deleteStateOnFileMove="on"
)

$template outfmt,"%msg:F,58:2%\n"
if $msg contains "msgnum:" then
 action(
   type="omfile"
   file=`echo $RSYSLOG_OUT_LOG`
   template="outfmt"
 )
'

print_state_files() {
	local round=$1
	echo "=== State files after round $round ==="
	if [ -d "$RSYSLOG_DYNNAME.spool" ]; then
		echo "State files in spool directory:"
		local state_count
		state_count=$(ls -1 "$RSYSLOG_DYNNAME.spool/"imfile-state* 2>/dev/null | wc -l)
		echo "Total state files found: $state_count"

		if [ $state_count -eq 0 ]; then
			echo "No state files found"
		else
			ls -la "$RSYSLOG_DYNNAME.spool/"imfile-state* 2>/dev/null
			echo ""

			for statefile in "$RSYSLOG_DYNNAME.spool/"imfile-state*; do
				if [ -f "$statefile" ]; then
					echo "State file: $(basename "$statefile")"
					echo "  Size: $(stat -c%s "$statefile" 2>/dev/null || echo "unknown") bytes"
					echo "  Modified: $(stat -c%y "$statefile" 2>/dev/null || echo "unknown")"
					echo "  Contents:"
					if [ -r "$statefile" ]; then
						cat "$statefile" 2>/dev/null | jq . 2>/dev/null | sed 's/^/    /' || {
							echo "    Raw contents (not valid JSON):"
							cat "$statefile" 2>/dev/null | sed 's/^/    /'
						}
					else
						echo "    Cannot read file (permissions?)"
					fi
					echo ""
				fi
			done
		fi
	else
		echo "Spool directory does not exist"
	fi
	echo ""
}

print_inode_info() {
	local round=$1
	echo "=== Inode information after round $round ==="
	for file in "$RSYSLOG_DYNNAME".input.log*; do
		if [ -f "$file" ]; then
			local inode
			inode=$(stat -c%i "$file" 2>/dev/null || echo "N/A")
			local size
			size=$(stat -c%s "$file" 2>/dev/null || echo "N/A")
			echo "File: $file - Inode: $inode - Size: $size bytes"
		fi
	done
	echo ""
}

write_log_lines() {
	local round=$1
	local start_num
	start_num=$((($round - 1) * $TESTMESSAGES))
	echo "Writing $TESTMESSAGES log lines for round $round (starting from msgnum $start_num)"
	./inputfilegen -m $TESTMESSAGES -i $start_num >> "$RSYSLOG_DYNNAME.input.log" || error_exit 1
}

rotate_logs() {
	echo "Rotating logs..."
	if [ -f "$RSYSLOG_DYNNAME.input.log.3" ]; then
		echo "  Removing $RSYSLOG_DYNNAME.input.log.3"
		rm -f "$RSYSLOG_DYNNAME.input.log.3"
	fi
	if [ -f "$RSYSLOG_DYNNAME.input.log.2" ]; then
		echo "  Moving $RSYSLOG_DYNNAME.input.log.2 to $RSYSLOG_DYNNAME.input.log.3"
		mv "$RSYSLOG_DYNNAME.input.log.2" "$RSYSLOG_DYNNAME.input.log.3" || error_exit 1
	fi
	if [ -f "$RSYSLOG_DYNNAME.input.log.1" ]; then
		echo "  Moving $RSYSLOG_DYNNAME.input.log.1 to $RSYSLOG_DYNNAME.input.log.2"
		mv "$RSYSLOG_DYNNAME.input.log.1" "$RSYSLOG_DYNNAME.input.log.2" || error_exit 1
	fi
	if [ -f "$RSYSLOG_DYNNAME.input.log" ]; then
		echo "  Moving $RSYSLOG_DYNNAME.input.log to $RSYSLOG_DYNNAME.input.log.1"
		mv "$RSYSLOG_DYNNAME.input.log" "$RSYSLOG_DYNNAME.input.log.1" || error_exit 1
	fi
}

# Create initial empty input file
touch "$RSYSLOG_DYNNAME.input.log"

startup

wait_generation() {
    local round=$1 inode state deadline
    inode=$(stat -c%i "$RSYSLOG_DYNNAME.input.log") || error_exit 1
    wait_file_lines --abort-on-oversize "$RSYSLOG_OUT_LOG" "$((round * TESTMESSAGES))"
    deadline=$((SECONDS + TB_TEST_TIMEOUT))
    while (( SECONDS < deadline )); do
        for state in "$RSYSLOG_DYNNAME.spool/imfile-state:$inode:"*; do
            case "$state" in *.tmp.*) continue ;; esac
            [ -s "$state" ] && return 0
        done
        "$TESTTOOL_DIR/msleep" 100
    done
    print_state_files "$round"
    error_exit 1 "no published state for inode $inode in round $round"
}

# Perform 3 rounds of write->rotate cycle
for round in 1 2 3; do
	echo ""
	echo "=== ROUND $round ==="

	# Write log lines
	write_log_lines $round

	# Print inode information
	print_inode_info "round $round (after write)"

	wait_generation "$round"
	rotate_logs

	# Check state files
	print_state_files $round

	# Print inode information after rotation
	print_inode_info "round $round (after rotation)"
done

# Verify we got the expected number of messages
expected_messages=$((3 * $TESTMESSAGES))
wait_file_lines --abort-on-oversize "$RSYSLOG_OUT_LOG" "$expected_messages"
shutdown_when_empty
wait_shutdown

seq_check 0 $TESTMESSAGESFULL
print_state_files "after shutdown"

# The final input was also moved. At most its last state may remain.
state_count=$(ls -1 "$RSYSLOG_DYNNAME.spool/"imfile-state* 2>/dev/null | wc -l)
if [ $state_count -gt 1 ]; then
	echo "FAIL: Multiple state files found ($state_count) - expected max 1"
	error_exit 1
fi

# Cleanup
echo ""
echo "=== CLEANUP ==="
echo "Removing generated files..."
rm -f "$RSYSLOG_DYNNAME".input.log*
rm -rf "$RSYSLOG_DYNNAME.spool"
echo "Cleanup completed"

exit_test
