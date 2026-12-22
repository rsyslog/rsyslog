#!/bin/sh
# Test helper for mmexternal-errorfile.sh: consume one request and exit
# without replying, so every message hits the "program terminated while
# responding" skip path.
read -r line
exit 0
