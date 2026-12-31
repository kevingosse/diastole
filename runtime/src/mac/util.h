// Small helpers for Cocoa.
#pragma once

#import <Foundation/Foundation.h>

#include <string>
#include <string_view>

namespace dia::mac {

// Broken UTF-8 becomes an empty text.
inline NSString* to_ns(std::string_view utf8) {
  return [[NSString alloc] initWithBytes:utf8.data() length:utf8.size() encoding:NSUTF8StringEncoding] ?: @"";
}

// Half characters become something harmless.
inline std::string to_utf8(NSString* text) {
  NSData* const data = [text dataUsingEncoding:NSUTF8StringEncoding allowLossyConversion:YES];
  return data ? std::string(static_cast<const char*>(data.bytes), data.length) : std::string();
}

}  // namespace dia::mac
