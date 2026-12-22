#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Run the http_request() maxReplySize scenario (exact-limit reply returned,
# one byte more rejected with a size diagnostic) with fmhttp and its
# maxReplySize parameter loaded through the YAML frontend.
export FMHTTP_REPLYSIZE_YAML=YES
. "${srcdir:=.}/rscript_http_request-replysize.sh"
