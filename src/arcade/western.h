// Texts in Japanese files. The player's letters are those of the West, so only what can be written with them is kept.
#pragma once
#include <string>

namespace ar {
// Letters, digits and signs, also in their wide form, from Shift JIS or UTF-8. Empty when that is not most of the text.
std::string western(const std::string&, bool utf8);
}
