// SHA-256, for package ids. Small and portable; speed doesn't matter here.
#pragma once

#include <string>
#include <string_view>

namespace dia {

// 64 lowercase hex digits.
std::string sha256_hex(std::string_view bytes);

}  // namespace dia
