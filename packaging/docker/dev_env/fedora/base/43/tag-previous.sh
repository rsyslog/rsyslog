#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
docker tag rsyslog/rsyslog_dev_base_fedora:43 rsyslog/rsyslog_dev_base_fedora:43_previous
docker push rsyslog/rsyslog_dev_base_fedora:43_previous
