#include "audio.hpp"

#include "bsp_board_extra.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/task.h"

#include <algorithm>
#include <utility>

namespace app {

Recording::~Recording() {
    if (pcm) {
        heap_caps_free(pcm);
        pcm = nullptr;
    }
}

Audio audio;

namespace {
constexpr const char *TAG = "audio";
constexpr size_t kReserveForAsrBytes = 768 * 1024;
constexpr size_t kBytesPerSecond = kAudioSampleRate * sizeof(int16_t);
constexpr uint32_t kMaxRecordSeconds = 30;
constexpr size_t kFramesPerRead = 320;  // 20 ms at 16 kHz
}  // namespace

struct Command {
    enum class Op { StartRecord, StopRecord, Play, StopPlayback };
    Op op;
    uint32_t limit_s = 0;
    std::shared_ptr<Recording> rec;
};

namespace {

class Engine {
public:
    AudioStatus s;
    int volume = 70;

    std::shared_ptr<Recording> rec;
    size_t write_pos = 0;
    std::shared_ptr<Recording> finished;

    std::shared_ptr<Recording> play_rec;
    size_t play_pos = 0;

private:
    bool session_held_ = false;
    bsp_extra_audio_owner_t session_owner_ = BSP_EXTRA_AUDIO_OWNER_NONE;

public:
    void message(const std::string &text) {
        s.notice = text;
        ++s.revision;
    }

    void release_session() {
        if (session_held_) {
            (void)bsp_extra_audio_session_release(session_owner_);
            session_held_ = false;
            session_owner_ = BSP_EXTRA_AUDIO_OWNER_NONE;
        }
    }

    bool acquire_session(bsp_extra_audio_owner_t owner) {
        if (bsp_extra_audio_session_acquire(owner) != ESP_OK) return false;
        session_held_ = true;
        session_owner_ = owner;
        return true;
    }

    void start_record(uint32_t limit_s) {
        if (!s.ready) {
            message("音频尚未就绪");
            return;
        }
        if (s.state != AudioState::Idle) {
            message("请先停止当前音频");
            return;
        }
        limit_s = std::clamp<uint32_t>(limit_s, 1, kMaxRecordSeconds);
        const size_t cap = static_cast<size_t>(limit_s) * kAudioSampleRate;
        auto *pcm = static_cast<int16_t *>(
            heap_caps_malloc(cap * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (!pcm) {
            message("内存不足，无法开始录音");
            return;
        }
        if (!acquire_session(BSP_EXTRA_AUDIO_OWNER_RECORDER)) {
            heap_caps_free(pcm);
            message("音频通道忙，请稍后再试");
            return;
        }
        esp_err_t err = bsp_extra_codec_set_voice_fs(
            kAudioSampleRate, 16, 4, BSP_EXTRA_ES7210_TDM_ALL_SLOTS_MASK,
            BSP_EXTRA_ES7210_PHYSICAL_FRONT_MIC_MASK);
        if (err == ESP_OK) err = bsp_extra_codec_mute_set(true);
        if (err != ESP_OK) {
            (void)bsp_extra_codec_dev_stop();
            release_session();
            heap_caps_free(pcm);
            message("麦克风初始化失败");
            return;
        }

        auto r = std::make_shared<Recording>();
        r->pcm = pcm;
        r->capacity = cap;
        r->samples = 0;
        rec = r;
        write_pos = 0;
        s.state = AudioState::Recording;
        s.recorded_ms = 0;
        s.position_ms = 0;
        s.total_ms = 0;
        ESP_LOGI(TAG, "recording started, limit=%lus", static_cast<unsigned long>(limit_s));
    }

    void finish_record() {
        if (s.state != AudioState::Recording) return;
        finished = std::move(rec);
        if (finished) finished->samples = write_pos;
        (void)bsp_extra_codec_dev_stop();
        release_session();
        write_pos = 0;
        s.state = AudioState::Idle;
        if (finished) {
            s.recorded_ms = finished->duration_ms();
            s.total_ms = finished->duration_ms();
        } else {
            s.recorded_ms = 0;
            s.total_ms = 0;
        }
        ++s.recording_id;
        ESP_LOGI(TAG, "recording finished: %lu samples",
                 static_cast<unsigned long>(finished ? finished->samples : 0));
    }

    void record_step() {
        if (s.state != AudioState::Recording || !rec) return;
        int16_t raw[kFramesPerRead * 4];
        size_t bytes = 0;
        if (bsp_extra_i2s_read(raw, sizeof(raw), &bytes, 200) != ESP_OK || bytes < 8) {
            message("麦克风读取失败");
            finish_record();
            return;
        }
        size_t frames = std::min(bytes >> 3, kFramesPerRead);
        auto &r = *rec;
        // ES7210 TDM order: MIC1, echo reference, MIC2, unused. Mix the two
        // physical front microphones and ignore the reference channel.
        for (size_t i = 0; i < frames; ++i) {
            const int32_t mixed = (static_cast<int32_t>(raw[i * 4]) +
                                   static_cast<int32_t>(raw[i * 4 + 2])) / 2;
            if (write_pos < r.capacity) r.pcm[write_pos++] = static_cast<int16_t>(mixed);
        }
        s.recorded_ms = static_cast<uint32_t>(write_pos * 1000 / kAudioSampleRate);
        if (write_pos >= r.capacity) finish_record();
    }

    void start_play(const std::shared_ptr<Recording> &r) {
        if (!s.ready) {
            message("音频尚未就绪");
            return;
        }
        if (!r || !r->pcm || r->samples == 0 || r->sample_rate == 0) {
            message("没有可回放的录音");
            return;
        }
        if (s.state == AudioState::Recording) {
            message("正在录音，无法回放");
            return;
        }
        if (s.state == AudioState::Playing) finish_play(false);
        if (!acquire_session(BSP_EXTRA_AUDIO_OWNER_PLAYBACK)) {
            message("音频通道忙，请稍后再试");
            return;
        }
        esp_err_t err = bsp_extra_codec_set_fs(r->sample_rate, 16, I2S_SLOT_MODE_STEREO);
        if (err == ESP_OK) err = bsp_extra_codec_volume_set(volume, nullptr);
        if (err == ESP_OK) err = bsp_extra_codec_mute_set(false);
        if (err != ESP_OK) {
            (void)bsp_extra_codec_dev_stop();
            release_session();
            message("回放初始化失败");
            return;
        }
        play_rec = r;
        play_pos = 0;
        s.state = AudioState::Playing;
        s.position_ms = 0;
        s.total_ms = r->duration_ms();
    }

    void finish_play(bool natural) {
        if (s.state != AudioState::Playing) return;
        (void)bsp_extra_codec_mute_set(true);
        (void)bsp_extra_codec_dev_stop();
        release_session();
        play_rec.reset();
        play_pos = 0;
        s.state = AudioState::Idle;
        s.position_ms = 0;
        if (!natural) s.total_ms = 0;
    }

    void play_step() {
        if (s.state != AudioState::Playing || !play_rec) return;
        if (play_pos >= play_rec->samples) {
            finish_play(true);
            return;
        }
        constexpr size_t kChunk = 320;
        const size_t n = std::min(kChunk, play_rec->samples - play_pos);
        int16_t stereo[kChunk * 2];
        const int16_t *src = play_rec->pcm + play_pos;
        for (size_t i = 0; i < n; ++i) {
            stereo[i * 2] = src[i];
            stereo[i * 2 + 1] = src[i];
        }
        if (bsp_extra_i2s_write(stereo, n * 4, nullptr, 500) != ESP_OK) {
            message("音频输出失败");
            finish_play(false);
            return;
        }
        play_pos += n;
        s.position_ms = static_cast<uint32_t>(play_pos * 1000 / play_rec->sample_rate);
        if (play_pos >= play_rec->samples) finish_play(true);
    }
};

}  // namespace

bool Audio::send(Command *cmd) {
    if (!cmd) return false;
    if (!queue_ || xQueueSend(queue_, &cmd, 0) != pdTRUE) {
        delete cmd;
        return false;
    }
    return true;
}

bool Audio::init(int volume) {
    requested_volume_.store(std::clamp(volume, 0, 100));
    queue_ = xQueueCreate(8, sizeof(Command *));
    if (!queue_) return false;
    if (xTaskCreatePinnedToCore(run, "audio", 6144, this, 5, nullptr, 0) != pdPASS) {
        vQueueDelete(queue_);
        queue_ = nullptr;
        return false;
    }
    return true;
}

void Audio::set_volume(int volume) {
    requested_volume_.store(std::clamp(volume, 0, 100));
}

uint32_t Audio::record_limit_seconds() const {
    const size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (largest < kReserveForAsrBytes + kBytesPerSecond) return 0;
    size_t seconds = (largest - kReserveForAsrBytes) / kBytesPerSecond;
    if (seconds > kMaxRecordSeconds) seconds = kMaxRecordSeconds;
    return static_cast<uint32_t>(seconds);
}

bool Audio::start_record(uint32_t limit_s) {
    auto *c = new Command();
    c->op = Command::Op::StartRecord;
    c->limit_s = limit_s;
    return send(c);
}

bool Audio::stop_record() {
    auto *c = new Command();
    c->op = Command::Op::StopRecord;
    return send(c);
}

bool Audio::play(std::shared_ptr<Recording> rec) {
    auto *c = new Command();
    c->op = Command::Op::Play;
    c->rec = std::move(rec);
    return send(c);
}

bool Audio::stop_playback() {
    auto *c = new Command();
    c->op = Command::Op::StopPlayback;
    return send(c);
}

AudioStatus Audio::status() {
    std::lock_guard<std::mutex> lock(mutex_);
    return status_;
}

std::shared_ptr<Recording> Audio::take_recording() {
    std::lock_guard<std::mutex> lock(mutex_);
    return std::move(finished_);
}

void Audio::publish(const AudioStatus &s, std::shared_ptr<Recording> finished) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (s.recording_id != status_.recording_id) finished_ = std::move(finished);
    status_ = s;
}

void Audio::run(void *arg) {
    auto *self = static_cast<Audio *>(arg);
    Engine e;
    e.volume = self->requested_volume_.load();
    e.s.ready = bsp_extra_codec_init() == ESP_OK;
    if (!e.s.ready) {
        ESP_LOGE(TAG, "codec init failed");
        e.message("音频初始化失败");
    } else {
        ESP_LOGI(TAG, "audio ready");
    }

    self->publish(e.s);
    while (true) {
        Command *cmd = nullptr;
        const TickType_t wait = e.s.state == AudioState::Idle ? portMAX_DELAY : 0;
        if (xQueueReceive(self->queue_, &cmd, wait) == pdTRUE && cmd) {
            if (cmd->op == Command::Op::Play) e.volume = self->requested_volume_.load();
            switch (cmd->op) {
                case Command::Op::StartRecord:
                    e.start_record(cmd->limit_s);
                    break;
                case Command::Op::StopRecord:
                    if (e.s.state == AudioState::Recording) e.finish_record();
                    break;
                case Command::Op::Play:
                    e.start_play(cmd->rec);
                    break;
                case Command::Op::StopPlayback:
                    if (e.s.state == AudioState::Playing) e.finish_play(false);
                    break;
            }
            delete cmd;
        }

        const int requested = self->requested_volume_.load();
        if (requested != e.volume) {
            e.volume = requested;
            if (e.s.state == AudioState::Playing) {
                (void)bsp_extra_codec_volume_set(e.volume, nullptr);
            }
        }

        if (e.s.state == AudioState::Recording) {
            e.record_step();
        } else if (e.s.state == AudioState::Playing) {
            e.play_step();
        }
        self->publish(e.s, std::move(e.finished));
    }
}

}  // namespace app
