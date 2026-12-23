#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
PMO_SETTINGS_DIR="$(mktemp -d "${TMPDIR:-/tmp}/pmo-orchestra-settings.XXXXXX")"
export PMO_SETTINGS_DIR
export PMO_SETTINGS_GUARD=1
