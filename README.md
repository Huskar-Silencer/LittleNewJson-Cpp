# LittleNewJson-Cpp

A lightweight, dependency-free JSON parser and serializer for C++17, built around `std::variant`. No third-party
libraries required.

## Features

- **Zero dependencies** — only the C++ standard library.
- **Small public API** — a header (`liten_json.h`) plus a single implementation unit (`liten_json.cpp`).
- **Type-safe storage** — nodes are held in `std::variant<Object, Array, String, Bool, Int, Double, Null>`.
- **Strict number handling** — rejects leading zeros, trailing dots, malformed exponents, overflow and underflow.
- **Full string support** — single-character escapes (`\n`, `\t`, `\"`, `\\`, `\/`, `\b`, `\f`, `\r`), `\uXXXX` escapes,
  and UTF-16 surrogate pairs combined into UTF-8.
- **UTF-8 validation** — raw multi-byte sequences inside strings are validated (rejects overlong encodings, truncated
  sequences, lone surrogates and out-of-range codepoints).
- **Robust error handling** — every failure is reported via a result object with a message and byte position; malformed
  input never crashes the process.
- **Depth protection** — nesting is limited to 1024 levels.
- **Duplicate keys** — later keys override earlier ones (`insert_or_assign`).
- **Fast serialization** — a size-estimation pre-pass pre-allocates the output string, avoiding reallocation during the
  recursive walk.
- **Conformance** — passes the full [JSONTestSuite](https://github.com/nst/JSONTestSuite) `test_parsing` set (95/95
  `y_`, 188/188 `n_`, measured against the upstream suite).

## Project layout

| File             | Description                                                                       |
|------------------|-----------------------------------------------------------------------------------|
| `liten_json.h`   | Public API: `LitenJsonNode`, `LitenParseResult`, `ParseJsonString`.               |
| `liten_json.cpp` | Parser / serializer implementation.                                               |
| `main.cpp`       | Minimal usage example.                                                            |
| `test_json.cpp`  | Functional tests (basics, business scenarios, edge cases, stringify round-trips). |
| `test_perf.cpp`  | Performance benchmark (parse throughput / latency).                               |
| `test_suite.cpp` | JSONTestSuite runner (`parsing` and `transform` modes).                           |

> `JSONTestSuite/` is not bundled. To run the conformance suite, clone
> [JSONTestSuite](https://github.com/nst/JSONTestSuite) into the project root
> so that `JSONTestSuite/test_parsing/` and `JSONTestSuite/test_transform/`
> exist.

## Building

### CMake

```sh
cmake -B build
cmake --build build
```

Targets:

- `LittleNewJson` — the usage example (`main.cpp`).
- `LittleNewJson_Suite` — the JSONTestSuite runner (`test_suite.cpp`).

> Note: the bundled `CMakeLists.txt` sets `cmake_minimum_required(VERSION 3.16)`. If your toolchain is older, adjust the
> version accordingly.

### Direct compilation (no CMake)

```sh
g++ -std=c++17 -O2 liten_json.cpp main.cpp -o app          # usage example
g++ -std=c++17 -O2 test_suite.cpp liten_json.cpp -o suite  # JSONTestSuite runner
```

## Usage

+ If you need to use it, all you need to do is to include liten_json.h and liten_json.cpp in your project.

### 1. Parse a document and read values

```cpp
#include <iostream>
#include "liten_json.h"

int main() {
  const std::string text =
      R"({"name":"Alice","age":30,"tags":["a","b"],"ok":true,"score":9.5})";

  auto result = littlenewjson::ParseJsonString(text);
  if (!result.Ok()) {
    std::cerr << "Parse failed: " << result.GetMsg() << std::endl;
    return 1;
  }

  const auto& node = result.GetNode();            // LitenJsonNode
  const auto& obj  = node.GetAsObject();          // const JsonObjectType& (std::map)

  std::cout << obj.at("name").GetAsString() << "\n";   // Alice
  std::cout << obj.at("age").GetAsInt() << "\n";       // 30
  std::cout << obj.at("score").GetAsDouble() << "\n";  // 9.5
  std::cout << obj.at("ok").GetAsBool() << "\n";       // 1 (true)
  std::cout << obj.at("tags").GetAsArray().size() << "\n";  // 2

  // Serialize the whole node back to JSON text.
  std::cout << node.Stringify() << std::endl;
  // {"age":30,"name":"Alice","ok":true,"score":9.5,"tags":["a","b"]}
  return 0;
}
```

> Note: object keys are stored in a `std::map`, so `Stringify()` outputs keys in lexicographic order, not the original
> input order.

### 2. Inspect the type before accessing

`GetNodeType()` lets you branch safely before calling a `GetAsXxx()` accessor. Calling the wrong accessor throws
`std::runtime_error`.

```cpp
#include <iostream>
#include "liten_json.h"

void dump(const littlenewjson::LitenJsonNode& n) {
  using littlenewjson::NodeTypeEnum;
  switch (n.GetNodeType()) {
    case NodeTypeEnum::Object:
      std::cout << "object with " << n.GetAsObject().size() << " keys\n";
      break;
    case NodeTypeEnum::Array:
      std::cout << "array with " << n.GetAsArray().size() << " items\n";
      break;
    case NodeTypeEnum::String:
      std::cout << "string: " << n.GetAsString() << "\n";
      break;
    case NodeTypeEnum::Bool:
      std::cout << "bool: " << (n.GetAsBool() ? "true" : "false") << "\n";
      break;
    case NodeTypeEnum::Int:
      std::cout << "int: " << n.GetAsInt() << "\n";
      break;
    case NodeTypeEnum::Double:
      std::cout << "double: " << n.GetAsDouble() << "\n";
      break;
    case NodeTypeEnum::Null:
      std::cout << "null\n";
      break;
  }
}

int main() {
  auto r = littlenewjson::ParseJsonString(R"({"id":7})");
  const auto& obj = r.GetNode().GetAsObject();
  dump(obj.at("id"));   // int: 7
  return 0;
}
```

### 3. Iterate over containers

Since `GetAsObject()` and `GetAsArray()` return references to `std::map` / `std::vector`, you can iterate directly.

```cpp
#include <iostream>
#include "liten_json.h"

int main() {
  auto r = littlenewjson::ParseJsonString(R"({"a":1,"b":[10,20,30]})");
  const auto& obj = r.GetNode().GetAsObject();

  for (const auto& [key, value] : obj) {
    std::cout << key << " -> ";
    if (value.GetNodeType() == littlenewjson::NodeTypeEnum::Array) {
      for (const auto& item : value.GetAsArray())
        std::cout << item.GetAsInt() << " ";
    } else {
      std::cout << value.GetAsInt();
    }
    std::cout << "\n";
  }
  return 0;
}
```

### 4. Build a node programmatically and serialize

`LitenJsonNode` can be constructed from any of the supported types, nested freely, and then serialized with
`Stringify()`.

```cpp
#include <iostream>
#include "liten_json.h"

int main() {
  using littlenewjson::LitenJsonNode;

  LitenJsonNode root;                     // default: null

  // Build {"user":{"id":1,"active":true},"tags":["x","y"]}
  littlenewjson::JsonObjectType user;
  user["id"]     = LitenJsonNode((int64_t)1);
  user["active"] = LitenJsonNode(true);

  littlenewjson::JsonObjectType root_obj;
  root_obj["user"] = LitenJsonNode(std::move(user));

  littlenewjson::JsonArrayType tags;
  tags.emplace_back(LitenJsonNode("x"));  // const char* -> String node
  tags.emplace_back(LitenJsonNode("y"));
  root_obj["tags"] = LitenJsonNode(std::move(tags));

  root.SetValue(std::move(root_obj));

  std::cout << root.Stringify() << std::endl;
  // {"tags":["x","y"],"user":{"active":true,"id":1}}
  return 0;
}
```

> **String literals.** `LitenJsonNode("x")` creates a **string** node thanks to the dedicated `const char*` constructor.
> A string literal never converts to `bool` here.

### 5. Parse into an existing node

`LitenJsonNode::ParseJsonString` parses into an existing node and reports success via a `bool` and an out-parameter
error message.

```cpp
#include <iostream>
#include "liten_json.h"

int main() {
  littlenewjson::LitenJsonNode node;
  std::string err;
  if (node.ParseJsonString(R"({"a":1,"b":[true,2.5]})", err)) {
    std::cout << "parsed: " << node.Stringify() << std::endl;
    // parsed: {"a":1,"b":[true,2.5]}
  } else {
    std::cerr << "failed: " << err << std::endl;
  }
  return 0;
}
```

### 6. Serialize with the free function

```cpp
#include <iostream>
#include "liten_json.h"

int main() {
  auto result = littlenewjson::ParseJsonString(R"({"x":[1,2]})");
  if (result.Ok())
    std::cout << littlenewjson::Stringify(result.GetNode()) << std::endl;
  return 0;
}
```

### 7. Handle parse errors

`LitenParseResult::Ok()` is `false` when the input is malformed or contains trailing garbage; `GetMsg()` gives a message
with the offending position.

```cpp
#include <iostream>
#include "liten_json.h"

void check(const std::string& text) {
  auto r = littlenewjson::ParseJsonString(text);
  if (r.Ok())
    std::cout << "OK:   " << text << "\n";
  else
    std::cout << "FAIL: " << text << "  (" << r.GetMsg() << ")\n";
}

int main() {
  check(R"({"a":1})");      // OK
  check("{a:1}");           // FAIL: object key invalid
  check(R"({"a":1})x");     // FAIL: trailing content after root
  check("[1,2,]");          // FAIL: trailing comma
  check(R"("\uD800")");     // FAIL: lone high surrogate
  return 0;
}
```

### 8. Rejected inputs (examples)

These inputs are all rejected (verified by the test suite):

```
""            "   "          "{"            "}"            "["
"]"           "{:1}"         "{,}"          "[,]"
"[1,,2]"      "[1,2,]"       '{"a":1,}'     '{/*c*/}'
"01"          "00"           "1."           ".5"
"+1"          "1e"           "1e+"          "--1"
"1.2.3"       "1e999"        "0x10"         "1_000"
"true]"       "1]"           "tru"          "nul"
"'string'"    "\"\\u12\""    "\"\\x\""      "\"abc"
```

## API reference

### `LitenJsonNode`

Represents one JSON value. The node type can be inspected with `GetNodeType()` and the value retrieved with the matching
`GetAsXxx()` accessor.

| Accessor        | Returns                      | Works when node type is |
|-----------------|------------------------------|-------------------------|
| `GetAsObject()` | `JsonObjectType&` / `const&` | Object                  |
| `GetAsArray()`  | `JsonArrayType&` / `const&`  | Array                   |
| `GetAsString()` | `JsonStringType&` / `const&` | String                  |
| `GetAsBool()`   | `bool&` / `bool` (const)     | Bool                    |
| `GetAsInt()`    | `JsonIntType&` / `const&`    | Int                     |
| `GetAsDouble()` | `JsonDoubleType&` / `const&` | Double                  |

- `NodeTypeEnum GetNodeType() const` — returns one of `Object, Array, String, Bool, Int, Double, Null`.
- `template<typename T1> void SetValue(T1&& value)` — assign a new value; the type is derived from the variant
  automatically.
- `JsonStringType Stringify() const` — serialize the node back to JSON text.
- Every `GetAsXxx()` throws `std::runtime_error` on a type mismatch.

Constructors accept every supported type. A `const char*` literal builds a **string** node (`LitenJsonNode("x")` →
String `"x"`); `nullptr` builds a **null** node.

```cpp
LitenJsonNode();                                    // null
LitenJsonNode(JsonObjectType{});                    // object
LitenJsonNode(JsonArrayType{});                     // array
LitenJsonNode(JsonStringType("x"));                 // string
LitenJsonNode("x");                                 // string (const char*)
LitenJsonNode(true);                                // bool
LitenJsonNode((int64_t)1);                          // int
LitenJsonNode(1.5);                                 // double
LitenJsonNode(nullptr);                             // null
```

Type aliases:

```cpp
using JsonObjectType = std::map<std::string, LitenJsonNode>;
using JsonArrayType  = std::vector<LitenJsonNode>;
using JsonStringType = std::string;
using JsonBoolType   = bool;
using JsonIntType    = int64_t;
using JsonDoubleType = std::double_t;
using JsonNullType   = std::nullptr_t;
```

### `LitenParseResult`

Returned by `ParseJsonString`.

- `bool Ok() const` — `true` on success.
- `const JsonStringType& GetMsg() const` — error message (empty on success).
- `LitenJsonNode& GetNode()` / `const LitenJsonNode& GetNode() const` — the parsed root node.

### `ParseJsonString`

```cpp
LitenParseResult ParseJsonString(const JsonStringType& str);
```

Parses a complete JSON document into a fresh node. The whole input must be consumed; trailing garbage (e.g. `{}x`) is
reported as an error.

### `LitenJsonNode::ParseJsonString` (member)

```cpp
bool LitenJsonNode::ParseJsonString(const JsonStringType& str,
                                    JsonStringType& msg);
```

Parses the document **into an existing node**, overwriting its value. Returns `true` on success; on failure sets `msg`
and returns `false`.

```cpp
littlenewjson::LitenJsonNode node;
std::string err;
if (node.ParseJsonString(R"({"a":1})", err)) {
  std::cout << node.Stringify() << std::endl;  // {"a":1}
} else {
  std::cerr << err << std::endl;
}
```

### `Stringify` (free function)

```cpp
JsonStringType Stringify(const LitenJsonNode& target_node);
```

Same as `LitenJsonNode::Stringify()`; serializes a node back to JSON text. Useful when you only have a
`const LitenJsonNode&` and prefer a free function.

```cpp
const auto& node = result.GetNode();
std::cout << littlenewjson::Stringify(node) << std::endl;
```

## Behavior notes

- **Integers vs. doubles** — a number without `.`, `e` or `E` is stored as `int64_t`; otherwise as `double`.
  Out-of-range integers, and double overflow/underflow, are rejected.
- **Surrogate pairs** — `\uD83D\uDE00` is decoded to the emoji `😀`. A lone high or low surrogate is rejected.
- **Raw control characters** — unescaped bytes `< 0x20` inside a string are rejected. DEL (0x7F) is allowed unescaped,
  per RFC 8259.
- **UTF-8 validation** — raw multi-byte sequences inside strings are validated. Overlong encodings, truncated sequences,
  UTF-8-encoded surrogates and codepoints above U+10FFFF are rejected.
- **`-0.0`** — serializes to `-0` (numerically equal; the sign bit is not preserved across a round-trip).

## Testing

### Functional tests

```sh
g++ -std=c++17 -O2 test_json.cpp liten_json.cpp -o test_json
./test_json        # 182 assertions; exits 0 on success
```

Covers: all six JSON value types, business-shaped documents, numeric edge cases (INT64 min/max, overflow, scientific
notation, leading zeros), string escapes, `\uXXXX` and surrogate pairs, malformed structures (unbalanced brackets,
trailing commas, stray commas, comments, single quotes), whitespace handling, duplicate keys, depth limits,
type-mismatch access, and `Stringify()` round-trip stability.

### JSONTestSuite conformance

The `test_suite.cpp` runner executes the third-party
[JSONTestSuite](https://github.com/nst/JSONTestSuite). Two modes are available:

```sh
./suite parsing   [path/to/test_parsing]   # y_* accept, n_* reject, i_* report
./suite transform [path/to/test_transform] # round-trip stability
```

Without an explicit path, the runner looks in `JSONTestSuite/test_parsing` and
`JSONTestSuite/test_transform` relative to the current working directory, so run it from the project root after placing
the suite there.

Historical results (against the upstream JSONTestSuite):

- **test_parsing**: `95/95` `y_` accepted, `188/188` `n_` rejected, `35` `i_` reported.
- **test_transform**: all valid documents round-trip stably; `number_*` values that overflow or underflow are rejected,
  the rest round-trip unchanged.

### Performance

`test_perf.cpp` benchmarks **parse** and **serialize** separately on the same payloads. Run it with:

```sh
g++ -std=c++17 -O2 -DNDEBUG test_perf.cpp liten_json.cpp -o test_perf
./test_perf
```

Example output (Release / `-O2`, local machine; figures vary by hardware):

> This test is run on AMD R5 50 series CPUs.

**Parse phase**

| Scenario                  | Size   | per op  | throughput |
|---------------------------|--------|---------|------------|
| small object              | 24 B   | 0.22 us | 104 MB/s   |
| medium JSON (100 users)   | 10 KB  | 89 us   | 110 MB/s   |
| large JSON (1000 users)   | 105 KB | 964 us  | 104 MB/s   |
| big array (10000 ints)    | 49 KB  | 193 us  | 242 MB/s   |
| long string (64 KB)       | 65 KB  | 97 us   | 647 MB/s   |
| deep nesting (100 levels) | 201 B  | 5.5 us  | 35 MB/s    |
| int array (1000)          | 3.9 KB | 18 us   | 211 MB/s   |
| float array (1000)        | 5.9 KB | 27 us   | 208 MB/s   |

**Serialize phase**

| Scenario                  | Size   | per op  | throughput |
|---------------------------|--------|---------|------------|
| small object              | 24 B   | 0.13 us | 173 MB/s   |
| medium JSON (100 users)   | 10 KB  | 49 us   | 203 MB/s   |
| large JSON (1000 users)   | 105 KB | 525 us  | 191 MB/s   |
| big array (10000 ints)    | 49 KB  | 198 us  | 236 MB/s   |
| long string (64 KB)       | 65 KB  | 126 us  | 496 MB/s   |
| deep nesting (100 levels) | 201 B  | 1.2 us  | 166 MB/s   |
| int array (1000)          | 3.9 KB | 20 us   | 184 MB/s   |
| float array (1000)        | 5.9 KB | 106 us  | 53 MB/s    |

## License

This project is provided as-is. If you clone the JSONTestSuite for the conformance runner, that directory is the
JSONTestSuite project and retains its own license.
