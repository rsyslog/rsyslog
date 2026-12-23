#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
docker tag rsyslog/rsyslog_dev_base_centos:8 rsyslog/rsyslog_dev_base_centos:8_previous
docker push rsyslog/rsyslog_dev_base_centos:8_previous
