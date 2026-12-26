#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

// Initialized at boot, then accessed exclusively from the UI task. Slot IDs
// stay stable across edits and reboots. A zero ID means a new note.
namespace app::memo {
constexpr size_t kMaxBytes = 2000;
constexpr int kSlots = 128;

struct Note {
    uint32_t revision;
    uint32_t timestamp;  // zero if the RTC has not been set
    char text[kMaxBytes + 1];
};

bool init();
bool ready();
bool has_unavailable_notes();
const Note *get(int id);
struct Match {
    int id;
    size_t offset;  // byte position of the first match
};
std::vector<Match> search(std::string_view query);
enum class Result { Saved, Full, Error };
Result save(int id, const char *text, uint32_t timestamp);
bool remove(int id);
}  // namespace app::memo
