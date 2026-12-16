#!/usr/bin/env bash
# Run a command that downloads something, again if it fails, so one refused
# request does not fail a whole workflow run. Only for steps that are safe to
# repeat: never wrap a build or a test in it.
#
#   bash tools/ci/retry.sh <command> [arguments...]
#
# CTR_RETRY_DELAY: seconds before the second attempt (default 15), doubled each time.
set -uo pipefail

attempts=4
delay="${CTR_RETRY_DELAY:-15}"
for ((n = 1; ; n++)); do
	"$@" && exit 0
	rc=$?
	if ((n == attempts)); then
		echo "retry: '$*' failed $attempts times (exit $rc)" >&2
		exit "$rc"
	fi
	echo "retry: attempt $n of '$*' failed (exit $rc); again in ${delay}s" >&2
	sleep "$delay"
	delay=$((delay * 2))
done
