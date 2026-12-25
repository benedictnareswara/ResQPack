// Just enough of a test framework. Each test runs in its own process, because the
// firmware keeps its state in globals and a test needs a freshly booted board.
#pragma once

#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <iostream>
#include <map>
#include <string>

inline int gFailedChecks = 0;

inline void check(bool ok, const char *expression, const char *file, int line) {
  if (!ok) {
    std::cerr << file << ":" << line << ": failed: " << expression << std::endl;
    gFailedChecks++;
  }
}

template <typename A, typename B>
void checkEqual(const A &actual, const B &expected, const char *expression, const char *file, int line) {
  if (!(actual == expected)) {
    std::cerr << file << ":" << line << ": " << expression << " is " << actual << ", expected " << expected
              << std::endl;
    gFailedChecks++;
  }
}

#define CHECK(expression) check((expression), #expression, __FILE__, __LINE__)
#define CHECK_EQ(actual, expected) checkEqual((actual), (expected), #actual, __FILE__, __LINE__)

struct Test {
  const char *name;
  void (*run)();
};

template <size_t N>
int runTests(const Test (&tests)[N]) {
  int failed = 0;
  for (const Test &test : tests) {
    std::fflush(nullptr);
    const pid_t child = fork();
    if (child == 0) {
      test.run();
      std::fflush(nullptr);
      _exit(gFailedChecks == 0 ? 0 : 1);
    }
    int status = 0;
    const bool passed = child > 0 && waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    std::cout << (passed ? "ok    " : "FAIL  ") << test.name << std::endl;
    failed += passed ? 0 : 1;
  }
  std::cout << N - failed << " of " << N << " passed" << std::endl;
  return failed == 0 ? 0 : 1;
}

// Parses one flat JSON object of strings and numbers, by the JSON grammar and nothing
// looser: no nan, no leading zeros, no trailing text. Returns an empty map on any error.
// String values keep their quotes, so that "1" and 1 stay different.
inline std::map<std::string, std::string> parseFlatJson(const std::string &json) {
  std::map<std::string, std::string> result;
  size_t at = 0;
  const auto take = [&](char c) { return at < json.size() && json[at] == c ? (at++, true) : false; };
  const auto digits = [&] {
    const size_t start = at;
    while (at < json.size() && json[at] >= '0' && json[at] <= '9') {
      at++;
    }
    return at - start;
  };
  const auto text = [&](std::string &out) {
    const size_t start = at;
    if (!take('"')) {
      return false;
    }
    while (at < json.size() && json[at] != '"') {
      if (json[at] < ' ' || json[at] == '\\') {
        return false;
      }
      at++;
    }
    if (!take('"')) {
      return false;
    }
    out = json.substr(start, at - start);
    return true;
  };
  const auto number = [&](std::string &out) {
    const size_t start = at;
    take('-');
    const bool leadingZero = at < json.size() && json[at] == '0';
    const size_t whole = digits();
    if (whole == 0 || (leadingZero && whole > 1) || (take('.') && digits() == 0)) {
      return false;
    }
    out = json.substr(start, at - start);
    return true;
  };

  if (!take('{')) {
    return {};
  }
  do {
    std::string key;
    std::string value;
    if (!text(key) || !take(':') || !(text(value) || number(value))) {
      return {};
    }
    if (!result.emplace(key.substr(1, key.size() - 2), value).second) {
      return {};
    }
  } while (take(','));
  return take('}') && at == json.size() ? result : std::map<std::string, std::string>();
}
