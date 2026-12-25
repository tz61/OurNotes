#pragma once

// What a letter, a digit or a space is, for a text's bytes, whatever the system's language: only those of
// ASCII. The C library's own go by the language that is set, and Apple's then take single bytes of
// UTF-8 for letters of Latin-1: 0xA0, the last one of "习", for a space, which trim() cut off.
namespace on::ascii {

constexpr bool isspace(int c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
constexpr bool isdigit(int c) { return c >= '0' && c <= '9'; }
constexpr bool isupper(int c) { return c >= 'A' && c <= 'Z'; }
constexpr bool islower(int c) { return c >= 'a' && c <= 'z'; }
constexpr bool isalpha(int c) { return isupper(c) || islower(c); }
constexpr bool isalnum(int c) { return isalpha(c) || isdigit(c); }
constexpr bool isxdigit(int c) { return isdigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
constexpr int tolower(int c) { return isupper(c) ? c + ('a' - 'A') : c; }
constexpr int toupper(int c) { return islower(c) ? c - ('a' - 'A') : c; }

} // namespace on::ascii
