#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
docker tag rsyslog/rsyslog_dev_base_ubuntu:24.04 rsyslog/rsyslog_dev_base_ubuntu:24.04_previous
docker push rsyslog/rsyslog_dev_base_ubuntu:24.04_previous
