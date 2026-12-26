#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

namespace app {

constexpr uint32_t kAudioSampleRate = 16000;

// RAM-only mono 16 kHz PCM buffer. Shared between the audio worker, the ASR
// worker and the UI via std::shared_ptr so it stays alive across playback/ASR.
struct Recording {
    int16_t *pcm = nullptr;   // allocated from PSRAM with heap_caps_malloc
    size_t samples = 0;       // valid samples
    size_t capacity = 0;      // allocated samples
    uint32_t sample_rate = kAudioSampleRate;
    ~Recording();
    uint32_t duration_ms() const {
        return sample_rate ? static_cast<uint32_t>(samples * 1000ULL / sample_rate) : 0;
    }
};

enum class AudioState { Idle, Recording, Playing };

struct AudioStatus {
    AudioState state = AudioState::Idle;
    bool ready = false;
    uint32_t recorded_ms = 0;   // valid while recording / after finishing
    uint32_t position_ms = 0;   // playback position
    uint32_t total_ms = 0;      // playback length
    uint32_t revision = 0;      // bumped whenever notice changes
    std::string notice;
    uint32_t recording_id = 0;  // incremented when a recording is finalized
};

// A single worker task owns the ES8311/ES7210 codec session, so recording and
// playback never race on I2S clocks. UI calls are non-blocking.
class Audio {
public:
    bool init(int volume);
    void set_volume(int volume);
    uint32_t record_limit_seconds() const;
    bool start_record(uint32_t limit_s);
    bool stop_record();
    bool play(std::shared_ptr<Recording> rec);
    bool stop_playback();
    AudioStatus status();
    std::shared_ptr<Recording> take_recording();

private:
    bool send(struct Command *cmd);
    void publish(const AudioStatus &s, std::shared_ptr<Recording> finished = {});
    static void run(void *arg);

    QueueHandle_t queue_ = nullptr;
    std::mutex mutex_;
    AudioStatus status_;
    std::shared_ptr<Recording> finished_;
    std::atomic<int> requested_volume_{70};
};

extern Audio audio;

}  // namespace app
