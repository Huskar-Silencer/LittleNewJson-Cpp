/// @file main.cpp
/// @brief Minimal usage example for the LittleNewJson library.
///
/// Demonstrates parsing a JSON document, reading values of different types,
/// and serializing the node back to JSON text.

#include <iostream>

#include "liten_json.h"

/// @brief Basic usage: parse, read values, serialize.
int main() {
  const std::string json_str =
      R"({"name":"Alice","age":30,"tags":["a","b"],"ok":true,"score":9.5})";

  auto result = littlenewjson::ParseJsonString(json_str);
  if (!result.Ok()) {
    std::cerr << "Parse failed: " << result.GetMsg() << std::endl;
    return 1;
  }

  const auto& node = result.GetNode();
  const auto& obj = node.GetAsObject();

  std::cout << "name  = " << obj.at("name").GetAsString() << "\n";
  std::cout << "age   = " << obj.at("age").GetAsInt() << "\n";
  std::cout << "score = " << obj.at("score").GetAsDouble() << "\n";
  std::cout << "ok    = " << (obj.at("ok").GetAsBool() ? "true" : "false")
            << "\n";
  std::cout << "tags  = [";
  for (const auto& tag : obj.at("tags").GetAsArray()) {
    std::cout << " " << tag.GetAsString();
  }
  std::cout << " ]\n";

  std::cout << "re-serialized: " << node.Stringify() << "\n";
  return 0;
}
