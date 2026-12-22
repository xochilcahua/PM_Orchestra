#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
R=xochilcahua/PM_Orchestra; N=$1; B=$2; T=$3; CI=$4; NOTES=$5
cd "$(dirname "$0")/../.."
MSG="Merge #$N: $T

Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>"
[ "$(git branch --show-current)" = main ] || { echo "not on main"; exit 1; }
if [ "$(git rev-parse -q --verify MERGE_HEAD)" = "$(git rev-parse "$B")" ]; then git commit -qm "$MSG"
else [ -z "$(git status --porcelain)" ] || { echo "main checkout not clean"; exit 1; }
git merge --no-ff "$B" -m "Merge #$N: $T

Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>" >/dev/null || { echo "CONFLICTS:"; git diff --name-only --diff-filter=U; exit 2; }
fi
git push -q origin main
S=$(git rev-parse --short HEAD)
{ echo "Auditor: PASS. Merged in $S."; echo; echo "Evidence: https://github.com/$R/tree/$S/evidence/$N"; echo "Linux CI on the branch: $CI"; echo; cat "$NOTES"; } > /tmp/pmo-close.$$
gh issue close $N -R $R -c "$(cat /tmp/pmo-close.$$)" >/dev/null; rm /tmp/pmo-close.$$
body=$(gh issue view 6 -R $R --json body -q .body)
body=$(printf '%s\n' "$body" | sed -E "s/^- \[ \] (#$N( .*)?)$/- [x] \1/")
printf '%s\n' "$body" | gh issue edit 6 -R $R --body-file - >/dev/null
git worktree remove --force .worktrees/$N; git branch -d "$B" >/dev/null; git push -q origin --delete "$B" 2>/dev/null || true
echo "merged #$N as $S"
