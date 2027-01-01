#pragma once

#include "guest_memory.hpp"
#include "character_customization.hpp"
#include "pause_menu.hpp"
#include "pixel_filter.hpp"
#include "video_capture.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <string>
#include <string_view>
#include <memory>
#include <optional>
#include <iostream>
#include <vector>
#include <stdexcept>

class BootWindow {
    struct Session {
        Session() {
            if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) throw std::runtime_error(SDL_GetError());
        }
        ~Session() { SDL_Quit(); }
    } session_;
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window_{nullptr, SDL_DestroyWindow};
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer_{nullptr, SDL_DestroyRenderer};
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> texture_{nullptr, SDL_DestroyTexture};
    using Gamepad = std::unique_ptr<SDL_Gamepad, decltype(&SDL_CloseGamepad)>;
    struct ConnectedGamepad { SDL_JoystickID id; Gamepad handle; };
    std::vector<ConnectedGamepad> gamepads_;
    std::unique_ptr<SDL_AudioStream, decltype(&SDL_DestroyAudioStream)> audio_{nullptr, SDL_DestroyAudioStream};
    std::uint16_t held_keys_{};
    bool restart_requested_{};
    int pause_layout_width_ = 480;
    inline static int volume_ = 100;
    std::array<SDL_GamepadButton, 10> pad_buttons_{
        SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_BACK,
        SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_LEFT,
        SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN,
        SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER
    };
    std::array<SDL_Scancode, 10> keys_{
        SDL_SCANCODE_Z, SDL_SCANCODE_X, SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_RETURN,
        SDL_SCANCODE_RIGHT, SDL_SCANCODE_LEFT, SDL_SCANCODE_UP, SDL_SCANCODE_DOWN,
        SDL_SCANCODE_S, SDL_SCANCODE_A
    };

    template<class Code, class Validator>
    static void load_bindings(const char* name, std::array<Code, 10>& bindings, Validator valid) {
        const char* setting = SDL_getenv(name);
        if (!setting) return;
        auto decoded = bindings;
        std::string_view remaining(setting);
        for (std::size_t i = 0; i < decoded.size(); ++i) {
            const auto comma = remaining.find(',');
            const bool last = i == decoded.size() - 1;
            if (last != (comma == std::string_view::npos)) return;
            const auto field = remaining.substr(0, comma);
            int value{};
            const auto result = std::from_chars(field.data(), field.data() + field.size(), value);
            if (result.ec != std::errc{} || result.ptr != field.data() + field.size() || !valid(value)) return;
            decoded[i] = static_cast<Code>(value);
            if (!last) remaining.remove_prefix(comma + 1);
        }
        bindings = decoded;
    }

    void add_gamepad(SDL_JoystickID id) {
        if (std::any_of(gamepads_.begin(), gamepads_.end(),
                        [id](const auto& pad) { return pad.id == id; })) return;
        Gamepad pad(SDL_OpenGamepad(id), SDL_CloseGamepad);
        if (pad) gamepads_.push_back({id, std::move(pad)});
    }

    std::uint16_t gamepad_keys() const {
        std::uint16_t keys = 0;
        constexpr int deadzone = 16000;
        for (const auto& pad : gamepads_) {
            for (unsigned i = 0; i < pad_buttons_.size(); ++i) {
                if (pad_buttons_[i] != SDL_GAMEPAD_BUTTON_INVALID && SDL_GetGamepadButton(pad.handle.get(), pad_buttons_[i])) keys |= 1u << i;
            }
            const int x = SDL_GetGamepadAxis(pad.handle.get(), SDL_GAMEPAD_AXIS_LEFTX);
            const int y = SDL_GetGamepadAxis(pad.handle.get(), SDL_GAMEPAD_AXIS_LEFTY);
            if (x > deadzone) keys |= 1u << 4u;
            if (x < -deadzone) keys |= 1u << 5u;
            if (y < -deadzone) keys |= 1u << 6u;
            if (y > deadzone) keys |= 1u << 7u;
        }
        return keys;
    }

    struct FrameStats {
        Uint64 last_start{}, last_end{};
        Uint64 interval{}, guest{}, compose{}, present{}, pacing{}, worst{};
        std::array<Uint64, 120> intervals{};
        unsigned frames{}, over_20ms{}, over_25ms{};

        void record(Uint64 start, Uint64 guest_time, Uint64 cpu_video, Uint64 sdl_video,
                    Uint64 pacing_time) {
            if (last_start != 0) {
                const auto frame = start - last_start;
                intervals[frames] = frame;
                interval += frame;
                guest += guest_time;
                compose += cpu_video;
                present += sdl_video;
                pacing += pacing_time;
                worst = std::max(worst, frame);
                over_20ms += frame >= 20000000u;
                over_25ms += frame >= 25000000u;
                ++frames;
            }
            last_start = start;
            last_end = SDL_GetTicksNS();
            if (frames < 120u) return;
            auto ordered = intervals;
            std::sort(ordered.begin(), ordered.end());
            const auto ms = [this](Uint64 ns) { return double(ns) / (1000000.0 * frames); };
            std::cout << "Video: " << 1000.0 / ms(interval) << " FPS; avg ms/frame"
                      << " guest=" << ms(guest) << " compose=" << ms(compose)
                      << " SDL=" << ms(present) << " pacing=" << ms(pacing)
                      << " work=" << ms(guest + compose + present)
                      << "; frame p95=" << double(ordered[113]) / 1000000.0
                      << " p99=" << double(ordered[118]) / 1000000.0
                      << " worst=" << double(worst) / 1000000.0
                      << " ms; over20=" << std::dec << over_20ms << " over25=" << over_25ms
                      << std::endl;
            interval = guest = compose = present = pacing = worst = 0;
            frames = over_20ms = over_25ms = 0;
        }
    } stats_;
    bool log_video_{};

    static constexpr unsigned frame_width = mq3::cpu::GuestMemory::kScreenWidth;
    static constexpr unsigned frame_height = mq3::cpu::GuestMemory::kScreenHeight;
    using Pixels = VideoCapture::Pixels;
    std::unique_ptr<VideoCapture> video_capture_;
    std::optional<mq3::cpu::CharacterCustomization> character_customization_;
    int filter_scale_ = 1;
    std::vector<std::uint32_t> filter_intermediate_;
    std::vector<std::uint32_t> filter_output_;

public:
    explicit BootWindow(bool enable_audio = false) : log_video_(enable_audio) {
        if (log_video_) video_capture_ = std::make_unique<VideoCapture>();
        if (const char* path = SDL_getenv("MQ3_CHARACTER_PROFILE"); path && *path)
            character_customization_ = mq3::cpu::CharacterCustomization::load(path);
        load_bindings("MQ3_KEY_BINDINGS", keys_, [](int key) {
            return key >= SDL_SCANCODE_UNKNOWN && key < SDL_SCANCODE_COUNT &&
                   key != SDL_SCANCODE_ESCAPE;
        });
        load_bindings("MQ3_PAD_BINDINGS", pad_buttons_, [](int button) {
            return button >= SDL_GAMEPAD_BUTTON_INVALID && button < SDL_GAMEPAD_BUTTON_COUNT;
        });
        const auto* setting = SDL_getenv("MQ3_WINDOW_MODE");
        const std::string_view mode = setting ? setting : "";
        const int scale = mode == "2" ? 2 : 1;
        const bool borderless = mode == "fullscreen";
        const char* filter_setting = SDL_getenv("MQ3_ANTIALIASING");
        const std::string_view filter = filter_setting ? filter_setting : "";
        filter_scale_ = filter == "4" ? 4 : filter == "2" ? 2 : 1;
        if (filter_scale_ >= 2) {
            filter_output_.resize(frame_width * frame_height * filter_scale_ * filter_scale_);
            if (filter_scale_ == 4) filter_intermediate_.resize(frame_width * frame_height * 4);
        }
        pause_layout_width_ = borderless ? 960 : scale == 2 ? 720 : 480;
        auto* window = SDL_CreateWindow("MagicalQuest3-Recomp", 720 * scale, 480 * scale,
                                        borderless ? SDL_WINDOW_BORDERLESS : SDL_WINDOW_RESIZABLE);
        if (!window) throw std::runtime_error(SDL_GetError());
        window_.reset(window);
        if (const char* path = SDL_getenv("MQ3_WINDOW_ICON"); path && *path) {
            std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> icon(SDL_LoadBMP(path), SDL_DestroySurface);
            if (!icon || !SDL_SetWindowIcon(window, icon.get()))
                std::cerr << "Window icon: " << SDL_GetError() << '\n';
        }
        if (borderless) {
            SDL_Rect display{};
            if (!SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(window), &display)) {
                throw std::runtime_error(std::string("Borderless desktop window: ") + SDL_GetError());
            }
#ifdef _WIN32
            // Leave a pixel uncovered so the window does not exactly cover the display.
            display.w = std::max(1, display.w - 1);
            display.h = std::max(1, display.h - 1);
#endif
            if (!SDL_SetWindowPosition(window, display.x, display.y) ||
                !SDL_SetWindowSize(window, display.w, display.h) || !SDL_SyncWindow(window)) {
                throw std::runtime_error(std::string("Borderless desktop window: ") + SDL_GetError());
            }
            std::cout << "Window: borderless desktop window " << std::dec << display.w << 'x' << display.h << std::endl;
        }
        auto* renderer = SDL_CreateRenderer(window, nullptr);
        if (!renderer) throw std::runtime_error(std::string("SDL renderer initialization: ") + SDL_GetError());
        renderer_.reset(renderer);
        if (log_video_) {
            const char* driver = SDL_GetRendererName(renderer);
            std::cout << "SDL renderer: " << (driver ? driver : "unknown") << std::endl;
        }
        texture_.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                         SDL_TEXTUREACCESS_STREAMING, 240 * filter_scale_, 160 * filter_scale_));
        if (!texture_ || !SDL_SetTextureScaleMode(texture_.get(), SDL_SCALEMODE_NEAREST) ||
            !SDL_SetRenderLogicalPresentation(renderer, 240, 160, SDL_LOGICAL_PRESENTATION_LETTERBOX))
            throw std::runtime_error(SDL_GetError());
        if (enable_audio && SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, mq3::cpu::GuestMemory::kAudioRate};
            audio_.reset(SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr));
            if (audio_) {
                SDL_SetAudioStreamGain(audio_.get(), float(volume_) / 100.0f);
                if (!SDL_ResumeAudioStreamDevice(audio_.get())) audio_.reset();
            }
        }
        if (enable_audio && !audio_) std::cerr << "SDL audio unavailable: " << SDL_GetError() << '\n';
    }

    Uint64 guest_time_before_wait(Uint64 now) const {
        return stats_.last_end == 0 ? 0 : now - stats_.last_end;
    }

    bool restart_requested() const noexcept { return restart_requested_; }

    bool update(mq3::cpu::GuestMemory& memory, Uint64 guest_time = 0,
                Uint64 pacing_time = 0) {
        const auto start = log_video_ ? SDL_GetTicksNS() : 0u;
        std::uint16_t pad_taps = 0;
        const auto window_id = SDL_GetWindowID(window_.get());
        std::uint16_t pressed_this_update = 0;
        bool pause_requested = false, capture_requested = false;
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT ||
                (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && event.window.windowID == window_id))
                return false;
            if (event.type == SDL_EVENT_GAMEPAD_ADDED || event.type == SDL_EVENT_GAMEPAD_REMAPPED) {
                add_gamepad(event.gdevice.which);
            } else if (event.type == SDL_EVENT_GAMEPAD_REMOVED) {
                const auto id = event.gdevice.which;
                std::erase_if(gamepads_, [id](const auto& pad) { return pad.id == id; });
                pad_taps = 0;
            } else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                for (unsigned i = 0; i < pad_buttons_.size(); ++i) {
                    if (event.gbutton.button == pad_buttons_[i]) pad_taps |= 1u << i;
                }
            }
            if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST && event.window.windowID == window_id) {
                held_keys_ = pressed_this_update = 0;
            }
            if ((event.type != SDL_EVENT_KEY_DOWN && event.type != SDL_EVENT_KEY_UP) ||
                event.key.windowID != window_id) continue;
            if (video_capture_ && event.key.scancode == SDL_SCANCODE_F8) {
                capture_requested |= event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat;
                continue;
            }
            if (event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_ESCAPE) {
                if (!event.key.repeat) {
                    pause_requested = true;
                    break; // Subsequent events belong to the pause menu.
                }
                continue;
            }
            for (unsigned i = 0; i < keys_.size(); ++i) {
                if (keys_[i] == SDL_SCANCODE_UNKNOWN || event.key.scancode != keys_[i]) continue;
                const auto bit = static_cast<std::uint16_t>(1u << i);
                if (event.type == SDL_EVENT_KEY_DOWN) {
                    held_keys_ |= bit;
                    pressed_this_update |= bit;
                } else {
                    held_keys_ &= static_cast<std::uint16_t>(~bit);
                }
            }
        }
        memory.set_pressed_keys(pause_requested ? 0 : held_keys_ | pressed_this_update | gamepad_keys() | pad_taps);

        const auto samples = memory.audio_samples();
        if (!pause_requested && audio_ && !samples.empty() &&
            SDL_GetAudioStreamQueued(audio_.get()) < mq3::cpu::GuestMemory::kAudioRate * 4 / 8) {
            if (!SDL_PutAudioStreamData(audio_.get(), samples.data(), static_cast<int>(samples.size_bytes()))) {
                std::cerr << "SDL audio stream stopped: " << SDL_GetError() << '\n';
                audio_.reset();
            }
        }
        memory.clear_audio_samples();
        const auto compose_start = log_video_ ? SDL_GetTicksNS() : 0u;
        const auto frame = memory.render_frame(character_customization_ ? &*character_customization_ : nullptr);
        Pixels pixels;
        const auto expand = [](unsigned color) { return (color << 3u) | (color >> 2u); };
        for (std::size_t i = 0; i < frame.size(); ++i) {
            const unsigned color = frame[i];
            pixels[i] = 0xFF000000u | (expand(color & 31u) << 16u) |
                        (expand((color >> 5u) & 31u) << 8u) | expand((color >> 10u) & 31u);
        }
        if (video_capture_) {
            video_capture_->record(memory, pixels);
            if (capture_requested) video_capture_->save();
        }
        const std::uint32_t* display_pixels = pixels.data();
        if (filter_scale_ == 2) {
            mq3::video::scale2x(pixels, 240, 160, filter_output_);
            display_pixels = filter_output_.data();
        } else if (filter_scale_ == 4) {
            mq3::video::scale2x(pixels, 240, 160, filter_intermediate_);
            mq3::video::scale2x(filter_intermediate_, 480, 320, filter_output_);
            display_pixels = filter_output_.data();
        }
        const auto present_start = log_video_ ? SDL_GetTicksNS() : 0u;
        if (!SDL_UpdateTexture(texture_.get(), nullptr, display_pixels, 240 * filter_scale_ * 4) ||
            !SDL_SetRenderDrawColor(renderer_.get(), 0, 0, 0, 255) ||
            !SDL_RenderClear(renderer_.get()) ||
            !SDL_RenderTexture(renderer_.get(), texture_.get(), nullptr, nullptr) ||
            !SDL_RenderPresent(renderer_.get()))
            throw std::runtime_error(SDL_GetError());
        if (pause_requested) {
            held_keys_ = 0;
            PauseMenu pause(renderer_.get(), texture_.get(), audio_.get(), volume_, pause_layout_width_);
            const auto result = pause.run(window_id, [this](const SDL_Event& menu_event) {
                if (menu_event.type == SDL_EVENT_GAMEPAD_ADDED || menu_event.type == SDL_EVENT_GAMEPAD_REMAPPED)
                    add_gamepad(menu_event.gdevice.which);
                else if (menu_event.type == SDL_EVENT_GAMEPAD_REMOVED)
                    std::erase_if(gamepads_, [&](const auto& pad) { return pad.id == menu_event.gdevice.which; });
            });
            stats_ = {};
            restart_requested_ = result == PauseMenu::Result::restart;
            return result == PauseMenu::Result::resume;
        }
        if (log_video_) stats_.record(start, guest_time, present_start - compose_start,
                                      SDL_GetTicksNS() - present_start, pacing_time);
        return true;
    }
};
