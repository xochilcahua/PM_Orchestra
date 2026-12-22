#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
R=xochilcahua/PM_Orchestra; B=$1; W=${2:-ci.yml}
cd "$(dirname "$0")/../.." || exit 1
for i in 1 2 3; do git push -q origin "$B" 2>/dev/null && break; [ $i = 3 ] && { echo "push failed"; exit 1; }; sleep 20; done
sha=$(git rev-parse "$B")
gh workflow run "$W" -R $R --ref "$B" >/dev/null || exit 1
for i in $(seq 20); do sleep 4; id=$(gh run list -R $R -w "$W" -b "$B" -c "$sha" -e workflow_dispatch -L 1 --json databaseId -q '.[0].databaseId'); [ -n "$id" ] && break; done
[ -n "$id" ] || { echo "no run found"; exit 1; }
gh run watch "$id" -R $R -i 60 --exit-status >/dev/null 2>&1
gh run view "$id" -R $R --json conclusion,headSha,url -q '.conclusion+" "+.headSha[0:7]+" "+.url'
gh run view "$id" -R $R --log-failed 2>/dev/null | grep -iE 'error|fail|undefined|fatal' | cut -f3- | cut -c30-260 | head -20
