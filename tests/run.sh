#!/bin/sh
# Runs the pure C++ core tests against this repo's map, with address and undefined behaviour checks when the compiler has them.
cd "$(dirname "$0")/.." || exit 1
c++ -std=c++17 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -o /tmp/core_test tests/test_core.cpp 2>/dev/null \
  || c++ -std=c++17 -Wall -Wextra -o /tmp/core_test tests/test_core.cpp || exit 1
/tmp/core_test map/params.csv || exit 1
c++ -std=c++17 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -o /tmp/library_test tests/test_library.cpp 2>/dev/null \
  || c++ -std=c++17 -Wall -Wextra -o /tmp/library_test tests/test_library.cpp || exit 1
/tmp/library_test || exit 1
c++ -std=c++17 -Wall -Wextra -fsanitize=address,undefined -o /tmp/s87_data_test tests/test_data.cpp 2>/dev/null || c++ -std=c++17 -Wall -Wextra -o /tmp/s87_data_test tests/test_data.cpp || exit 1
/tmp/s87_data_test || exit 1
c++ -std=c++17 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -o /tmp/device_test tests/test_device.cpp 2>/dev/null \
  || c++ -std=c++17 -Wall -Wextra -o /tmp/device_test tests/test_device.cpp || exit 1
/tmp/device_test map/params.csv || exit 1
c++ -std=c++17 -O2 -Wall -Wextra -o /tmp/resampler_test tests/test_resampler.cpp || exit 1
/tmp/resampler_test
