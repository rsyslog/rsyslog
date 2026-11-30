#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
cp -r ../../../common/ common
docker build $1 -t rsyslog/rsyslog_dev_base_centos:7 .
rm -r common
