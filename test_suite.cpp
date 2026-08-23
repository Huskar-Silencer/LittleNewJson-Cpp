/// @file test_suite.cpp
/// @brief JSONTestSuite runner for the LittleNewJson library.
///
/// Two test modes are supported (selected by the first CLI argument):
///   parsing   - iterate JSONTestSuite/test_parsing/ and assert outcome based
///               on the file-name prefix:
///                 y_* must parse, n_* must fail, i_* reported only.
///   transform - iterate JSONTestSuite/test_transform/ and verify that every
///               document can be parsed and survives a serialize -> re-parse
///               round-trip with a stable serialization.
///
/// Usage: <exe> parsing [dir]  |  <exe> transform [dir]
/// If no directory is given, the default is the relative path "JSONTestSuite"
/// resolved against the current working directory.

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "liten_json.h"

namespace fs = std::filesystem;

namespace {

/// Default location of the JSONTestSuite checkout, relative to the current
/// working directory. Override with the second CLI argument.
constexpr const char* kDefaultSuiteDir = "JSONTestSuite";

/// @brief Reads an entire file into a string (binary mode).
std::string ReadFile(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  std::ostringstream oss;
  oss << in.rdbuf();
  return oss.str();
}

/// @brief Collects every .json file under `dir`, sorted for reproducibility.
std::vector<fs::path> CollectJsonFiles(const fs::path& dir) {
  std::vector<fs::path> files;
  for (const auto& entry : fs::directory_iterator(dir)) {
    if (entry.path().extension() == ".json") files.push_back(entry.path());
  }
  std::sort(files.begin(), files.end());
  return files;
}

/// @brief Runs the test_parsing mode.
/// @return Number of failures.
int RunParsingMode(const fs::path& dir) {
  int y_total = 0, y_fail = 0;
  int n_total = 0, n_fail = 0;
  int i_total = 0;

  for (const auto& file : CollectJsonFiles(dir)) {
    const std::string name = file.filename().string();
    const std::string content = ReadFile(file);
    auto result = littlenewjson::ParseJsonString(content);
    const bool ok = result.Ok();

    if (name.rfind("y_", 0) == 0) {
      ++y_total;
      if (!ok) {
        ++y_fail;
        std::cout << "[y_ FAIL] " << name << "  => " << result.GetMsg()
                  << std::endl;
      }
    } else if (name.rfind("n_", 0) == 0) {
      ++n_total;
      if (ok) {
        ++n_fail;
        std::cout << "[n_ FAIL] " << name << "  => accepted but should reject"
                  << std::endl;
      }
    } else if (name.rfind("i_", 0) == 0) {
      ++i_total;
      std::cout << "[i_ note] " << name
                << (ok ? "  => accepted" : "  => rejected: " + result.GetMsg())
                << std::endl;
    }
  }

  const int failed = y_fail + n_fail;
  std::cout << "\n=== test_parsing ===" << std::endl;
  std::cout << "  y_ (should accept): " << (y_total - y_fail) << " / "
            << y_total << "  failed " << y_fail << std::endl;
  std::cout << "  n_ (should reject): " << (n_total - n_fail) << " / "
            << n_total << "  failed " << n_fail << std::endl;
  std::cout << "  i_ (implementation-defined): " << i_total << std::endl;
  std::cout << "  failed total: " << failed << std::endl;
  return failed;
}

/// @brief Runs the test_transform mode.
///
/// Each document is parsed, serialized, re-parsed and re-serialized. The test
/// passes when the second serialization equals the first (round-trip stable).
/// @return Number of failures.
int RunTransformMode(const fs::path& dir) {
  int total = 0, parse_fail = 0, roundtrip_fail = 0;
  int number_total = 0, number_ok = 0;

  for (const auto& file : CollectJsonFiles(dir)) {
    const std::string name = file.filename().string();
    ++total;

    const std::string content = ReadFile(file);
    auto result = littlenewjson::ParseJsonString(content);
    if (!result.Ok()) {
      ++parse_fail;
      std::cout << "[PARSE FAIL] " << name << "  => " << result.GetMsg()
                << std::endl;
      continue;
    }

    // First serialization.
    const std::string out1 = result.GetNode().Stringify();
    if (out1.empty()) {
      ++roundtrip_fail;
      std::cout << "[SER EMPTY] " << name << std::endl;
      continue;
    }

    // Re-parse the serialization and serialize again.
    auto result2 = littlenewjson::ParseJsonString(out1);
    if (!result2.Ok()) {
      ++roundtrip_fail;
      std::cout << "[REPARSE FAIL] " << name << "  => " << result2.GetMsg()
                << std::endl;
      continue;
    }
    const std::string out2 = result2.GetNode().Stringify();
    if (out1 != out2) {
      ++roundtrip_fail;
      std::cout << "[ROUNDTRIP FAIL] " << name << std::endl;
      std::cout << "    1st: " << out1 << std::endl;
      std::cout << "    2nd: " << out2 << std::endl;
      continue;
    }

    if (name.rfind("number_", 0) == 0) {
      ++number_total;
      ++number_ok;
    }
  }

  const int failed = parse_fail + roundtrip_fail;
  std::cout << "\n=== test_transform ===" << std::endl;
  std::cout << "  total files           : " << total << std::endl;
  std::cout << "  parse failed          : " << parse_fail << std::endl;
  std::cout << "  round-trip failed     : " << roundtrip_fail << std::endl;
  std::cout << "  number_* parsed+stable: " << number_ok << " / "
            << number_total << std::endl;
  std::cout << "  failed total          : " << failed << std::endl;
  return failed;
}

}  // namespace

/// @brief Entry point: dispatches to the requested test mode.
int main(int argc, char* argv[]) {
  const std::string mode = argc > 1 ? argv[1] : "parsing";
  fs::path dir;
  if (argc > 2) {
    dir = argv[2];
  } else if (mode == "transform") {
    dir = fs::path(kDefaultSuiteDir) / "test_transform";
  } else {
    dir = fs::path(kDefaultSuiteDir) / "test_parsing";
  }

  if (!fs::exists(dir)) {
    std::cerr << "Test directory not found: " << dir << std::endl;
    return 2;
  }

  int failed = 0;
  if (mode == "transform") {
    failed = RunTransformMode(dir);
  } else {
    failed = RunParsingMode(dir);
  }

  std::cout << "=========================================" << std::endl;
  std::cout << (mode == "transform" ? "test_transform" : "test_parsing")
            << " done, failed " << failed << std::endl;
  std::cout << "=========================================" << std::endl;
  return failed == 0 ? 0 : 1;
}
