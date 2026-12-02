# SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
# SPDX-License-Identifier: BSD-2-Clause

ecm_add_tests(
    cellreferencetest.cpp
    formulatest.cpp
    numberformattest.cpp
    inputparsertest.cpp
    roundtriptest.cpp
    robustnesstest.cpp
    searchtest.cpp
    filtertest.cpp
    stresstest.cpp
    corpustest.cpp
    LINK_LIBRARIES kolumncore Qt6::Test
)

ecm_add_test(mainwindowtest.cpp LINK_LIBRARIES kolumngui Qt6::Test TEST_NAME mainwindowtest)
set_tests_properties(mainwindowtest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

ecm_add_test(foreignfilestest.cpp LINK_LIBRARIES kolumncore Qt6::Test TEST_NAME foreignfilestest)
target_compile_definitions(foreignfilestest PRIVATE TESTDATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")

ecm_add_test(commandstest.cpp LINK_LIBRARIES kolumngui Qt6::Test TEST_NAME commandstest)
set_tests_properties(commandstest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

ecm_add_test(documenttest.cpp LINK_LIBRARIES kolumngui Qt6::Test TEST_NAME documenttest)
set_tests_properties(documenttest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Partial repaints vs. full repaints, at 100 % and at a fractional scale
# (where dirty rectangles round outward into neighbouring cells' device pixels).
ecm_add_test(rendertest.cpp LINK_LIBRARIES kolumngui Qt6::Test TEST_NAME rendertest)
set_tests_properties(rendertest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=1")
add_test(NAME rendertest-scaled COMMAND rendertest)
set_tests_properties(rendertest-scaled PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=1.75")

ecm_add_test(colorschemetest.cpp LINK_LIBRARIES kolumngui Qt6::Test TEST_NAME colorschemetest)
set_tests_properties(colorschemetest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
