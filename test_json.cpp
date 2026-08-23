#include <iostream>
#include <string>
#include <vector>

#include "liten_json.h"

namespace {

int g_pass = 0;
int g_fail = 0;

#define CHECK(cond, msg)                                                      \
  do {                                                                        \
    if (cond) {                                                               \
      ++g_pass;                                                               \
    } else {                                                                  \
      ++g_fail;                                                               \
      std::cout << "[FAIL] " << msg << "  (" << __LINE__ << ")" << std::endl; \
    }                                                                         \
  } while (0)

/// Helper: parse an input that must succeed and return its root node.
littlenewjson::LitenJsonNode ParseOk(const std::string& input) {
  auto r = littlenewjson::ParseJsonString(input);
  if (!r.Ok()) {
    ++g_fail;
    std::cout << "[FAIL] expected to parse: \"" << input << "\"  => "
              << r.GetMsg() << std::endl;
    return littlenewjson::LitenJsonNode();
  }
  return r.GetNode();
}

/// Helper: parse an input that must fail.
void ParseFail(const std::string& input) {
  auto r = littlenewjson::ParseJsonString(input);
  if (!r.Ok()) {
    ++g_pass;
  } else {
    ++g_fail;
    std::cout << "[FAIL] expected to reject: \"" << input << "\" but succeeded"
              << std::endl;
  }
}

// ---------- 1. Basic value tests ----------
void TestBasics() {
  std::cout << "== Basic values ==" << std::endl;
  {
    auto n = ParseOk("{}");
    CHECK(n.GetNodeType() == littlenewjson::NodeTypeEnum::Object, "{} type");
  }
  {
    auto n = ParseOk("[]");
    CHECK(n.GetNodeType() == littlenewjson::NodeTypeEnum::Array, "[] type");
  }
  {
    auto n = ParseOk("true");
    CHECK(n.GetNodeType() == littlenewjson::NodeTypeEnum::Bool, "true type");
    CHECK(n.GetAsBool() == true, "true value");
  }
  {
    auto n = ParseOk("false");
    CHECK(n.GetAsBool() == false, "false value");
  }
  {
    auto n = ParseOk("null");
    CHECK(n.GetNodeType() == littlenewjson::NodeTypeEnum::Null, "null type");
  }
  {
    auto n = ParseOk("123");
    CHECK(n.GetNodeType() == littlenewjson::NodeTypeEnum::Int, "123 type");
    CHECK(n.GetAsInt() == 123, "123 value");
  }
  {
    auto n = ParseOk("-42");
    CHECK(n.GetAsInt() == -42, "-42 value");
  }
  {
    auto n = ParseOk("0");
    CHECK(n.GetAsInt() == 0, "0 value");
  }
  {
    auto n = ParseOk("1.5");
    CHECK(n.GetNodeType() == littlenewjson::NodeTypeEnum::Double, "1.5 type");
    CHECK(n.GetAsDouble() == 1.5, "1.5 value");
  }
  {
    auto n = ParseOk("-0.25");
    CHECK(n.GetAsDouble() == -0.25, "-0.25 value");
  }
  {
    auto n = ParseOk("\"hello\"");
    CHECK(n.GetNodeType() == littlenewjson::NodeTypeEnum::String,
          "string type");
    CHECK(n.GetAsString() == "hello", "hello value");
  }
  {
    auto n = ParseOk("\"\"");
    CHECK(n.GetAsString().empty(), "empty string");
  }
  std::cout << std::endl;
}

// ---------- 2. Business scenarios ----------
void TestBusinessScenarios() {
  std::cout << "== Business scenarios ==" << std::endl;

  // 1. User profile
  {
    auto n = ParseOk(
        "{\"id\": 1001, \"name\": \"\\u5f20\\u4e09\", \"active\": true, "
        "\"score\": 88.5, \"tags\": [\"vip\", \"gold\"], "
        "\"address\": {\"city\": \"\\u5317\\u4eac\", \"zip\": \"100000\"}, "
        "\"notes\": null}");
    const auto& obj = n.GetAsObject();
    CHECK(obj.at("id").GetAsInt() == 1001, "user id");
    CHECK(obj.at("name").GetAsString() == "\xe5\xbc\xa0\xe4\xb8\x89",
          "user name");
    CHECK(obj.at("active").GetAsBool() == true, "user active");
    CHECK(obj.at("score").GetAsDouble() == 88.5, "user score");
    const auto& tags = obj.at("tags").GetAsArray();
    CHECK(tags.size() == 2, "tag count");
    CHECK(tags[0].GetAsString() == "vip", "tag[0]");
    CHECK(tags[1].GetAsString() == "gold", "tag[1]");
    const auto& addr = obj.at("address").GetAsObject();
    CHECK(addr.at("city").GetAsString() == "\xe5\x8c\x97\xe4\xba\xac", "city");
    CHECK(addr.at("zip").GetAsString() == "100000", "zip");
    CHECK(obj.at("notes").GetNodeType() == littlenewjson::NodeTypeEnum::Null,
          "notes is null");
  }

  // 2. API response
  {
    auto n = ParseOk(
        "{\"code\":0,\"message\":\"success\",\"data\":{\"list\":"
        "[{\"id\":1,\"name\":\"a\"},{\"id\":2,\"name\":\"b\"}],"
        "\"total\":2,\"page\":1,\"page_size\":10}}");
    const auto& obj = n.GetAsObject();
    CHECK(obj.at("code").GetAsInt() == 0, "API code");
    CHECK(obj.at("message").GetAsString() == "success", "API message");
    const auto& data = obj.at("data").GetAsObject();
    CHECK(data.at("total").GetAsInt() == 2, "API total");
    const auto& list = data.at("list").GetAsArray();
    CHECK(list.size() == 2, "API list length");
    CHECK(list[1].GetAsObject().at("name").GetAsString() == "b",
          "list[1].name");
  }

  // 3. Config / settings file (with indentation)
  {
    auto n = ParseOk(
        "{\n  \"debug\": false,\n  \"log_level\": \"info\",\n  "
        "\"timeout\": 30,\n  \"servers\": [\n    \"s1\",\n    \"s2\"\n  ]\n}");
    const auto& obj = n.GetAsObject();
    CHECK(obj.at("debug").GetAsBool() == false, "config debug");
    CHECK(obj.at("log_level").GetAsString() == "info", "config log_level");
    CHECK(obj.at("timeout").GetAsInt() == 30, "config timeout");
    CHECK(obj.at("servers").GetAsArray().size() == 2, "config servers");
  }

  // 4. Nested business data (categories - items)
  {
    auto n = ParseOk(
        "{\"categories\":[{\"name\":\"\\u624b\\u673a\",\"items\":["
        "{\"sku\":\"A001\",\"price\":1999.0,\"stock\":50},"
        "{\"sku\":\"A002\",\"price\":2999.0,\"stock\":10}]},"
        "{\"name\":\"\\u7535\\u8111\",\"items\":[{\"sku\":\"B001\","
        "\"price\":6999.0,\"stock\":5}]}]}");
    const auto& cats = n.GetAsObject().at("categories").GetAsArray();
    CHECK(cats.size() == 2, "category count");
    const auto& items = cats[0].GetAsObject().at("items").GetAsArray();
    CHECK(items[1].GetAsObject().at("sku").GetAsString() == "A002", "sku A002");
    CHECK(items[1].GetAsObject().at("price").GetAsDouble() == 2999.0, "price");
  }

  // 5. Business text with Unicode and escapes
  {
    auto n = ParseOk(
        "\"\\u4e2d\\u6587 \\uD83D\\uDE00 line\\n tab\\t quote\\\"\"");
    const auto& s = n.GetAsString();
    CHECK(s == "\xe4\xb8\xad\xe6\x96\x87 \xF0\x9F\x98\x80 line\n tab\t quote\"",
          "business unicode string");
  }

  std::cout << std::endl;
}

// ---------- 3. Edge cases ----------
void TestEdgeCases() {
  std::cout << "== Edge cases ==" << std::endl;

  // Numeric boundaries
  {
    auto n = ParseOk("9223372036854775807");  // INT64_MAX
    CHECK(n.GetAsInt() == INT64_MAX, "INT64_MAX");
  }
  {
    auto n = ParseOk("-9223372036854775808");  // INT64_MIN
    CHECK(n.GetAsInt() == INT64_MIN, "INT64_MIN");
  }
  ParseFail("9223372036854775808");  // overflow
  ParseFail("-9223372036854775809");
  {
    auto n = ParseOk("1e308");
    CHECK(n.GetAsDouble() == 1e308, "1e308");
  }
  ParseFail("1e999");  // overflow to inf
  ParseFail("-1e999");
  ParseFail("1E+999");
  ParseFail("-1E-999");
  ParseFail("100000000000000000000");
  ParseFail("9223372036854775808");
  ParseFail("-9223372036854775809");
  ParseOk("0E0");
  ParseOk("-0E-0");
  ParseOk("1e-0");
  ParseOk("1E+0");
  ParseOk("0.0000000000000000001");
  ParseOk("1.7976931348623157e308");
  ParseOk("4.9406564584124654e-324");
  ParseOk("5e-324");
  ParseOk("2.2250738585072014e-308");

  // Number format edge cases
  ParseFail("01");  // leading zero
  ParseFail("00");
  ParseFail("1.");  // trailing dot
  ParseFail("-0.");
  ParseFail(".5");  // leading dot
  ParseFail("+1");  // leading +
  ParseFail("1e");  // incomplete exponent
  ParseFail("1e+");
  ParseFail("1e-");
  ParseFail("--1");
  ParseFail("-");
  ParseFail("1.2.3");
  ParseFail("1+2");
  ParseFail("1-2");
  ParseOk("0.0");
  ParseOk("0e0");
  ParseOk("0.5e3");

  // String boundaries
  {
    auto n = ParseOk("\"a\\tb\\nc\\\"d\\\\e\\/f\\bg\\fh\"");
    CHECK(n.GetAsString() == "a\tb\nc\"d\\e/f\bg\fh", "all escapes");
  }
  {
    auto n = ParseOk("\"\\u0000\"");
    CHECK(n.GetAsString().size() == 1 && n.GetAsString()[0] == '\0', "\\u0000");
  }
  {
    auto n = ParseOk("\"\\u007F\"");
    CHECK(static_cast<unsigned char>(n.GetAsString()[0]) == 0x7F, "\\u007F");
  }
  ParseFail("\"abc");      // unterminated
  ParseFail("\"\\");       // trailing backslash
  ParseFail("\"\\x\"");    // invalid escape
  ParseFail("\"\\u12\"");  // incomplete unicode
  ParseFail("\"a\tb\"");   // raw control char
  ParseFail("\"a\nb\"");

  // Surrogate pairs
  ParseOk("\"\\uD83D\\uDE00\"");
  ParseFail("\"\\uD800\"");
  ParseFail("\"\\uDC00\"");
  ParseFail("\"\\uD800\\uD800\"");
  ParseFail("\"\\uD800\\u0041\"");

  // Object / array boundaries
  ParseOk("{}");
  ParseOk("[]");
  ParseOk("{ }");
  ParseOk("[ ]");
  ParseOk("{\"a\":1}");
  ParseOk("[1]");
  ParseFail("{");
  ParseFail("[");
  ParseFail("{\"a\":1,}");  // trailing comma
  ParseFail("[1,]");
  ParseFail("{,\"a\":1}");
  ParseFail("[,1]");
  ParseFail("{\"a\":1,\"a\":2,}");

  // Duplicate keys: last one wins
  {
    auto n = ParseOk("{\"a\":1,\"a\":2}");
    CHECK(n.GetAsObject().at("a").GetAsInt() == 2, "duplicate key last wins");
  }

  // Whitespace handling
  ParseOk("  { \"a\" : 1 }  ");
  ParseOk("\t\r\n{\"a\":\r\n1}");
  ParseFail("{} {}");  // trailing residue
  ParseFail("{}x");
  ParseFail("[] []");

  // Keyword case sensitivity
  ParseOk("true");
  ParseOk("false");
  ParseOk("null");
  ParseFail("True");
  ParseFail("FALSE");
  ParseFail("Null");
  ParseFail("tru");
  ParseFail("nul");

  // Depth boundary (kMaxParseDepth = 1024, including the scalar value layer)
  {
    std::string deep;
    for (int i = 0; i < 1023; ++i) deep += "[";
    deep += "0";
    for (int i = 0; i < 1023; ++i) deep += "]";
    ParseOk(deep);  // 1023 arrays + scalar = 1024 depth, OK
  }
  {
    std::string too_deep;
    for (int i = 0; i < 1024; ++i) too_deep += "[";
    too_deep += "0";
    for (int i = 0; i < 1024; ++i) too_deep += "]";
    ParseFail(too_deep);  // 1024 arrays + scalar = 1025 depth, fail
  }

  // Empty input
  ParseFail("");
  ParseFail("   ");

  // Odd number forms
  ParseFail("- 123");  // minus followed by space
  ParseFail("1 2 3");
  ParseFail("123 456");
  ParseFail("123\n456");
  ParseFail("123,456");
  ParseFail("1.5.5.5");
  ParseFail("- 1");
  ParseFail("1e5e5");
  ParseFail("0x10");
  ParseFail("0b10");
  ParseFail("0o7");
  ParseFail("1_000");
  ParseFail("12,000");
  ParseFail("1E5E5");
  ParseFail("1e999x");
  ParseFail("9223372036854775807a");
  ParseFail("-9223372036854775808x");

  // Interleaved brackets / malformed structures
  ParseFail("{]}");
  ParseFail("[}]");
  ParseFail("{[}]");
  ParseFail("[{]}");
  ParseFail("[[}]");
  ParseFail("[{{]}]");
  ParseFail("{[]}");
  ParseFail("1]");
  ParseFail("true]");
  ParseFail("[true");
  ParseFail("{\"a\":\"b\"\"c\"}");
  ParseFail("{\"a\" \"b\":1}");
  ParseFail("{\"a\":1 \"b\":2}");
  ParseFail("{\"a\":1,,,\"b\":2}");
  ParseFail("[1,,2]");
  ParseFail("{\"a\"::1}");
  ParseFail("{\"a\":\"b\"::}");
  ParseFail("[1,2,,]");
  ParseFail("[\"a\",\"b\",,,\"c\"]");

  // Comments / suffixes / single quotes
  ParseFail("{/*comment*/}");
  ParseFail("//comment\n{}");
  ParseFail("{} // trailing");
  ParseFail("{}#hash");
  ParseFail("{};");
  ParseFail("{'a':1}");
  ParseFail("'string'");
  ParseFail("[1,'a',2]");

  // Empty key / empty value structures
  ParseOk("{\"\":\"\"}");
  ParseOk("{\"\":{}}");
  ParseOk("{\"\":[]}");
  ParseOk("{\"\":null}");
  ParseOk("{\"\":1}");

  // Complex valid nested structures
  ParseOk("{\"a\":[{\"b\":[{\"c\":[]}]}],\"d\":{}}");
  ParseOk("[[],{},[{}],{\"x\":[]}]");
  ParseOk("[{\"a\":[{\"b\":[{\"c\":null}]}]}]");

  std::cout << std::endl;
}

// ---------- 4. Type mismatch access ----------
void TestTypeMismatch() {
  std::cout << "== Type mismatch access ==" << std::endl;
  auto n = ParseOk("{\"a\":[1,2],\"b\":\"str\",\"c\":3.14}");
  bool threw = false;
  try {
    n.GetAsObject().at("a").GetAsObject();
  } catch (const std::exception&) {
    threw = true;
  }
  CHECK(threw, "GetAsObject on array must throw");

  threw = false;
  try {
    n.GetAsObject().at("b").GetAsInt();
  } catch (const std::exception&) {
    threw = true;
  }
  CHECK(threw, "GetAsInt on string must throw");

  threw = false;
  try {
    n.GetAsObject().at("c").GetAsBool();
  } catch (const std::exception&) {
    threw = true;
  }
  CHECK(threw, "GetAsBool on double must throw");
  std::cout << std::endl;
}

// ---------- 5. Stringify round-trip ----------
void TestStringify() {
  std::cout << "== Stringify round-trip ==" << std::endl;

  const std::vector<std::string> inputs = {
      "{}",
      "[]",
      "123",
      "-42",
      "1.5",
      "true",
      "false",
      "null",
      "\"hello\"",
      "\"a\\nb\\t\\\"\\\\\"",
      "{\"a\":1,\"b\":[true,false,null,1.5]}",
      "[1,[2,[3,[4]]]]",
      "{\"k\":{\"k2\":{\"k3\":[]}}}",
      "\"\\u4e2d\\u6587\"",
  };
  for (const auto& input : inputs) {
    auto r1 = littlenewjson::ParseJsonString(input);
    if (!r1.Ok()) {
      ++g_fail;
      std::cout << "[FAIL] round-trip input failed to parse: " << input
                << " => " << r1.GetMsg() << std::endl;
      continue;
    }
    std::string s1 = r1.GetNode().Stringify();
    auto r2 = littlenewjson::ParseJsonString(s1);
    if (!r2.Ok()) {
      ++g_fail;
      std::cout << "[FAIL] round-trip output cannot be re-parsed: " << s1
                << std::endl;
      continue;
    }
    std::string s2 = r2.GetNode().Stringify();
    if (s1 == s2) {
      ++g_pass;
    } else {
      ++g_fail;
      std::cout << "[FAIL] round-trip not stable: " << s1 << " -> " << s2
                << std::endl;
    }
  }
  std::cout << std::endl;
}

// ---------- 6. Odd-but-valid value serialization ----------
void TestWeirdStringify() {
  std::cout << "== Odd-but-valid serialization ==" << std::endl;

  // The serialized output must parse again and be stable on a second pass
  const std::vector<std::string> inputs = {
      "[{}]",
      "{\"\":1}",
      "{\"\\n\":1}",
      "{\"a\":\"\"}",
      "[true,false,null,0,-0]",
      "0.0",
      "1e10",
      "1e-10",
      "0.0000001",
      "123456789.123456789",
      "\"a\\n\\t\\\"\\\\\\/\"",
      "\"\\u0000\"",
      "\"\\u00ff\"",
      "\"\\ud83d\\ude00\"",
      "[0,1,2,3,4,5,6,7,8,9]",
      "{\"a\":{\"b\":{\"c\":{\"d\":1}}}}",
      "[[[[0]]]]",
      "9223372036854775807",
      "-9223372036854775808",
      "{\"\\u4e2d\\u6587key\":\"\\u4e2d\\u6587value\"}",
      "{\"a\\nb\":\"c\\td\"}",
      "5e-324",
      "1.7976931348623157e308",
  };
  for (const auto& input : inputs) {
    auto r1 = littlenewjson::ParseJsonString(input);
    if (!r1.Ok()) {
      ++g_fail;
      std::cout << "[FAIL] serialization input failed to parse: " << input
                << " => " << r1.GetMsg() << std::endl;
      continue;
    }
    std::string s1 = r1.GetNode().Stringify();
    auto r2 = littlenewjson::ParseJsonString(s1);
    if (!r2.Ok()) {
      ++g_fail;
      std::cout << "[FAIL] serialization output cannot be re-parsed: " << s1
                << std::endl;
      continue;
    }
    std::string s2 = r2.GetNode().Stringify();
    if (s1 == s2) {
      ++g_pass;
    } else {
      ++g_fail;
      std::cout << "[FAIL] serialization round-trip not stable: " << s1
                << " -> " << s2 << std::endl;
    }
  }

  // Special case: -0.0 serializes to -0 (numerically equal, accepted)
  {
    auto r = littlenewjson::ParseJsonString("-0.0");
    if (r.Ok()) {
      std::string out = r.GetNode().Stringify();
      if (out == "-0" || out == "0") {
        ++g_pass;
      } else {
        ++g_fail;
        std::cout << "[FAIL] -0.0 serialization unexpected: " << out
                  << std::endl;
      }
    } else {
      ++g_fail;
      std::cout << "[FAIL] -0.0 failed to parse: " << r.GetMsg() << std::endl;
    }
  }
  std::cout << std::endl;
}

}  // namespace

int main() {
  TestBasics();
  TestBusinessScenarios();
  TestEdgeCases();
  TestTypeMismatch();
  TestStringify();
  TestWeirdStringify();

  std::cout << "=====================================" << std::endl;
  std::cout << "passed: " << g_pass << "  failed: " << g_fail << std::endl;
  std::cout << "=====================================" << std::endl;
  return g_fail == 0 ? 0 : 1;
}
