#pragma once

#include <cstddef>

namespace app::ime_dict {

struct Entry {
    const char *key;    // toneless lowercase pinyin or T9 digits, sorted
    const char *words;   // space separated UTF-8 candidate words
};

extern const Entry kEntries[];
extern const size_t kEntryCount;

}  // namespace app::ime_dict
