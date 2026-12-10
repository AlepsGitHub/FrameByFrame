// FrameByFrame - app languages. UI text is written in English; tr() swaps in the chosen language when a translation exists.
#pragma once
#include <string>
#include <vector>

namespace i18n {

struct Language { std::string code, name; };
// Languages found in assets/lang (English is always first).
std::vector<Language> available(const std::string& langDir);
// Load a language ("en" = none). Returns false if the file is missing.
bool load(const std::string& langDir, const std::string& code);
const std::string& current();

// Translate a UI string. Keeps a leading icon and a trailing "##id" untouched.
// Returns the input pointer itself when there is no translation.
const char* tr(const char* en);
std::string trs(const std::string& en);
// Tooltips: "Title|Description" - translates the whole thing, or just the title.
std::string trTip(const char* text);

}  // namespace i18n
