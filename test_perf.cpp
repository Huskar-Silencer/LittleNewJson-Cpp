/// @file test_perf.cpp
/// @brief Performance benchmark for the LittleNewJson library.
///
/// Two phases are measured on the same payloads:
///   1. Parse     - time to turn JSON text into a LitenJsonNode tree.
///   2. Serialize - time to turn a parsed tree back into JSON text.
///
/// Each phase reports total wall time, per-operation latency and throughput.

#include <chrono>
#include <cstdio>
#include <iostream>
#include <string>

#include "liten_json.h"

namespace {

using Clock = std::chrono::steady_clock;

/// @brief Generates a moderately complex JSON document.
std::string BuildMediumJson(int items) {
  std::string out = "{\"users\":[";
  for (int i = 0; i < items; ++i) {
    out += "{\"id\":" + std::to_string(i) + ",\"name\":\"user" +
           std::to_string(i) +
           "\",\"active\":" + (i % 2 == 0 ? "true" : "false") +
           ",\"score\":" + std::to_string(50 + (i % 50)) +
           ".5,\"tags\":[\"a\",\"b\",\"c\"],\"meta\":{\"level\":" +
           std::to_string(i % 10) + ",\"ok\":null}}";
    if (i + 1 < items) out += ",";
  }
  out += "]}";
  return out;
}

/// @brief Generates an array of `n` integers.
std::string BuildBigArray(int n) {
  std::string out = "[";
  for (int i = 0; i < n; ++i) {
    out += std::to_string(i);
    if (i + 1 < n) out += ",";
  }
  out += "]";
  return out;
}

/// @brief Generates a long plain string wrapped in quotes.
std::string BuildLongString(int n) {
  std::string body;
  body.reserve(n);
  for (int i = 0; i < n; ++i) {
    char c = 'a' + (i % 26);
    if (c == '"' || c == '\\') c = 'x';
    body += c;
  }
  return "\"" + body + "\"";
}

/// @brief Generates a deeply nested array of depth 100.
std::string BuildDeepJson() {
  std::string deep;
  for (int i = 0; i < 100; ++i) deep += "[";
  deep += "0";
  for (int i = 0; i < 100; ++i) deep += "]";
  return deep;
}

/// @brief Generates an array of 1000 doubles.
std::string BuildFloatArray() {
  std::string fl;
  for (int i = 0; i < 1000; ++i) {
    fl += std::to_string(i) + ".5";
    if (i < 999) fl += ",";
  }
  return "[" + fl + "]";
}

/// @brief A single benchmark scenario: name, JSON text, iteration count.
struct Scenario {
  const char* name;
  std::string json;
  int iterations;
};

/// @brief Times parsing `json` `iterations` times.
/// @return Total elapsed time in ms, or -1 on parse failure.
double TimeParse(const std::string& json, int iterations) {
  auto start = Clock::now();
  for (int i = 0; i < iterations; ++i) {
    auto r = littlenewjson::ParseJsonString(json);
    if (!r.Ok()) {
      std::cout << "  parse failed: " << r.GetMsg() << std::endl;
      return -1.0;
    }
  }
  return std::chrono::duration<double, std::milli>(Clock::now() - start)
      .count();
}

/// @brief Times serializing a pre-parsed node `iterations` times.
/// @return Total elapsed time in ms.
double TimeSerialize(const littlenewjson::LitenJsonNode& node,
                     int iterations) {
  auto start = Clock::now();
  for (int i = 0; i < iterations; ++i) {
    (void)node.Stringify();
  }
  return std::chrono::duration<double, std::milli>(Clock::now() - start)
      .count();
}

/// @brief Prints one row of parse-phase results.
void ReportParse(const char* name, const std::string& json, int iterations) {
  const double ms = TimeParse(json, iterations);
  if (ms < 0) return;
  const double per_op_us = ms * 1000.0 / iterations;
  const double throughput =
      json.size() * iterations / (ms / 1000.0) / (1024.0 * 1024.0);
  std::printf("  %-22s %-9zu B %7d ops  %8.2f ms  %6.2f us/op  %7.2f MB/s\n",
              name, json.size(), iterations, ms, per_op_us, throughput);
}

/// @brief Prints one row of serialize-phase results.
void ReportSerialize(const char* name, const std::string& json,
                     int iterations) {
  auto r = littlenewjson::ParseJsonString(json);
  if (!r.Ok()) {
    std::cout << "  parse failed: " << r.GetMsg() << std::endl;
    return;
  }
  const double ms = TimeSerialize(r.GetNode(), iterations);
  const double per_op_us = ms * 1000.0 / iterations;
  const double throughput =
      json.size() * iterations / (ms / 1000.0) / (1024.0 * 1024.0);
  std::printf("  %-22s %-9zu B %7d ops  %8.2f ms  %6.2f us/op  %7.2f MB/s\n",
              name, json.size(), iterations, ms, per_op_us, throughput);
}

}  // namespace

/// @brief Entry point: runs the parse and serialize benchmarks.
int main() {
  std::cout << "== Performance benchmark ==" << std::endl;
#ifdef NDEBUG
  std::cout << "(built with Release / -O2)" << std::endl;
#else
  std::cout << "(built with Debug / -O0; figures are indicative only)"
            << std::endl;
#endif
  std::cout << std::endl;

  // Prepare the shared scenarios.
  const std::string small = "{\"a\":1,\"b\":\"x\",\"c\":true}";
  const std::string medium = BuildMediumJson(100);
  const std::string large = BuildMediumJson(1000);
  const std::string big_array = BuildBigArray(10000);
  const std::string long_string = BuildLongString(64 * 1024);
  const std::string deep = BuildDeepJson();
  const std::string int_array = BuildBigArray(1000);
  const std::string float_array = BuildFloatArray();

  // Warm up.
  littlenewjson::ParseJsonString(BuildMediumJson(10));

  std::cout << "--- Parse phase ---" << std::endl;
  ReportParse("small object", small, 200000);
  ReportParse("medium (100 users)", medium, 50000);
  ReportParse("large (1000 users)", large, 2000);
  ReportParse("big array (10000 ints)", big_array, 2000);
  ReportParse("long string (64 KB)", long_string, 1000);
  ReportParse("deep nesting (100)", deep, 20000);
  ReportParse("int array (1000)", int_array, 20000);
  ReportParse("float array (1000)", float_array, 20000);
  std::cout << std::endl;

  std::cout << "--- Serialize phase ---" << std::endl;
  ReportSerialize("small object", small, 200000);
  ReportSerialize("medium (100 users)", medium, 50000);
  ReportSerialize("large (1000 users)", large, 2000);
  ReportSerialize("big array (10000 ints)", big_array, 2000);
  ReportSerialize("long string (64 KB)", long_string, 1000);
  ReportSerialize("deep nesting (100)", deep, 20000);
  ReportSerialize("int array (1000)", int_array, 20000);
  ReportSerialize("float array (1000)", float_array, 20000);
  std::cout << std::endl;

  std::cout << "== Benchmark finished ==" << std::endl;
  return 0;
}
