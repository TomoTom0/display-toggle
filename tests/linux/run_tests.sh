#!/bin/sh
# Build and run the platform-independent unit tests on Linux.
# Usage: sh tests/linux/run_tests.sh
set -e
cd "$(dirname "$0")/../.."
CXX="${CXX:-g++}"
FLAGS="-std=c++17 -Wall -Wextra -fsanitize=address,undefined -Itests/linux -I."
mkdir -p tmp/linux-tests
$CXX $FLAGS -o tmp/linux-tests/test_coord_util tests/test_coord_util.cpp src/coord_util.cpp
tmp/linux-tests/test_coord_util
$CXX $FLAGS -o tmp/linux-tests/test_profile_match tests/test_profile_match.cpp src/coord_util.cpp
tmp/linux-tests/test_profile_match
$CXX $FLAGS -o tmp/linux-tests/test_coord_fixes tests/test_coord_fixes.cpp src/coord_util.cpp
tmp/linux-tests/test_coord_fixes
$CXX $FLAGS -o tmp/linux-tests/test_update_logic tests/test_update_logic.cpp
tmp/linux-tests/test_update_logic
echo "All Linux tests passed."
