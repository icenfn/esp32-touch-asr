#include "memo.hpp"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "nvs.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace app::memo {
namespace {
constexpr char kPartition[] = "memo";
constexpr size_t kHeader = offsetof(Note, text);
static_assert(kHeader == 8);
nvs_handle_t handle = 0;
Note *notes[kSlots + 1]{};
bool unavailable[kSlots + 1]{};
uint32_t revision = 0;

Note *allocate() {
    return static_cast<Note *>(heap_caps_malloc(sizeof(Note), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
}

bool load(int id) {
    char key[12];
    std::snprintf(key, sizeof(key), "m%d", id);
    size_t len = 0;
    esp_err_t err = nvs_get_blob(handle, key, nullptr, &len);
    if (err == ESP_ERR_NVS_NOT_FOUND) return true;
    if (err != ESP_OK || len <= kHeader + 1 || len > kHeader + kMaxBytes + 1) return false;
    auto *n = allocate();
    if (!n || nvs_get_blob(handle, key, n, &len) != ESP_OK ||
        std::memchr(n->text, 0, len - kHeader) != n->text + (len - kHeader - 1)) {
        heap_caps_free(n);
        return false;
    }
    notes[id] = n;
    revision = std::max(revision, n->revision);
    return true;
}

char fold(char c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; }
}  // namespace

bool init() {
    // Never erase on error. In particular, the settings store's factory reset
    // policy must not apply to user-authored content.
    if (nvs_flash_init_partition(kPartition) != ESP_OK ||
        nvs_open_from_partition(kPartition, "notes", NVS_READWRITE, &handle) != ESP_OK) return false;
    for (int id = 1; id <= kSlots; ++id) {
        if (load(id)) continue;
        ESP_LOGE("memo", "could not load slot %d", id);
        unavailable[id] = true;  // Never recycle an unreadable slot.
    }
    return true;
}

bool ready() { return handle != 0; }

bool has_unavailable_notes() {
    return std::any_of(unavailable + 1, unavailable + kSlots + 1, [](bool v) { return v; });
}

const Note *get(int id) { return id > 0 && id <= kSlots ? notes[id] : nullptr; }

std::vector<Match> search(std::string_view query) {
    std::vector<Match> hits;
    for (int id = 1; id <= kSlots; ++id) {
        if (!notes[id]) continue;
        if (query.empty()) {
            hits.push_back({id, 0});
            continue;
        }
        const std::string_view body(notes[id]->text);
        const auto it = std::search(body.begin(), body.end(), query.begin(), query.end(),
                                    [](char a, char b) { return fold(a) == fold(b); });
        if (it != body.end()) hits.push_back({id, static_cast<size_t>(it - body.begin())});
    }
    // A clock adjustment should never bury a newly written note.
    std::sort(hits.begin(), hits.end(), [](Match a, Match b) {
        return notes[a.id]->revision > notes[b.id]->revision;
    });
    return hits;
}

Result save(int id, const char *text, uint32_t timestamp) {
    if (!ready() || !text || !*text || (id && !get(id))) return Result::Error;
    const size_t len = std::strlen(text);
    if (len > kMaxBytes) return Result::Error;
    if (!id) {
        for (id = 1; id <= kSlots && (notes[id] || unavailable[id]); ++id) {}
        if (id > kSlots) return Result::Full;
    } else if (std::strcmp(text, notes[id]->text) == 0) {
        return Result::Saved;
    }
    auto *next = allocate();
    if (!next) return Result::Error;
    next->revision = revision + 1;
    next->timestamp = timestamp;
    std::memcpy(next->text, text, len + 1);
    char key[12];
    std::snprintf(key, sizeof(key), "m%d", id);
    // Keep ordering, RTC time and body in one NVS value, with no separate index.
    auto err = nvs_set_blob(handle, key, next, kHeader + len + 1);
    if (err == ESP_OK) err = nvs_commit(handle);
    if (err != ESP_OK) {
        heap_caps_free(next);
        return err == ESP_ERR_NVS_NOT_ENOUGH_SPACE ? Result::Full : Result::Error;
    }
    heap_caps_free(notes[id]);
    notes[id] = next;
    revision = next->revision;
    return Result::Saved;
}

bool remove(int id) {
    if (!ready() || !get(id)) return false;
    char key[12];
    std::snprintf(key, sizeof(key), "m%d", id);
    if (nvs_erase_key(handle, key) != ESP_OK || nvs_commit(handle) != ESP_OK) return false;
    heap_caps_free(notes[id]);
    notes[id] = nullptr;
    return true;
}
}  // namespace app::memo
