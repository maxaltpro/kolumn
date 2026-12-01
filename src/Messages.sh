#! /usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
# SPDX-License-Identifier: CC0-1.0

$EXTRACTRC `find . -name \*.ui -o -name \*.rc -o -name \*.kcfg` >> rc.cpp
$XGETTEXT `find . -name \*.cpp` -o $podir/kolumn.pot
rm -f rc.cpp
