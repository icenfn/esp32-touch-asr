#pragma once

#include "audio.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "lingasr.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

namespace app {

enum class AsrState { Idle, Working, Done, Error };

struct AsrStatus {
    AsrState state = AsrState::Idle;
    uint32_t job_id = 0;
    std::string text;
    std::string error;
    int segments_done = 0;
    int segments_total = 0;
};

// Owns the single LingASR engine on a dedicated core-1 task (>= 20 KiB stack
// as required by the SDK). Long recordings are segmented at low-energy points
// of at most 8 seconds and the per-segment transcripts are concatenated.
class Asr {
public:
    bool init();
    uint32_t submit(std::shared_ptr<Recording> rec);
    void cancel();
    AsrStatus status();

private:
    static void run(void *arg);
    static bool cancel_cb(void *userdata);
    bool ensure_engine();
    void process(uint32_t id, const std::shared_ptr<Recording> &rec);
    void publish_done(uint32_t id, const std::string &text);
    void publish_error(uint32_t id, const std::string &error);

    SemaphoreHandle_t sem_ = nullptr;
    std::mutex mu_;
    AsrStatus st_;
    std::shared_ptr<Recording> pending_rec_;
    std::atomic<uint32_t> requested_job_{0};
    std::atomic<uint32_t> current_job_{0};
    std::atomic<uint32_t> job_counter_{0};
    uint32_t last_handled_id_ = 0;
    lingasr_engine_t *engine_ = nullptr;
    int engine_error_ = 0;
};

extern Asr asr;

}  // namespace app
