#pragma once
#include <iostream>
#include <string>
#include <functional>
#include <vector>
#include <sstream>

namespace minitest {

struct TestCase {
  const char* name;
  std::function<void()> fn;
};

inline std::vector<TestCase>& registry() {
  static std::vector<TestCase> tests;
  return tests;
}

inline void add(const char* name, std::function<void()> fn) {
  registry().push_back({name, std::move(fn)});
}

struct Failure : std::exception {
  std::string msg;
  explicit Failure(std::string m) : msg(std::move(m)) {}
  const char* what() const noexcept override { return msg.c_str(); }
};

inline void fail(const char* file, int line, const std::string& message) {
  std::ostringstream oss;
  oss << file << ":" << line << " - " << message;
  throw Failure(oss.str());
}

inline int run_all() {
  int passed = 0;
  int failed = 0;

  for (const auto& t : registry()) {
    try {
      t.fn();
      ++passed;
      std::cout << "[PASS] " << t.name << "\n";
    } catch (const Failure& f) {
      ++failed;
      std::cout << "[FAIL] " << t.name << "\n"
                << "       " << f.what() << "\n";
    } catch (const std::exception& e) {
      ++failed;
      std::cout << "[FAIL] " << t.name << "\n"
                << "       unexpected exception: " << e.what() << "\n";
    } catch (...) {
      ++failed;
      std::cout << "[FAIL] " << t.name << "\n"
                << "       unknown exception\n";
    }
  }

  std::cout << "\nSummary: " << passed << " passed, " << failed << " failed\n";
  return failed == 0 ? 0 : 1;
}

} // namespace minitest

#define TEST(name) \
  static void name(); \
  namespace { const bool name##_registered = (minitest::add(#name, name), true); } \
  static void name()

#define REQUIRE(cond) \
  do { if (!(cond)) minitest::fail(__FILE__, __LINE__, std::string("REQUIRE failed: ") + #cond); } while (0)

#define REQUIRE_MSG(cond, msg) \
  do { if (!(cond)) minitest::fail(__FILE__, __LINE__, std::string("REQUIRE failed: ") + #cond + " | " + (msg)); } while (0)

#define REQUIRE_EQ(a,b) \
  do { auto _a=(a); auto _b=(b); if (!(_a==_b)) { \
    std::ostringstream _oss; _oss << "REQUIRE_EQ failed: " << #a << " == " << #b \
    << " (left=" << _a << ", right=" << _b << ")"; \
    minitest::fail(__FILE__, __LINE__, _oss.str()); } } while(0)

#define REQUIRE_EQ_MSG(a,b,msg) \
  do { auto _a=(a); auto _b=(b); if (!(_a==_b)) { \
    std::ostringstream _oss; _oss << "REQUIRE_EQ failed: " << #a << " == " << #b \
    << " (left=" << _a << ", right=" << _b << ") | " << (msg); \
    minitest::fail(__FILE__, __LINE__, _oss.str()); } } while(0)

#define REQUIRE_NE(a,b) \
  do { auto _a=(a); auto _b=(b); if ((_a==_b)) { \
    std::ostringstream _oss; _oss << "REQUIRE_NE failed: " << #a << " != " << #b; \
    minitest::fail(__FILE__, __LINE__, _oss.str()); } } while(0)
