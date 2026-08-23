#ifndef LITTLENEWJSON_CPP_LIBRARY_H
#define LITTLENEWJSON_CPP_LIBRARY_H

/// @file library.h
/// @brief Public API of the LittleNewJson library.
///
/// LittleNewJson is a small, dependency-free JSON parser and serializer for
/// C++17. The public surface is deliberately minimal: a variant-backed node
/// type, a parse-result type, and two entry-point functions.
///
/// Typical usage:
/// @code{.cpp}
///   auto result = littlenewjson::ParseJsonString(R"({"a":1})");
///   if (result.Ok()) {
///     std::cout << result.GetNode().GetAsObject().at("a").GetAsInt();
///   }
/// @endcode

/// Standard library headers used across the public API.
#include <cmath>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

/// @namespace littlenewjson
/// @brief Primary namespace of the library; all public symbols live here.
namespace littlenewjson {

/// Forward declaration so the container aliases below can reference it.
class LitenJsonNode;

/// @name JSON value aliases
/// @brief Maps each JSON data type to a concrete C++ type.
///
/// These aliases keep the API readable and make it trivial to swap an
/// underlying container type without touching the rest of the code.
/// @{
using JsonObjectType = std::map<std::string, LitenJsonNode>;  ///< JSON object: string-keyed map
using JsonArrayType = std::vector<LitenJsonNode>;             ///< JSON array: vector of nodes
using JsonStringType = std::string;                           ///< JSON string
using JsonBoolType = bool;                                    ///< JSON boolean
using JsonIntType = int64_t;                                  ///< JSON integer (64-bit)
using JsonDoubleType = std::double_t;                         ///< JSON number (IEEE double)
using JsonNullType = std::nullptr_t;                          ///< JSON null
using JsonStringViewType = std::string_view;                  ///< Non-owning string view
/// @}

/// @brief Discriminates which alternative of the variant is currently stored
///        in a LitenJsonNode.
///
/// The order of enumerators intentionally matches the alternative order of
/// the underlying std::variant so the two stay in sync.
enum class NodeTypeEnum { Object, Array, String, Bool, Int, Double, Null };

/// @class LitenJsonNode
/// @brief Represents one JSON value of any type.
///
/// The payload is held in a std::variant whose active alternative determines
/// the node type. Nodes are value types: they can be copied, moved, compared,
/// and stored in the standard containers used by the aliases above.
///
/// The node type can be queried with GetNodeType() and the underlying value
/// retrieved with the matching GetAsXxx() accessor. Calling the wrong
/// accessor throws std::runtime_error.
class LitenJsonNode {
 public:
  /// @brief Default constructor: creates a JSON null node.
  explicit LitenJsonNode() : value_(nullptr) {}
  ~LitenJsonNode() = default;

  /// @name Copy constructors (lvalue)
  /// @brief Construct a node from a const reference to any JSON type.
  ///
  /// The variant is initialized from a deep copy of the supplied value.
  /// @{
  explicit LitenJsonNode(const JsonObjectType& value) : value_(value) {}
  explicit LitenJsonNode(const JsonArrayType& value) : value_(value) {}
  explicit LitenJsonNode(const JsonStringType& value) : value_(value) {}
  /// @brief Construct a string node from a C-string literal.
  ///
  /// Unlike a bare `bool` overload, a `const char*` always produces a string
  /// node, never a boolean.
  explicit LitenJsonNode(const char* str) : value_(str) {}
  explicit LitenJsonNode(const JsonBoolType& value) : value_(value) {}
  explicit LitenJsonNode(const JsonIntType& value) : value_(value) {}
  explicit LitenJsonNode(const JsonDoubleType& value) : value_(value) {}
  explicit LitenJsonNode(const JsonNullType& value) : value_(value) {}
  /// @}

  /// @name Move constructors (rvalue)
  /// @brief Construct a node by stealing the payload of a temporary value.
  ///
  /// Useful to avoid copies when building large objects or arrays.
  /// @{
  explicit LitenJsonNode(JsonObjectType&& value) : value_(std::move(value)) {}
  explicit LitenJsonNode(JsonArrayType&& value) : value_(std::move(value)) {}
  explicit LitenJsonNode(JsonStringType&& value) : value_(std::move(value)) {}
  /// @}

  /// @name Copy / move construction and assignment
  /// @{
  LitenJsonNode(const LitenJsonNode& other) = default;
  LitenJsonNode(LitenJsonNode&& other) noexcept
      : value_(std::move(other.value_)) {
    /// Leave the source in a valid "null" state after a move.
    other.value_ = nullptr;
  }

  /// @brief Copy assignment with self-assignment protection.
  LitenJsonNode& operator=(const LitenJsonNode& other) {
    if (this == &other) return *this;
    value_ = other.value_;
    return *this;
  }

  /// @brief Move assignment; the source is reset to a null node.
  LitenJsonNode& operator=(LitenJsonNode&& other) noexcept {
    if (this == &other) return *this;
    value_ = std::move(other.value_);
    other.value_ = nullptr;
    return *this;
  }
  /// @}

 private:
  /// @brief Swaps the variant payloads of two nodes without swapping other
  ///        state. Guaranteed noexcept.
  friend void swap(LitenJsonNode& lhs, LitenJsonNode& rhs) noexcept {
    std::swap(lhs.value_, rhs.value_);
  }

 public:
  /// @brief Returns the JSON type currently stored in this node.
  ///
  /// The type is derived from the active alternative of the underlying
  /// variant; no side effects are performed.
  /// @return One of the NodeTypeEnum enumerators.
  /// @throws std::runtime_error if the variant index is out of range (should
  ///         never happen for a properly constructed node).
  [[nodiscard]] NodeTypeEnum GetNodeType() const {
    switch (value_.index()) {
      case 0:
        return NodeTypeEnum::Object;
      case 1:
        return NodeTypeEnum::Array;
      case 2:
        return NodeTypeEnum::String;
      case 3:
        return NodeTypeEnum::Bool;
      case 4:
        return NodeTypeEnum::Int;
      case 5:
        return NodeTypeEnum::Double;
      case 6:
        return NodeTypeEnum::Null;
      default:
        throw std::runtime_error("Unknown variant index");
    }
  }

  /// @name Typed accessors
  /// @brief Retrieve the stored value as a specific JSON type.
  ///
  /// Each accessor first checks GetNodeType() and throws std::runtime_error
  /// if the stored type does not match. Both mutable and const overloads are
  /// provided so a const LitenJsonNode can still be read safely.
  /// @{
  JsonObjectType& GetAsObject() {
    if (GetNodeType() != NodeTypeEnum::Object)
      throw std::runtime_error("Node Type not match.");
    return std::get<JsonObjectType>(value_);
  }

  [[nodiscard]] const JsonObjectType& GetAsObject() const {
    if (GetNodeType() != NodeTypeEnum::Object)
      throw std::runtime_error("Node Type not match.");
    return std::get<JsonObjectType>(value_);
  }

  JsonArrayType& GetAsArray() {
    if (GetNodeType() != NodeTypeEnum::Array)
      throw std::runtime_error("Node Type not match.");
    return std::get<JsonArrayType>(value_);
  }

  [[nodiscard]] const JsonArrayType& GetAsArray() const {
    if (GetNodeType() != NodeTypeEnum::Array)
      throw std::runtime_error("Node Type not match.");
    return std::get<JsonArrayType>(value_);
  }

  JsonStringType& GetAsString() {
    if (GetNodeType() != NodeTypeEnum::String)
      throw std::runtime_error("Node Type not match.");
    return std::get<JsonStringType>(value_);
  }

  [[nodiscard]] const JsonStringType& GetAsString() const {
    if (GetNodeType() != NodeTypeEnum::String)
      throw std::runtime_error("Node Type not match.");
    return std::get<JsonStringType>(value_);
  }

  JsonBoolType& GetAsBool() {
    if (GetNodeType() != NodeTypeEnum::Bool)
      throw std::runtime_error("Node Type not match.");
    return std::get<JsonBoolType>(value_);
  }

  /// @brief Const accessor for a boolean value; returns by value.
  [[nodiscard]] bool GetAsBool() const {
    if (GetNodeType() != NodeTypeEnum::Bool)
      throw std::runtime_error("Node Type not match.");
    return std::get<JsonBoolType>(value_);
  }

  JsonIntType& GetAsInt() {
    if (GetNodeType() != NodeTypeEnum::Int)
      throw std::runtime_error("Node Type not match.");
    return std::get<JsonIntType>(value_);
  }

  [[nodiscard]] const JsonIntType& GetAsInt() const {
    if (GetNodeType() != NodeTypeEnum::Int)
      throw std::runtime_error("Node Type not match.");
    return std::get<JsonIntType>(value_);
  }

  JsonDoubleType& GetAsDouble() {
    if (GetNodeType() != NodeTypeEnum::Double)
      throw std::runtime_error("Node Type not match.");
    return std::get<JsonDoubleType>(value_);
  }

  [[nodiscard]] const JsonDoubleType& GetAsDouble() const {
    if (GetNodeType() != NodeTypeEnum::Double)
      throw std::runtime_error("Node Type not match.");
    return std::get<JsonDoubleType>(value_);
  }
  /// @}

  /// @brief Assigns a new value to this node.
  ///
  /// The node type is derived automatically from the variant alternative that
  /// T1 resolves to, so the caller does not need to set a type explicitly.
  /// @tparam T1 Any type constructible from the supported JSON types.
  /// @param value The new value; forwarded to the variant.
  template <typename T1>
  void SetValue(T1&& value) {
    value_ = std::forward<T1>(value);
  }

  /// @brief Parses a JSON document into this existing node, replacing its
  ///        current value on success.
  /// @param str The JSON text to parse.
  /// @param msg On failure, filled with a human-readable error description.
  /// @return true on success, false on failure.
  bool ParseJsonString(const JsonStringType& str, JsonStringType& msg);
  /// @brief Serializes this node back to a JSON text string.
  /// @return The JSON representation of the node (never empty for a valid node).
  [[nodiscard]] JsonStringType Stringify() const;

 private:
  /// @brief The variant holding every possible JSON payload.
  ///
  /// The alternative order must stay aligned with NodeTypeEnum.
  using NodeValueType =
      std::variant<JsonObjectType, JsonArrayType, JsonStringType, JsonBoolType,
                   JsonIntType, JsonDoubleType, JsonNullType>;
  NodeValueType value_;
};

/// @class LitenParseResult
/// @brief Result of a JSON parse operation.
///
/// Carries a success flag, an optional error message, and the parsed root
/// node. This is the return type of the free function ParseJsonString().
class LitenParseResult {
  bool is_ok_ = false;
  JsonStringType msg_;
  LitenJsonNode node_;

 public:
  /// @brief Default constructor: represents a failed parse with no message.
  LitenParseResult() = default;
  /// @brief Constructs a result from a success flag, message and node.
  /// @param is_ok Whether parsing succeeded.
  /// @param msg Error description (empty on success).
  /// @param node The parsed root node (moved into the result).
  LitenParseResult(const bool is_ok, const JsonStringType& msg,
                   LitenJsonNode node = LitenJsonNode())
      : is_ok_(is_ok), msg_(msg), node_(std::move(node)) {}

  /// @brief Returns true if parsing succeeded.
  [[nodiscard]] bool Ok() const { return is_ok_; }
  /// @brief Returns the error message; empty when Ok() is true.
  [[nodiscard]] const JsonStringType& GetMsg() const { return msg_; }
  /// @brief Mutable access to the parsed root node.
  [[nodiscard]] LitenJsonNode& GetNode() { return node_; }
  /// @brief Const access to the parsed root node.
  [[nodiscard]] const LitenJsonNode& GetNode() const { return node_; }
};

/// @brief Parses a complete JSON document and returns the result.
///
/// The whole input must be consumed; trailing garbage (for example `{}x`) is
/// reported as an error. On success the result carries the root node; on
/// failure it carries a descriptive message.
/// @param str The JSON text to parse.
/// @return A LitenParseResult wrapping the outcome.
LitenParseResult ParseJsonString(const JsonStringType& str);
/// @brief Free-function form of LitenJsonNode::Stringify().
/// @param target_node The node to serialize.
/// @return The JSON text representation of the node.
JsonStringType Stringify(const LitenJsonNode& target_node);
}  // namespace littlenewjson

#endif  // LITTLENEWJSON_CPP_LIBRARY_H
