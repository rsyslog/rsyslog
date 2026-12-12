#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
docker tag rsyslog/rsyslog_dev_buildbot_suse:tumbleweed_previous rsyslog/rsyslog_dev_buildbot_suse:tumbleweed
docker push rsyslog/rsyslog_dev_buildbot_suse:tumbleweed
