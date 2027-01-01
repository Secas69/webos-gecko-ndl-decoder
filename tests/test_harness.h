/*
 * Minimal check macros for the host tests.
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef WEBOS_NDL_TESTS_TEST_HARNESS_H_
#define WEBOS_NDL_TESTS_TEST_HARNESS_H_

#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>

namespace test_harness {

inline int& Failures() {
  static int failures = 0;
  return failures;
}

inline void ReportFailure(const char* file, int line, const std::string& text) {
  ++Failures();
  std::fprintf(stderr, "FAIL %s:%d: %s\n", file, line, text.c_str());
}

template <typename T>
inline std::string Describe(const T& value) {
  std::ostringstream stream;
  stream << value;
  return stream.str();
}

}  // namespace test_harness

#define CHECK(condition)                                              \
  do {                                                                \
    if (!(condition)) {                                               \
      ::test_harness::ReportFailure(__FILE__, __LINE__, #condition);  \
    }                                                                 \
  } while (false)

#define CHECK_EQ(actual, expected)                                    \
  do {                                                                \
    const auto actual_value = (actual);                               \
    const auto expected_value = (expected);                           \
    if (!(actual_value == expected_value)) {                          \
      ::test_harness::ReportFailure(                                  \
          __FILE__, __LINE__,                                         \
          std::string(#actual " == " #expected " (\"") +              \
              ::test_harness::Describe(actual_value) + "\" vs \"" +   \
              ::test_harness::Describe(expected_value) + "\")");         \
    }                                                                 \
  } while (false)

#define RUN_TEST(function)                                            \
  do {                                                                \
    std::printf("-- %s\n", #function);                                \
    function();                                                       \
  } while (false)

#define RETURN_RESULT()                                               \
  do {                                                                \
    if (::test_harness::Failures() == 0) {                            \
      std::printf("OK\n");                                            \
      return 0;                                                       \
    }                                                                 \
    std::printf("FAILED: %d check(s)\n",                              \
                ::test_harness::Failures());                          \
    return 1;                                                         \
  } while (false)

#endif /* WEBOS_NDL_TESTS_TEST_HARNESS_H_ */
