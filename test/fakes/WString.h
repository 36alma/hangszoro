#pragma once
// Az Arduino String-jének az a része, amelyet a firmware használ.

#include <cstdio>
#include <string>

class String {
 public:
  String(const char* text = "") : text_(text ? text : "") {}
  explicit String(char c) : text_(1, c) {}
  explicit String(int n) : text_(std::to_string(n)) {}
  explicit String(unsigned n) : text_(std::to_string(n)) {}
  explicit String(long n) : text_(std::to_string(n)) {}
  explicit String(unsigned long n) : text_(std::to_string(n)) {}

  unsigned length() const { return (unsigned)text_.size(); }
  const char* c_str() const { return text_.c_str(); }
  char operator[](unsigned i) const { return i < text_.size() ? text_[i] : '\0'; }
  String substring(unsigned from, unsigned to) const {
    if (from > to) std::swap(from, to);
    if (from >= text_.size()) return String();
    return make(text_.substr(from, to - from));
  }
  String& operator+=(const String& other) { return text_ += other.text_, *this; }
  String& operator+=(const char* other) { return text_ += other, *this; }
  String& operator+=(char c) { return text_ += c, *this; }
  bool operator==(const String& other) const { return text_ == other.text_; }
  bool operator==(const char* other) const { return text_ == other; }

  friend String operator+(const String& a, const String& b) { return make(a.text_ + b.text_); }
  friend String operator+(const String& a, const char* b) { return make(a.text_ + b); }
  friend String operator+(const char* a, const String& b) { return make(a + b.text_); }
  friend String operator+(const String& a, char b) { return make(a.text_ + b); }

 private:
  static String make(std::string text) {
    String s;
    s.text_ = std::move(text);
    return s;
  }
  std::string text_;
};
