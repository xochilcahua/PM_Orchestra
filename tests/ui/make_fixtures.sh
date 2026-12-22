#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
cmake --build build --target pmo_make_ui_fixtures
./build/tests/pmo_make_ui_fixtures tests/ui/fixtures
