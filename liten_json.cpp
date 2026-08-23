/// @file library.cpp
/// @brief Implementation of the LittleNewJson parser and serializer.
///
/// The implementation lives in an internal namespace so that only the public
/// symbols declared in library.h are exposed. Parsing is done by a recursive
/// descent parser over a std::string_view; serialization walks the node tree
/// with a size-estimation pre-pass to avoid reallocations.
///
/// @par Thread safety
/// All public entry points are independent of any shared state; a
/// LitenJsonParser instance is created per call, so parsing is safe to use
/// concurrently. LitenJsonNode values are ordinary value types.
///
/// @par Error model
/// Parse failures are reported via exceptions internally and translated into
/// a LitenParseResult (or an out-parameter message) at the public boundary.
/// Serialization throws std::runtime_error only for impossible states.

#include "liten_json.h"

/// Standard headers used by the parser and serializer.
#include <array>
#include <cassert>
#include <charconv>
#include <sstream>

/// @namespace littlenewjson::internal
/// @brief Internal implementation details.
///
/// Everything in this namespace is an implementation detail and should not be
/// used by consumers of the library. The anonymous sub-namespace holds the
/// actual parser machinery.
namespace littlenewjson::internal {

namespace {

/// All parser logic that does not need to be public lives in an anonymous
/// namespace so it is internal to this translation unit.
using UnCharType = unsigned char;
constexpr int kMaxDigits = std::numeric_limits<double>::max_digits10 + 8;

/// A set of small, stateless helpers shared by the parser and the serializer.
class LitenJsonParserTools {
 public:
  /// Utility class: not meant to be instantiated or copied.
  LitenJsonParserTools() = delete;
  LitenJsonParserTools(const LitenJsonParserTools&) = delete;
  LitenJsonParserTools& operator=(const LitenJsonParserTools&) = delete;
  LitenJsonParserTools(LitenJsonParserTools&&) = delete;
  LitenJsonParserTools& operator=(LitenJsonParserTools&&) = delete;

  /// True for the four JSON whitespace characters.
  static bool isWhiteSpaceChar(const UnCharType c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
  }

  /// True for characters that may begin a JSON number: '-' or a digit.
  static bool isNumberStartChar(const UnCharType c) {
    return c == '-' || (c >= '0' && c <= '9');
  }

  /// True for control characters (0x00-0x1F), which must be escaped in strings.
  static bool isControlChar(const UnCharType c) { return c < 0x20; }

  /// True for a single-byte character (0x00-0x7F). DEL (0x7F) is included:
  /// per RFC 8259 it is a valid unescaped string character.
  static bool isAsciiChar(const UnCharType c) { return c <= 0x7F; }

  /// True for characters allowed after a backslash inside a JSON string.
  static bool isEscapeChar(const UnCharType c) {
    return c == '"' || c == '\\' || c == '/' || c == 'b' || c == 'f' ||
           c == 'n' || c == 'r' || c == 't' || c == 'u';
  }

  /// True for any character that may legally appear in a JSON number token.
  static bool isJsonNumberChar(const UnCharType c) {
    return (c >= '0' && c <= '9') || c == '.' || c == 'e' || c == 'E' ||
           c == '+' || c == '-';
  }

  /// True for a plain decimal digit.
  static bool isJsonNumberDigitChar(const UnCharType c) {
    return c >= '0' && c <= '9';
  }

  /// True when the escape character introduces a \uXXXX sequence.
  static bool isHexDigitStart(const UnCharType c) { return c == 'u'; }

  static bool isHighSurrogate(const uint16_t c) {
    return c >= 0xD800 && c <= 0xDBFF;
  }

  static bool isLowSurrogate(const uint16_t c) {
    return c >= 0xDC00 && c <= 0xDFFF;
  }

  static uint32_t combineHighAndLow(const uint16_t high, const uint16_t low) {
    return 0x10000 + (((high - 0xD800) << 10) | (low - 0xDC00));
  }

  /// Maps a JSON single-character escape to its real character.
  static UnCharType convertEscapeChar(const UnCharType c) {
    switch (c) {
      case 'n':
        return '\n';
      case 't':
        return '\t';
      case 'r':
        return '\r';
      case '"':
        return '\"';
      case '\\':
        return '\\';
      case 'b':
        return '\b';
      case 'f':
        return '\f';
      default:
        return c;
    }
  }

  static uint64_t calSerializeJsonStringSize(const JsonStringViewType sv) {
    uint64_t largen_size = 0;
    for (const UnCharType c : sv) {
      if (isEscapeChar(c))
        ++largen_size;
      else if (isControlChar(c))
        largen_size += 5;
    }
    return largen_size + sv.size();
  }

  /// Serializes a raw string into a quoted, escaped JSON string literal.
  static JsonStringType serializeJsonString(const JsonStringViewType sv) {
    JsonStringType result;
    result.reserve(calSerializeJsonStringSize(sv));
    result.push_back('"');
    for (const UnCharType c : sv) {
      switch (c) {
        case '"':
          result.append("\\\"");
          break;
        case '\\':
          result.append("\\\\");
          break;
        case '\b':
          result.append("\\b");
          break;
        case '\f':
          result.append("\\f");
          break;
        case '\n':
          result.append("\\n");
          break;
        case '\r':
          result.append("\\r");
          break;
        case '\t':
          result.append("\\t");
          break;
        default:
          if (isControlChar(c)) {
            /// Other control characters are emitted as \u00XX.
            char buf[7];
            snprintf(buf, sizeof(buf), "\\u%04x", c);
            result.append(buf);
          } else
            result.push_back(static_cast<char>(c));
          break;
      }
    }
    result.push_back('"');
    return result;
  }

  static JsonIntType convertIntegerStr2Integer(const JsonStringViewType sv) {
    JsonIntType result;
    const auto [ptr, ec] =
        std::from_chars(sv.data(), sv.data() + sv.size(), result);
    if (ec == std::errc() && ptr == sv.data() + sv.size()) return result;
    throw std::invalid_argument("Invalid integer string.");
  }

  static JsonDoubleType convertDoubleStr2Double(const JsonStringViewType sv) {
    JsonDoubleType result;
    const auto [ptr, ec] =
        std::from_chars(sv.data(), sv.data() + sv.size(), result);
    if (ec == std::errc() && ptr == sv.data() + sv.size()) return result;
    throw std::invalid_argument("Invalid double string.");
  }

  static bool appendUtf8Codepoint(
      JsonStringType& result,
      const uint32_t codepoint) {  ///< Max valid Unicode codepoint.
    if (codepoint > 0x10FFFF) return false;

    /// Surrogates must never be encoded directly as UTF-8.
    if (codepoint >= 0xD800 && codepoint <= 0xDFFF) return false;

    /// 1 byte
    /// U+0000 ~ U+007F
    if (codepoint <= 0x7F) result.push_back(static_cast<char>(codepoint));

    /// 2 bytes
    /// U+0080 ~ U+07FF
    else if (codepoint <= 0x7FF) {
      result.push_back(static_cast<char>(0xC0 | (codepoint >> 6)));
      result.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    }

    /// 3 bytes
    /// U+0800 ~ U+FFFF
    else if (codepoint <= 0xFFFF) {
      result.push_back(static_cast<char>(0xE0 | (codepoint >> 12)));
      result.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
      result.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    }

    /// 4 bytes
    /// U+10000 ~ U+10FFFF
    else {
      result.push_back(static_cast<char>(0xF0 | (codepoint >> 18)));
      result.push_back(static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F)));
      result.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
      result.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    }
    return true;
  }

  static uint64_t estimateStringifySize(const LitenJsonNode& target_node) {
    switch (target_node.GetNodeType()) {
      case NodeTypeEnum::Object: {
        /// '{' plus one ',' per key plus the serialized key and value.
        uint64_t result = 1;
        const auto& value = target_node.GetAsObject();
        for (const auto& [key, node] : value) {
          result += key.size();
          result += estimateStringifySize(node);
          ++result;
        }
        return result;
      } break;
      case NodeTypeEnum::Array: {
        /// '[' plus one ',' per element plus each element's size.
        uint64_t result = 1;
        const auto& value = target_node.GetAsArray();
        for (const auto& node : value) {
          result += estimateStringifySize(node);
          ++result;
        }
        return result;
      } break;
      case NodeTypeEnum::String: {
        /// Raw length plus room for quotes and escape expansion.
        const auto raw_size = target_node.GetAsString().size();
        return raw_size + (raw_size >> 1);
      }
      case NodeTypeEnum::Bool:
        return target_node.GetAsBool() ? 4 : 5;
      case NodeTypeEnum::Int:
        return 20;  // enough for int64_t as text
      case NodeTypeEnum::Double:
        return kMaxDigits;
      case NodeTypeEnum::Null:
        return 4;
      default:
        assert(false);
        return 0;
    }
    return 0;
  }
};

/// Recursive-descent parser over a std::string_view. Keeps an explicit depth
/// counter to guard against stack exhaustion on deeply nested documents.
class LitenJsonParser {
  /// Structural and literal characters.
  static constexpr UnCharType kObjectStart = '{';
  static constexpr UnCharType kObjectEnd = '}';
  static constexpr UnCharType kArrayStart = '[';
  static constexpr UnCharType kArrayEnd = ']';
  static constexpr UnCharType kStringStart = '\"';
  static constexpr UnCharType kStringEnd = '\"';
  static constexpr UnCharType kTrueStart = 't';
  static constexpr UnCharType kFalseStart = 'f';
  static constexpr UnCharType kNullStart = 'n';
  static constexpr UnCharType kBackslash = '\\';
  static constexpr UnCharType kComma = ',';
  /// Maximum allowed nesting depth.
  static constexpr int kMaxParseDepth = 1024;

 public:
  /// The parser owns a view into the caller's string; the string must outlive
  /// the parser.
  explicit LitenJsonParser(const JsonStringType& str) : parser_sv_(str) {}
  LitenJsonParser(const LitenJsonParser&) = delete;
  LitenJsonParser& operator=(const LitenJsonParser&) = delete;
  LitenJsonParser(LitenJsonParser&&) = delete;
  LitenJsonParser& operator=(LitenJsonParser&&) = delete;
  /// Parses the whole document and returns the root node.
  LitenJsonNode Parse();

 private:
  /// Per-type parse routines. `result` is filled by each routine.
  void parseValue(LitenJsonNode& result);
  void parseObject(JsonObjectType& result);
  void parseArray(JsonArrayType& result);
  bool parseBool();
  void parseNumber(bool& is_integer, int64_t& integer_result,
                   double_t& double_result);
  std::nullptr_t parseNull();
  void parseString(JsonStringType& result);
  bool parseEscapeCharAtCurrent(JsonStringType& result);
  bool parseUnicodeAtCurrent(uint16_t& result);
  [[nodiscard]] int checkMultiUtf8AtCurrent() const;

  /// Throws a runtime_error with a message and the offending position.
  static void parseReject(const JsonStringType& msg, uint64_t pos);

  /// Input view and the current scan position.
  JsonStringViewType parser_sv_;
  uint64_t index_ = 0;
  int parse_depth_ = 0;

  /// Low-level cursor helpers.
  [[nodiscard]] uint64_t index() const { return index_; }
  [[nodiscard]] uint64_t size() const { return parser_sv_.size(); }
  /// Returns the character at the cursor without advancing.
  [[nodiscard]] UnCharType current() const { return parser_sv_[index_]; }
  [[nodiscard]] bool hasNext() const { return index_ < parser_sv_.size(); }
  [[nodiscard]] bool empty() const { return parser_sv_.empty(); }
  /// Returns the character at the cursor and advances by one.
  UnCharType next() { return parser_sv_[index_++]; }

  [[nodiscard]] UnCharType at(const uint64_t index) const {
    return parser_sv_.at(index);
  };

  /// Advances the cursor by `count` characters, clamped to the end.
  void moveSteps(const uint64_t count) {
    index_ += count;
    if (index_ > parser_sv_.size()) index_ = parser_sv_.size();
  }

  /// Number of characters remaining from the cursor to the end.
  [[nodiscard]] uint64_t remainCount() const {
    return parser_sv_.size() - index_;
  }

  /// Skips over any whitespace at the cursor.
  void skipWhiteSpace() {
    while (hasNext() && LitenJsonParserTools::isWhiteSpaceChar(current()))
      next();
  }
};
}  // namespace

/// Entry point: rejects empty input, then parses a single top-level value.
LitenJsonNode LitenJsonParser::Parse() {
  if (empty()) parseReject("The input is empty.", 0);
  LitenJsonNode result;
  parseValue(result);
  return result;
}

/// Parses one JSON value (object, array, string, bool, null or number) into
/// `result`. Depth is incremented on entry and decremented on exit.
void LitenJsonParser::parseValue(LitenJsonNode& result) {
  if (parse_depth_ == kMaxParseDepth)
    parseReject("Maximum nesting depth exceeded.", index());
  skipWhiteSpace();
  if (!hasNext())
    parseReject("Unexpected end of input while expecting a value.", index());
  ++parse_depth_;
  switch (const UnCharType c = current()) {
    case kObjectStart: {
      JsonObjectType result_object;
      parseObject(result_object);
      result.SetValue(std::move(result_object));
    } break;
    case kArrayStart: {
      JsonArrayType result_array;
      parseArray(result_array);
      result.SetValue(std::move(result_array));
    } break;
    case kStringStart: {
      JsonStringType result_str;
      parseString(result_str);
      result.SetValue(std::move(result_str));
    } break;
    case kTrueStart:
    case kFalseStart: {
      bool result_bool = parseBool();
      result.SetValue(result_bool);
    } break;
    case kNullStart: {
      std::nullptr_t result_null = parseNull();
      result.SetValue(result_null);
    } break;
    default: {
      /// Any other character is either the start of a number or invalid.
      if (LitenJsonParserTools::isNumberStartChar(c)) {
        bool is_integer = true;
        int64_t integer_result;
        double_t double_result;
        parseNumber(is_integer, integer_result, double_result);
        if (is_integer)
          result.SetValue(integer_result);
        else
          result.SetValue(double_result);
      } else
        parseReject("Invalid character: expected a value.", index());
    } break;
  }
  skipWhiteSpace();
  --parse_depth_;
  /// At the top level, nothing may remain after the value.
  if (parse_depth_ == 0 && remainCount() > 0)
    parseReject("Trailing content after the root value.", index());
}

/// Parses a JSON object `{ "key": value, ... }` into a std::map. A small state
/// machine tracks which grammar token is expected next. Duplicate keys are
/// handled with insert_or_assign, so the last value wins.
void LitenJsonParser::parseObject(JsonObjectType& result) {
  uint8_t state = 0;
  JsonStringType key;
  while (hasNext()) {
    switch (state) {
      case 0: {
        /// Expect the opening '{'.
        if (const UnCharType c = next(); c != kObjectStart)
          parseReject("Invalid object start: expected '{'.", index());
        skipWhiteSpace();
        state = 1;
      } break;
      case 1: {
        /// Expect either '}' (empty object) or the opening '"' of a key.
        const UnCharType c = current();
        if (c == kObjectEnd) {
          moveSteps(1);
          return;
        }
        if (c == kStringStart) {
          key.clear();
          parseString(key);
          skipWhiteSpace();
          state = 2;
        } else
          parseReject("Invalid object key: expected a quoted string.", index());
      } break;
      case 2: {
        /// Expect the ':' separating key and value.
        if (const UnCharType c = next(); c != ':')
          parseReject("Invalid object member: expected ':' after the key.",
                      index());
        state = 3;
      } break;
      case 3: {
        /// Parse the value and store it under the current key.
        LitenJsonNode value;
        parseValue(value);
        result.insert_or_assign(key, std::move(value));
        state = 4;
      } break;
      case 4: {
        /// Expect either ',' (more pairs) or '}' (end of object).
        const UnCharType c = next();
        if (c == kObjectEnd) return;
        if (c == kComma) {
          skipWhiteSpace();
          state = 5;
        } else
          parseReject("Invalid object member: expected ',' or '}'.", index());
      } break;
      case 5: {
        /// After a comma, expect the next key's opening '"'.
        if (const UnCharType c = current(); c == kStringStart) {
          key.clear();
          parseString(key);
          skipWhiteSpace();
          state = 2;
        } else
          parseReject("Invalid object key: expected a quoted string.", index());
      } break;
      default:
        assert(false);
        break;
    }
  }
  /// The input ended before the object was closed.
  parseReject("Unexpected end of input: object was not closed.", index());
}

/// Parses a JSON array `[ value, ... ]` into a std::vector. A state machine
/// distinguishes "expect value" from "expect , or ]".
void LitenJsonParser::parseArray(JsonArrayType& result) {
  uint8_t state = 0;
  while (hasNext()) {
    if (state == 0) {
      /// Expect the opening '['.
      if (const UnCharType c = next(); c != kArrayStart)
        parseReject("Invalid array start: expected '['.", index());
      skipWhiteSpace();
      state = 1;
    } else if (state == 1) {
      /// Expect either ']' (empty array) or the first value.
      if (const UnCharType c = current(); c == kArrayEnd) {
        moveSteps(1);
        return;
      }
      LitenJsonNode value;
      parseValue(value);
      result.emplace_back(std::move(value));
      state = 2;
    } else if (state == 2) {
      /// Expect either ',' (more items) or ']' (end of array).
      const UnCharType c = next();
      if (c == kArrayEnd) return;
      if (c == kComma)
        state = 3;
      else
        parseReject("Invalid array: expected ',' or ']'.", index());
    } else if (state == 3) {
      /// After a comma, parse the next value.
      LitenJsonNode value;
      parseValue(value);
      result.emplace_back(std::move(value));
      state = 2;
    }
  }
  /// The input ended before the array was closed.
  parseReject("Unexpected end of input: array was not closed.", index());
}

/// Parses a JSON string literal (including the surrounding quotes) into
/// `result`. Handles escape sequences and \uXXXX escapes; UTF-16 surrogate
/// pairs are combined into a single codepoint and emitted as UTF-8. A lone
/// high or low surrogate is rejected.
void LitenJsonParser::parseString(JsonStringType& result) {
  if (const UnCharType c = next(); c != kStringStart)
    parseReject("Invalid string start: expected '\"'.", index());
  while (hasNext()) {
    const UnCharType c = current();
    if (c == kStringEnd) {
      moveSteps(1);
      return;
    }
    if (c == kBackslash) {
      if (moveSteps(1); !parseEscapeCharAtCurrent(result))
        parseReject("Unexpected escape character.", index());
    } else if (LitenJsonParserTools::isControlChar(c)) {
      parseReject("Unexpected control character in string.", index());
    } else if (LitenJsonParserTools::isAsciiChar(c)) {
      result.push_back(static_cast<char>(next()));
    } else {
      const int length = checkMultiUtf8AtCurrent();
      if (length == 0) parseReject("Unexpected utf-8 char.", index());
      for (int i = 0; i < length; ++i)
        result.push_back(static_cast<char>(next()));
    }
  }
  parseReject("Unexpected end of input: string was not closed.", index());
}

bool LitenJsonParser::parseEscapeCharAtCurrent(JsonStringType& result) {
  if (!hasNext()) return false;
  const UnCharType c = next();
  if (!LitenJsonParserTools::isEscapeChar(c)) return false;
  if (!LitenJsonParserTools::isHexDigitStart(c)) {
    result.push_back(
        static_cast<char>(LitenJsonParserTools::convertEscapeChar(c)));
    return true;
  }

  uint16_t unicode_result = 0;
  if (!parseUnicodeAtCurrent(unicode_result)) return false;
  /// Ordinary (non-surrogate) codepoint: emit directly and stop here.
  if (!LitenJsonParserTools::isHighSurrogate(unicode_result) &&
      !LitenJsonParserTools::isLowSurrogate(unicode_result))
    return LitenJsonParserTools::appendUtf8Codepoint(result, unicode_result);

  if (LitenJsonParserTools::isLowSurrogate(unicode_result)) return false;

  const uint16_t high_result = unicode_result;
  if (remainCount() < 2) return false;
  if (const UnCharType expect_next = next(); expect_next != kBackslash)
    return false;
  if (const UnCharType expect_next = next();
      !LitenJsonParserTools::isHexDigitStart(expect_next))
    return false;
  if (!parseUnicodeAtCurrent(unicode_result)) return false;
  if (!LitenJsonParserTools::isLowSurrogate(unicode_result)) return false;
  return LitenJsonParserTools::appendUtf8Codepoint(
      result,
      LitenJsonParserTools::combineHighAndLow(high_result, unicode_result));
}

bool LitenJsonParser::parseUnicodeAtCurrent(uint16_t& result) {
  if (remainCount() < 4) return false;
  uint16_t local_result = 0;
  for (int i = 0; i < 4; i++) {
    uint16_t hex;
    if (const UnCharType c = next(); c >= '0' && c <= '9') {
      hex = c - '0';
    } else if (c >= 'A' && c <= 'F') {
      hex = c - 'A' + 10;
    } else if (c >= 'a' && c <= 'f') {
      hex = c - 'a' + 10;
    } else
      return false;
    local_result = static_cast<uint16_t>((local_result << 4) | hex);
  }
  result = local_result;
  return true;
}

int LitenJsonParser::checkMultiUtf8AtCurrent() const {
  const size_t start_pos = index();
  const uint8_t first = current();
  uint32_t codepoint = 0;
  int need = 0;

  /// 2 byte UTF-8
  if ((first & 0xE0) == 0xC0) {
    codepoint = first & 0x1F;
    need = 2;
  }
  /// 3 byte UTF-8
  else if ((first & 0xF0) == 0xE0) {
    codepoint = first & 0x0F;
    need = 3;
  }
  /// 4 byte UTF-8
  else if ((first & 0xF8) == 0xF0) {
    codepoint = first & 0x07;
    need = 4;
  } else {
    /// invalid leading byte
    return 0;
  }
  /// truncated UTF-8
  if (remainCount() < need) return 0;

  for (size_t i = 1; i < need; i++) {
    const uint8_t c = at(start_pos + i);
    /// must be 10xxxxxx
    if ((c & 0xC0) != 0x80) return 0;
    codepoint = (codepoint << 6) | (c & 0x3F);
  }
  /// overlong encoding
  switch (need) {
    case 2:
      if (codepoint < 0x80) return 0;
      break;
    case 3:
      if (codepoint < 0x800) return 0;
      break;
    case 4:
      if (codepoint < 0x10000) return 0;
      break;
    default:
      return 0;
  }
  /// UTF-16 surrogate range is not valid UTF-8
  if (codepoint >= 0xD800 && codepoint <= 0xDFFF) return 0;
  /// Unicode max
  if (codepoint > 0x10FFFF) return 0;
  return need;
}

/// Parses the literals "true" or "false" and returns the resulting boolean.
bool LitenJsonParser::parseBool() {
  static constexpr std::array<char, 4> kTrueChars{'t', 'r', 'u', 'e'};
  static constexpr std::array<char, 5> kFalseChars{'f', 'a', 'l', 's', 'e'};

  const UnCharType c = current();
  if (c != kTrueStart && c != kFalseStart)
    parseReject(R"(Invalid boolean: expected "true" or "false".)", index());
  const bool is_true = c == kTrueStart;
  const int limit = is_true ? kTrueChars.size() : kFalseChars.size();
  if (remainCount() < limit)
    parseReject("Incomplete boolean literal.", index());

  /// Match each expected character in order.
  for (int i = 0; i < limit; ++i) {
    const UnCharType c0 = next();
    if (const char expect = is_true ? kTrueChars[i] : kFalseChars[i];
        c0 != expect)
      parseReject("Invalid boolean literal.", index());
  }
  return is_true;
}

/// Parses a JSON number using a finite-state machine that enforces the JSON
/// number grammar (no leading zeros, optional fraction and exponent).
/// `is_integer` reports whether the value is an integer (no '.'/'e'), in which
/// case `integer_result` holds the value, otherwise `double_result` does.
void LitenJsonParser::parseNumber(bool& is_integer, JsonIntType& integer_result,
                                  JsonDoubleType& double_result) {
  const uint64_t start_index = index();
  /// True while the number is an integer (no '.' or exponent seen yet).
  bool local_is_integer = true;
  /// True when the token may legally end at the current position.
  bool allow_to_conclude_now = false;
  /// True when the token has reached its end and the loop should stop.
  bool need_end = false;
  uint8_t state = 0;
  while (hasNext()) {
    switch (state) {
      case 0: {
        /// Start: '-' or a single digit (0, or 1-9).
        const UnCharType c = next();
        if (!LitenJsonParserTools::isJsonNumberChar(c))
          parseReject("Invalid number: bad first character.", index());
        if (c == '-') {
          /// A minus sign alone is never a complete number.
          allow_to_conclude_now = false;
          state = 1;
        } else if (c == '0') {
          allow_to_conclude_now = true;
          state = 2;
        } else if (c >= '1' && c <= '9') {
          allow_to_conclude_now = true;
          state = 7;
        }
      } break;
      case 1: {
        /// After '-': must be a digit.
        const UnCharType c = next();
        if (!LitenJsonParserTools::isJsonNumberDigitChar(c))
          parseReject("Invalid number: expected a digit after '-'.", index());
        if (c == '0') {
          state = 2;
        } else
          state = 7;
        allow_to_conclude_now = true;
      } break;
      case 2: {
        /// After a leading '0': fraction, exponent or end.
        if (const UnCharType c = current(); c == '.') {
          allow_to_conclude_now = false;
          local_is_integer = false;
          moveSteps(1);
          state = 3;
        } else if (c == 'e' || c == 'E') {
          allow_to_conclude_now = false;
          local_is_integer = false;
          moveSteps(1);
          state = 5;
        } else
          need_end = true;  // integer like "0" or "-0"
      } break;
      case 3: {
        /// After '.': at least one digit is required.
        if (const UnCharType c = next();
            !LitenJsonParserTools::isJsonNumberDigitChar(c))
          parseReject(
              "Invalid number: expected a digit after the decimal point.",
              index());
        state = 4;
        allow_to_conclude_now = true;
      } break;
      case 4: {
        /// Fraction digits: more digits, exponent or end.
        if (const UnCharType c = current();
            LitenJsonParserTools::isJsonNumberDigitChar(c)) {
          allow_to_conclude_now = true;
          moveSteps(1);
        } else if (c == 'e' || c == 'E') {
          local_is_integer = false;
          moveSteps(1);
          state = 5;
        } else
          need_end = true;
      } break;
      case 5: {
        /// After the exponent marker: optional sign or a digit.
        if (const UnCharType c = next(); c == '-' || c == '+') {
          allow_to_conclude_now = false;
          state = 6;
        } else if (LitenJsonParserTools::isJsonNumberDigitChar(c)) {
          allow_to_conclude_now = true;
          state = 6;
        } else
          parseReject(
              "Invalid number: expected a digit or sign in the exponent.",
              index());
      } break;
      case 6: {
        /// Exponent digits or end.
        if (const UnCharType c = current();
            LitenJsonParserTools::isJsonNumberDigitChar(c)) {
          allow_to_conclude_now = true;
          moveSteps(1);
        } else
          need_end = true;
      } break;
      case 7: {
        /// Integer digits: more digits, fraction, exponent or end.
        if (const UnCharType c = current();
            LitenJsonParserTools::isJsonNumberDigitChar(c)) {
          allow_to_conclude_now = true;
          moveSteps(1);
        } else if (c == '.') {
          allow_to_conclude_now = false;
          local_is_integer = false;
          moveSteps(1);
          state = 3;
        } else if (c == 'e' || c == 'E') {
          allow_to_conclude_now = false;
          local_is_integer = false;
          moveSteps(1);
          state = 5;
        } else
          need_end = true;
      } break;
      default:
        assert(false);
        break;
    }
    if (need_end) break;
  }

  /// If the loop stopped without consuming an end marker, the number must be
  /// in a state that may legally conclude here.
  if (!need_end && !allow_to_conclude_now)
    parseReject("Invalid number: incomplete numeric token.", index());

  /// Convert the validated token with std::from_chars; any conversion error is
  /// reported as an invalid number.
  try {
    const auto number_str =
        parser_sv_.substr(start_index, index() - start_index);
    if (local_is_integer)
      integer_result =
          LitenJsonParserTools::convertIntegerStr2Integer(number_str);
    else
      double_result = LitenJsonParserTools::convertDoubleStr2Double(number_str);
    is_integer = local_is_integer;
  } catch (const std::exception& _) {
    parseReject("Invalid number: value out of range or not convertible.",
                index());
  }
}

/// Parses the literal "null" and returns nullptr.
std::nullptr_t LitenJsonParser::parseNull() {
  static constexpr std::array<char, 4> kNullChars{'n', 'u', 'l', 'l'};
  if (remainCount() < kNullChars.size())
    parseReject("Incomplete \"null\" literal.", index());
  for (const char expect : kNullChars)
    if (const UnCharType c = next(); c != expect)
      parseReject("Invalid \"null\" literal.", index());
  return nullptr;
}

/// Builds a human-readable error message (message + byte position) and throws.
void LitenJsonParser::parseReject(const JsonStringType& msg,
                                  const uint64_t pos) {
  throw std::runtime_error("||PARSE ERROR|| message -> " + msg +
                           " in position: " + std::to_string(pos));
}

/// Recursively appends the JSON text of `target_node` to `result`.
static void stringifyAction(JsonStringType& result,
                            const LitenJsonNode& target_node) {
  switch (target_node.GetNodeType()) {
    case NodeTypeEnum::Object: {
      result.push_back('{');
      const auto& value = target_node.GetAsObject();
      for (const auto& [key, node] : value) {
        result.append(LitenJsonParserTools::serializeJsonString(key));
        result.push_back(':');
        stringifyAction(result, node);
        result.push_back(',');
      }
      /// Drop the trailing comma if the object had any members.
      if (result.back() == ',') result.pop_back();
      result.push_back('}');
    } break;
    case NodeTypeEnum::Array: {
      result.push_back('[');
      const auto& value = target_node.GetAsArray();
      for (const auto& node : value) {
        stringifyAction(result, node);
        result.push_back(',');
      }
      if (result.back() == ',') result.pop_back();
      result.push_back(']');
    } break;
    case NodeTypeEnum::String: {
      result.append(
          LitenJsonParserTools::serializeJsonString(target_node.GetAsString()));
    } break;
    case NodeTypeEnum::Bool:
      target_node.GetAsBool() ? result.append("true") : result.append("false");
      break;
    case NodeTypeEnum::Int:
      result.append(std::to_string(target_node.GetAsInt()));
      break;
    case NodeTypeEnum::Double: {
      /// Use std::to_chars for the shortest lossless round-trip representation.
      JsonStringType buffer(kMaxDigits, '\0');
      auto [ptr, ec] =
          std::to_chars(buffer.data(), buffer.data() + buffer.size(),
                        target_node.GetAsDouble());
      if (ec != std::errc())
        throw std::runtime_error("The double value is invalid.");
      buffer.resize(ptr - buffer.data());
      result.append(buffer);
    } break;
    case NodeTypeEnum::Null:
      result.append("null");
      break;
    default:
      throw std::runtime_error("Unknown node type");
  }
}
}  // namespace littlenewjson::internal

namespace littlenewjson {

/// @brief Parses `str` into this node, replacing its previous value on
///        success.
///
/// Uses an internal LitenJsonParser over the input. On success the parsed
/// tree is swapped into this node; on failure `msg` receives the error text
/// and the node is left untouched.
/// @param str The JSON text to parse.
/// @param msg On failure, filled with a human-readable error description.
/// @return true on success, false on failure.
bool LitenJsonNode::ParseJsonString(const JsonStringType& str,
                                    JsonStringType& msg) {
  internal::LitenJsonParser parser(str);
  try {
    auto result = parser.Parse();
    swap(*this, result);
    return true;
  } catch (const std::exception& e) {
    msg.append(e.what());
    return false;
  }
}

/// @brief Serializes the node to JSON text.
///
/// The output string is pre-allocated based on an estimate produced by
/// countStringifySize(), then filled in recursively by stringifyAction().
/// This avoids repeated reallocation during the recursive walk.
/// @return The JSON text representation of the node.
JsonStringType LitenJsonNode::Stringify() const {
  const uint64_t estimated_size =
      internal::LitenJsonParserTools::estimateStringifySize(*this);
  JsonStringType result;
  result.reserve(estimated_size);
  internal::stringifyAction(result, *this);
  return result;
}

/// @brief Parses a complete JSON document and returns the result.
///
/// This is the top-level entry point. Any parse failure (malformed input,
/// depth overflow, trailing garbage, ...) is caught and surfaced as a
/// LitenParseResult with Ok() == false and a descriptive message.
/// @param str The JSON text to parse.
/// @return A LitenParseResult wrapping the success flag, message and node.
LitenParseResult ParseJsonString(const JsonStringType& str) {
  internal::LitenJsonParser parser(str);
  try {
    return {true, "", parser.Parse()};
  } catch (const std::exception& e) {
    return {false, e.what()};
  }
}

/// @brief Free-function form of LitenJsonNode::Stringify().
/// @param target_node The node to serialize.
/// @return The JSON text representation of the node.
JsonStringType Stringify(const LitenJsonNode& target_node) {
  return target_node.Stringify();
}
}  // namespace littlenewjson
