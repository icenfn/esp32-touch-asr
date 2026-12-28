#include "asr.hpp"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/task.h"

#include <algorithm>
#include <cstdio>
#include <utility>
#include <vector>

namespace app {

Asr asr;

namespace {
constexpr const char *TAG = "asr";
constexpr uint32_t kTaskStackBytes = 24 * 1024;  // SDK requires at least 20 KiB
constexpr size_t kFrameSamples = 320;            // 20 ms at 16 kHz
constexpr size_t kMaxSegmentSamples = LINGASR_MAX_SAMPLES;
constexpr size_t kMinCutFrames = 360;            // 7.2 s: search start
constexpr size_t kMaxCutFrames = kMaxSegmentSamples / kFrameSamples;  // 400 (8.0 s)
constexpr size_t kMinSamples = kAudioSampleRate / 10;  // 0.1 s

struct Segment {
    size_t offset;
    size_t len;
};

size_t choose_split(const int16_t *pcm, size_t available) {
    // Pick the lowest-energy 20 ms frame boundary in the last 800 ms before
    // the hard 8 s limit so segments rarely cut a syllable in half.
    const size_t end_frames = std::min(kMaxCutFrames, available / kFrameSamples);
    size_t best_cut = std::min(kMaxSegmentSamples, available);
    uint64_t best_energy = UINT64_MAX;
    for (size_t frames = kMinCutFrames; frames <= end_frames; ++frames) {
        const size_t start = (frames - 1) * kFrameSamples;
        uint64_t energy = 0;
        for (size_t i = 0; i < kFrameSamples; ++i) {
            const int32_t v = pcm[start + i];
            energy += static_cast<uint64_t>(v * v);
        }
        if (energy < best_energy) {
            best_energy = energy;
            best_cut = frames * kFrameSamples;
        }
    }
    return best_cut;
}

std::vector<Segment> plan_segments(const std::shared_ptr<Recording> &rec) {
    std::vector<Segment> out;
    const size_t total = rec->samples;
    size_t offset = 0;
    while (total - offset > kMaxSegmentSamples) {
        const size_t cut = choose_split(rec->pcm + offset, total - offset);
        out.push_back({offset, cut});
        offset += cut;
    }
    if (offset < total) out.push_back({offset, total - offset});
    return out;
}

const char *transcribe_error(lingasr_status_t st) {
    switch (st) {
        case LINGASR_NO_MEMORY: return "识别时内存不足，请缩短录音后重试";
        case LINGASR_INVALID_ARG: return "录音数据无效";
        case LINGASR_INVALID_STATE: return "语音引擎未就绪";
        case LINGASR_MODEL_MISMATCH: return "语音模型与引擎版本不匹配";
        case LINGASR_INFERENCE_FAILED: return "识别失败，请重试";
        case LINGASR_BUSY: return "语音引擎正忙，请稍后重试";
        default: return "识别失败，请重试";
    }
}

}  // namespace

bool Asr::init() {
    sem_ = xSemaphoreCreateBinary();
    if (!sem_) return false;
    // A failed boot allocation can be retried by the worker after startup.
    ensure_engine();
    if (xTaskCreatePinnedToCore(run, "asr", kTaskStackBytes, this, 5, nullptr, 1) != pdPASS) {
        if (engine_) {
            lingasr_destroy(engine_);
            engine_ = nullptr;
        }
        vSemaphoreDelete(sem_);
        sem_ = nullptr;
        return false;
    }
    return true;
}

bool Asr::cancel_cb(void *userdata) {
    auto *self = static_cast<Asr *>(userdata);
    return self->requested_job_.load() != self->current_job_.load();
}

void Asr::submit(std::shared_ptr<Recording> rec) {
    if (!sem_) {
        std::lock_guard<std::mutex> lock(mu_);
        st_ = {};
        st_.state = AsrState::Error;
        st_.error = "语音任务启动失败";
        return;
    }
    const uint32_t id = job_counter_.fetch_add(1) + 1;
    // Update the pending recording and the requested id under the same lock so
    // the worker can never pair a new id with an old recording (or vice versa).
    {
        std::lock_guard<std::mutex> lock(mu_);
        requested_job_.store(id);
        pending_rec_ = std::move(rec);
        st_ = AsrStatus{};
        st_.state = AsrState::Working;
        st_.job_id = id;
    }
    xSemaphoreGive(sem_);
}

void Asr::cancel() {
    std::lock_guard<std::mutex> lock(mu_);
    requested_job_.store(0);
    pending_rec_.reset();
    st_ = {};
}

AsrStatus Asr::status() {
    std::lock_guard<std::mutex> lock(mu_);
    return st_;
}

lingasr_status_t Asr::ensure_engine() {
    if (engine_) return LINGASR_OK;
    constexpr uint32_t internal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    constexpr uint32_t psram = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    ESP_LOGI(TAG, "before create (free/largest): internal=%zu/%zu PSRAM=%zu/%zu",
             heap_caps_get_free_size(internal), heap_caps_get_largest_free_block(internal),
             heap_caps_get_free_size(psram), heap_caps_get_largest_free_block(psram));
    lingasr_engine_t *engine = nullptr;
    const auto st = lingasr_create_ex(nullptr, LINGASR_SINGLE_CORE, &engine);
    if (st != LINGASR_OK) {
        ESP_LOGE(TAG, "lingasr_create_ex failed: %d", static_cast<int>(st));
        return st;
    }
    engine_ = engine;
    lingasr_memory_t mem{};
    if (lingasr_get_memory(engine_, &mem) == LINGASR_OK) {
        ESP_LOGI(TAG, "engine ready: activation=%u workspace=%u decoder=%u pcm=%u",
                 static_cast<unsigned>(mem.activation_bytes),
                 static_cast<unsigned>(mem.workspace_bytes),
                 static_cast<unsigned>(mem.decoder_bytes),
                 static_cast<unsigned>(mem.pcm_bytes));
    }
    return LINGASR_OK;
}

void Asr::publish_done(uint32_t id, const std::string &text) {
    std::lock_guard<std::mutex> lock(mu_);
    if (requested_job_.load() != id) return;
    st_.state = AsrState::Done;
    st_.job_id = id;
    st_.text = text;
    st_.error.clear();
}

void Asr::publish_error(uint32_t id, const std::string &error) {
    std::lock_guard<std::mutex> lock(mu_);
    if (requested_job_.load() != id) return;
    st_.state = AsrState::Error;
    st_.job_id = id;
    st_.text.clear();
    st_.error = error;
}

void Asr::process(uint32_t id, const std::shared_ptr<Recording> &rec) {
    current_job_.store(id);
    if (requested_job_.load() != id) return;
    if (!rec || rec->samples == 0) {
        publish_error(id, "没有可识别的录音");
        return;
    }
    if (rec->samples < kMinSamples) {
        publish_error(id, "录音太短，请长按并说话");
        return;
    }
    const auto init_status = ensure_engine();
    if (init_status != LINGASR_OK) {
        char buf[96];
        if (init_status == LINGASR_NO_MEMORY) {
            std::snprintf(buf, sizeof(buf), "语音引擎内存不足，无法识别");
        } else if (init_status == LINGASR_MODEL_MISMATCH) {
            std::snprintf(buf, sizeof(buf), "语音模型与引擎版本不匹配");
        } else {
            std::snprintf(buf, sizeof(buf), "语音引擎初始化失败（错误码 %d）", static_cast<int>(init_status));
        }
        publish_error(id, buf);
        return;
    }
    if (requested_job_.load() != id) return;
    // Only add the optional core-0 worker after the display and audio are live.
    // The SDK keeps the single-core engine usable if the switch fails.
    if (!tried_dual_core_) {
        tried_dual_core_ = true;
        const auto status = lingasr_set_execution(engine_, LINGASR_DUAL_CORE);
        if (status != LINGASR_OK) {
            ESP_LOGW(TAG, "dual core unavailable (%d), using single core", static_cast<int>(status));
        }
    }

    const std::vector<Segment> segments = plan_segments(rec);
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (requested_job_.load() == id) {
            st_.segments_total = static_cast<int>(segments.size());
            st_.segments_done = 0;
        }
    }
    ESP_LOGI(TAG, "job %lu: %lu samples -> %u segment(s)",
             static_cast<unsigned long>(id), static_cast<unsigned long>(rec->samples),
             static_cast<unsigned>(segments.size()));

    std::string text;
    for (size_t i = 0; i < segments.size(); ++i) {
        if (requested_job_.load() != id) return;
        char out[1024] = {0};
        lingasr_request_t req{};
        req.pcm = rec->pcm + segments[i].offset;
        req.samples = segments[i].len;
        req.window_ms = 0;
        req.cancelled = &Asr::cancel_cb;
        req.userdata = this;
        lingasr_result_t metrics{};
        const int64_t t0 = esp_timer_get_time();
        const lingasr_status_t st = lingasr_transcribe(engine_, &req, out, sizeof(out), &metrics);
        ESP_LOGI(TAG, "segment %u/%u: %u samples, status=%d, %lld ms",
                 static_cast<unsigned>(i + 1), static_cast<unsigned>(segments.size()),
                 static_cast<unsigned>(segments[i].len), static_cast<int>(st),
                 static_cast<long long>((esp_timer_get_time() - t0) / 1000));
        if (st == LINGASR_CANCELLED) return;
        if (st != LINGASR_OK) {
            if (requested_job_.load() != id) return;
            char buf[96];
            std::snprintf(buf, sizeof(buf), "%s（错误码 %d）", transcribe_error(st),
                          static_cast<int>(st));
            publish_error(id, buf);
            return;
        }
        text += out;
        {
            std::lock_guard<std::mutex> lock(mu_);
            if (requested_job_.load() == id) st_.segments_done = static_cast<int>(i + 1);
        }
    }
    if (requested_job_.load() != id) return;
    publish_done(id, text);
}

void Asr::run(void *arg) {
    auto *self = static_cast<Asr *>(arg);
    for (;;) {
        if (xSemaphoreTake(self->sem_, portMAX_DELAY) != pdTRUE) continue;
        uint32_t id;
        std::shared_ptr<Recording> rec;
        {
            std::lock_guard<std::mutex> lock(self->mu_);
            id = self->requested_job_.load();
            rec = std::move(self->pending_rec_);
        }
        if (rec) self->process(id, rec);
    }
}

}  // namespace app
