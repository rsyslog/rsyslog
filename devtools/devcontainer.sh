#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This scripts uses an rsyslog development container to execute given
# command inside it.
# Note: command line parameters are passed as parameters to the container,
# with the notable exception that -ti, --rm, and --no-pull, if given before the
# container command, are handled by this wrapper.
#
# use env var DOCKER_RUN_EXTRA_OPTS to provide extra options to docker run
# command.
#
# TO MODIFIY BEHAVIOUR, use
# RSYSLOG_CONTAINER_UID, format uid:gid,
#                   to change the users container is run under
#                   set to "" to use the container default settings
#                   (no local mapping)
set -e

optrm=""
ti=""
no_pull=""

while [ $# -gt 0 ]; do
	case "$1" in
		# Docker run --rm removes the container and its associated anonymous
		# volumes on normal exit. This matters for dev images that declare
		# VOLUME.
		--rm)
			optrm="--rm=true"
			shift 1
			;;
		-ti)
			ti="-ti"
			shift 1
			;;
		--no-pull)
			no_pull="yes"
			shift 1
			;;
		*)
			break
			;;
	esac
done

if [ "$RSYSLOG_HOME" == "" ]; then
	RSYSLOG_HOME=$(pwd)
	export RSYSLOG_HOME
	echo info: RSYSLOG_HOME not set, using "$RSYSLOG_HOME"
fi

if [ -z "$RSYSLOG_DEV_CONTAINER" ]; then
	RSYSLOG_DEV_CONTAINER=$(cat "$RSYSLOG_HOME"/devtools/default_dev_container)
fi

git_common_dir_mount=()
if [ -f "$RSYSLOG_HOME/.git" ] && command -v git >/dev/null 2>&1; then
	git_common_dir=$(git -C "$RSYSLOG_HOME" rev-parse --path-format=absolute --git-common-dir 2>/dev/null || true)
	if [ -n "$git_common_dir" ] && [ -d "$git_common_dir" ]; then
		case "$git_common_dir" in
			"$RSYSLOG_HOME"/*) ;;
			*) git_common_dir_mount=(-v "$git_common_dir:$git_common_dir") ;;
		esac
	fi
fi

printf '/rsyslog is mapped to %s \n' "$RSYSLOG_HOME"
printf 'using container %s\n' "$RSYSLOG_DEV_CONTAINER"
if [ "$no_pull" == "yes" ]; then
	printf 'not pulling container (--no-pull)\n'
else
	printf 'pulling container...\n'
	# Registry and CDN errors are usually transient, so retry before failing
	# the whole job. A permanent error still fails, about 30 seconds later.
	pull_attempt=1
	pull_max_attempts=3
	until docker pull "$RSYSLOG_DEV_CONTAINER"; do
		if [ "$pull_attempt" -ge "$pull_max_attempts" ]; then
			printf 'container pull failed after %d attempts\n' "$pull_attempt" >&2
			exit 1
		fi
		pull_delay=$((pull_attempt * 10))
		printf 'container pull failed (attempt %d of %d), retrying in %d seconds\n' \
			"$pull_attempt" "$pull_max_attempts" "$pull_delay" >&2
		sleep "$pull_delay"
		pull_attempt=$((pull_attempt + 1))
	done
fi
container_uid_args=
container_uid_spec=
if [ "${RSYSLOG_CONTAINER_UID+x}" ]; then
	if [ -n "$RSYSLOG_CONTAINER_UID" ]; then
		case "$RSYSLOG_CONTAINER_UID" in
			-u\ *)
				container_uid_args="$RSYSLOG_CONTAINER_UID"
				container_uid_spec=${RSYSLOG_CONTAINER_UID#-u }
				;;
			-u*)
				container_uid_args="$RSYSLOG_CONTAINER_UID"
				container_uid_spec=${RSYSLOG_CONTAINER_UID#-u}
				;;
			*)
				container_uid_args="-u $RSYSLOG_CONTAINER_UID"
				container_uid_spec="$RSYSLOG_CONTAINER_UID"
				;;
		esac
	fi
else
	container_uid_spec="$(id -u):$(id -g)"
	container_uid_args="-u $container_uid_spec"
fi
passwd_group_mounts=
devcontainer_userdb_tmp=
devcontainer_userdb_cid=
cleanup_devcontainer_userdb() {
	if [ -n "$devcontainer_userdb_cid" ]; then
		docker rm -v "$devcontainer_userdb_cid" >/dev/null 2>&1 || true
	fi
	if [ -n "$devcontainer_userdb_tmp" ]; then
		rm -rf "$devcontainer_userdb_tmp"
	fi
}
case "$container_uid_spec" in
	[0-9]*:[0-9]*)
	container_uid="${container_uid_spec%%:*}"
	container_gid="${container_uid_spec##*:}"
	devcontainer_userdb_tmp="$(mktemp -d)"
	trap cleanup_devcontainer_userdb EXIT
	devcontainer_userdb_cid=$(docker create "$RSYSLOG_DEV_CONTAINER")
	docker cp "$devcontainer_userdb_cid:/etc/passwd" "$devcontainer_userdb_tmp/passwd"
	docker cp "$devcontainer_userdb_cid:/etc/group" "$devcontainer_userdb_tmp/group"
	docker cp "$devcontainer_userdb_cid:/etc/shadow" "$devcontainer_userdb_tmp/shadow"
	if ! awk -F: -v uid="$container_uid" '$3 == uid { found = 1 } END { exit found ? 0 : 1 }' \
		"$devcontainer_userdb_tmp/passwd"; then
		container_user="rsyslog-dev-$container_uid"
		shadow_last_change=$(($(date +%s) / 86400))
		printf 'rsyslog-dev-%s:x:%s:%s:rsyslog devcontainer user:/rsyslog:/bin/bash\n' \
			"$container_uid" "$container_uid" "$container_gid" >> "$devcontainer_userdb_tmp/passwd"
		printf '%s::%s:0:99999:7:::\n' "$container_user" "$shadow_last_change" >> \
			"$devcontainer_userdb_tmp/shadow"
	fi
	if ! awk -F: -v gid="$container_gid" '$3 == gid { found = 1 } END { exit found ? 0 : 1 }' \
		"$devcontainer_userdb_tmp/group"; then
		printf 'rsyslog-dev-%s:x:%s:\n' "$container_gid" "$container_gid" >> "$devcontainer_userdb_tmp/group"
	fi
	chmod 0644 "$devcontainer_userdb_tmp/passwd" "$devcontainer_userdb_tmp/group"
	chmod 0640 "$devcontainer_userdb_tmp/shadow"
	passwd_group_mounts="-v $devcontainer_userdb_tmp/passwd:/etc/passwd:ro"
	passwd_group_mounts="$passwd_group_mounts -v $devcontainer_userdb_tmp/group:/etc/group:ro"
	passwd_group_mounts="$passwd_group_mounts -v $devcontainer_userdb_tmp/shadow:/etc/shadow:ro"
	;;
esac
printf 'user ids: %s:%s\n' "$(id -u)" "$(id -g)"
printf 'container_uid: %s\n' "$container_uid_args"
printf 'container cmd: %s\n' "$*"
# DOCKER_RUN_EXTRA_OPTS and DOCKER_RUN_EXTRA_FLAGS intentionally support
# multiple docker-run arguments.
# shellcheck disable=SC2086
docker run $ti $optrm $DOCKER_RUN_EXTRA_OPTS \
	-e RSYSLOG_CONFIGURE_OPTIONS_EXTRA \
	-e RSYSLOG_CONFIGURE_OPTIONS_OVERRIDE \
	-e CC \
	-e CFLAGS \
	-e LDFLAGS \
	-e LSAN_OPTIONS \
	-e TSAN_OPTIONS \
	-e UBSAN_OPTIONS \
	-e CI_MAKE_OPT \
	-e CI_MAKE_CHECK_OPT \
	-e CI_MAKE_CHECK_TESTS \
	-e CI_CHECK_CMD \
	-e RSYSLOG_FLAKE_PHASE_NAME \
	-e CI_CONFIGURE_CACHE \
	-e CI_CONFIGURE_CACHE_FILE \
	-e CI_BUILD_URL \
	-e CI_CODECOV_TOKEN \
	-e CI_VALGRIND_SUPPRESSIONS \
	-e CI_SANITIZE_BLACKLIST \
	-e RSYSLOG_TESTBENCH_LOAD_TWICE \
	-e ABORT_ALL_ON_TEST_FAIL \
	-e USE_AUTO_DEBUG \
	-e RSYSLOG_STATSURL \
	-e RSYSLOG_TESTBENCH_EXTERNAL_ES_URL \
	-e RSYSLOG_TESTBENCH_EXTERNAL_ES_HOST \
	-e RSYSLOG_TESTBENCH_EXTERNAL_ES_PORT \
	-e RSYSLOG_TESTBENCH_EXTERNAL_VM_URL \
	-e RSYSLOG_TESTBENCH_BASE_SHA \
	-e RSYSLOG_TESTBENCH_HEAD_SHA \
	-e RSYSLOG_TESTBENCH_CHANGED_FILES \
	-e RSYSLOG_TESTBENCH_FORCE_SERVICE_TESTS \
	-e RSYSLOG_TESTBENCH_FORCE_ELASTICSEARCH_TESTS \
	-e RSYSLOG_TESTBENCH_FORCE_MYSQL_TESTS \
	-e RSYSLOG_TESTBENCH_FORCE_LIBDBI_TESTS \
	-e RSYSLOG_TESTBENCH_FORCE_KAFKA_TESTS \
	-e RSYSLOG_TESTBENCH_SKIP_SERVICE_RELEVANCE \
	-e CODECOV_commit_sha \
	-e CODECOV_repo_slug \
	-e VCS_SLUG \
	-e VERBOSE \
	--cap-add SYS_ADMIN \
	--cap-add SYS_PTRACE \
	$container_uid_args \
	$passwd_group_mounts \
	"${git_common_dir_mount[@]}" \
	$DOCKER_RUN_EXTRA_FLAGS \
	-v "$RSYSLOG_HOME":/rsyslog "$RSYSLOG_DEV_CONTAINER" "$@"
