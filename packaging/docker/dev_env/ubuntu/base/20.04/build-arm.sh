#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
docker build $1 -t rsyslog/rsyslog_dev_base_ubuntu-arm:20.04 -f Dockerfile.arm .
printf "ready to run docker push rsyslog/rsyslog_dev_base_ubuntu-arm:20.04\n"
