#pragma once

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

class PauseMenu {
public:
    enum class Result { resume, restart, quit };

    PauseMenu(SDL_Renderer* renderer, SDL_Texture* frame, SDL_AudioStream* audio, int& volume, int logical_width)
        : renderer_(renderer), frame_(frame), audio_(audio), volume_(volume),
          logical_width_(logical_width), logical_height_(logical_width * 2 / 3),
          offset_x_(float(logical_width_ - 480) / 2), offset_y_(float(logical_height_ - 320) / 2) {
        const char* language = SDL_getenv("MQ3_LAUNCHER_LANGUAGE");
        english_ = language && std::string_view(language) == "en";
    }

    template<class GamepadEvent>
    Result run(SDL_WindowID window, GamepadEvent gamepad_event) {
        if (!SDL_SetRenderLogicalPresentation(renderer_, logical_width_, logical_height_, SDL_LOGICAL_PRESENTATION_LETTERBOX))
            throw std::runtime_error(SDL_GetError());
        if (audio_) SDL_PauseAudioStreamDevice(audio_);
        draw();
        bool sliding = false;
        for (;;) {
            SDL_Event event{};
            if (!SDL_WaitEventTimeout(&event, 50)) continue;
            gamepad_event(event);
            if (event.type == SDL_EVENT_QUIT ||
                (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && event.window.windowID == window))
                return Result::quit;
            if (event.type == SDL_EVENT_KEY_DOWN && event.key.windowID == window &&
                (!event.key.repeat || (screen_ == Screen::main && selected_ == 1))) {
                if (auto result = key(event.key.scancode); result != no_result) return finish(result);
            }
            if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                SDL_Scancode input = SDL_SCANCODE_UNKNOWN;
                switch (event.gbutton.button) {
                case SDL_GAMEPAD_BUTTON_SOUTH: input = SDL_SCANCODE_RETURN; break;
                case SDL_GAMEPAD_BUTTON_EAST: input = SDL_SCANCODE_ESCAPE; break;
                case SDL_GAMEPAD_BUTTON_DPAD_UP: input = SDL_SCANCODE_UP; break;
                case SDL_GAMEPAD_BUTTON_DPAD_DOWN: input = SDL_SCANCODE_DOWN; break;
                case SDL_GAMEPAD_BUTTON_DPAD_LEFT: input = SDL_SCANCODE_LEFT; break;
                case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: input = SDL_SCANCODE_RIGHT; break;
                }
                if (auto result = key(input); result != no_result) return finish(result);
            }
            if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) sliding = false;
            if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT)
                sliding = false;
            if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT &&
                event.button.windowID == window && SDL_ConvertEventToRenderCoordinates(renderer_, &event)) {
                const auto index = target(event.button.x - offset_x_, event.button.y - offset_y_);
                if (index >= 0) {
                    selected_ = index;
                    sliding = screen_ == Screen::main && index == 1;
                    if (sliding) set_volume_at(event.button.x - offset_x_);
                    else if (auto result = activate(); result != no_result) return finish(result);
                }
            }
            if (event.type == SDL_EVENT_MOUSE_MOTION && event.motion.windowID == window &&
                SDL_ConvertEventToRenderCoordinates(renderer_, &event)) {
                if (sliding) set_volume_at(event.motion.x - offset_x_);
                else if (const auto index = target(event.motion.x - offset_x_, event.motion.y - offset_y_); index >= 0) selected_ = index;
            }
            draw();
        }
    }

private:
    enum class Screen { main, restart, quit };
    enum class Action { none, resume, restart, quit };
    static constexpr auto no_result = Action::none;

    SDL_Renderer* renderer_;
    SDL_Texture* frame_;
    SDL_AudioStream* audio_;
    int& volume_;
    bool english_{};

    const char* localized(const char* portuguese, const char* english) const {
        return english_ ? english : portuguese;
    }
    int logical_width_, logical_height_;
    float offset_x_, offset_y_;
#ifdef _WIN32
    int label_pixels_ = 18;
#endif
    Screen screen_ = Screen::main;
    int selected_ = 0;
    int previous_ = 0;

    using Texture = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;
    std::unordered_map<std::string, Texture> labels_;

    static constexpr SDL_Color plum{35, 21, 39, 255};
    static constexpr SDL_Color panel{73, 37, 74, 255};
    static constexpr SDL_Color field{54, 30, 58, 255};
    static constexpr SDL_Color cream{255, 244, 212, 255};
    static constexpr SDL_Color gold{237, 190, 89, 255};
    static constexpr SDL_Color brass{166, 119, 55, 255};
    static constexpr SDL_FRect box{110, 30, 260, 260};
    static constexpr SDL_FRect slider{140, 154, 200, 8};
    static constexpr std::array<SDL_FRect, 4> rows{{{130, 82, 220, 32}, {130, 119, 220, 58},
                                                       {130, 186, 220, 32}, {130, 227, 220, 32}}};
    static constexpr std::array<SDL_FRect, 2> confirmations{{{128, 211, 106, 36}, {246, 211, 106, 36}}};

    static bool hit(const SDL_FRect& rect, float x, float y) {
        return x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h;
    }

    int target(float x, float y) const {
        if (screen_ == Screen::main) {
            for (std::size_t i = 0; i < rows.size(); ++i)
                if (hit(rows[i], x, y)) return int(i);
        } else {
            for (std::size_t i = 0; i < confirmations.size(); ++i)
                if (hit(confirmations[i], x, y)) return int(i);
        }
        return -1;
    }

    void set_volume(int value) {
        volume_ = std::clamp(value, 0, 100);
        if (audio_) SDL_SetAudioStreamGain(audio_, float(volume_) / 100.0f);
    }

    void set_volume_at(float x) { set_volume(int((x - slider.x) * 100.0f / slider.w + .5f)); }

    Action activate() {
        if (screen_ != Screen::main) {
            if (selected_ == 1) return screen_ == Screen::restart ? Action::restart : Action::quit;
            screen_ = Screen::main;
            selected_ = previous_;
        } else if (selected_ == 0) {
            return Action::resume;
        } else if (selected_ >= 2) {
            previous_ = selected_;
            screen_ = selected_ == 2 ? Screen::restart : Screen::quit;
            selected_ = 0;
        }
        return no_result;
    }

    Action key(SDL_Scancode code) {
        if (code == SDL_SCANCODE_ESCAPE) {
            if (screen_ == Screen::main) return Action::resume;
            selected_ = 0;
            return activate();
        }
        if (code == SDL_SCANCODE_RETURN || code == SDL_SCANCODE_SPACE) return activate();
        if (screen_ == Screen::main) {
            if (code == SDL_SCANCODE_UP) selected_ = (selected_ + 3) % 4;
            if (code == SDL_SCANCODE_DOWN) selected_ = (selected_ + 1) % 4;
            if (selected_ == 1 && code == SDL_SCANCODE_LEFT) set_volume(volume_ - 5);
            if (selected_ == 1 && code == SDL_SCANCODE_RIGHT) set_volume(volume_ + 5);
        } else if (code == SDL_SCANCODE_LEFT || code == SDL_SCANCODE_RIGHT ||
                   code == SDL_SCANCODE_UP || code == SDL_SCANCODE_DOWN) {
            selected_ = 1 - selected_;
        }
        return no_result;
    }

    Result finish(Action action) {
        if (action == Action::restart) return Result::restart;
        if (action == Action::quit) return Result::quit;
        if (!SDL_SetRenderLogicalPresentation(renderer_, 240, 160, SDL_LOGICAL_PRESENTATION_LETTERBOX))
            throw std::runtime_error(SDL_GetError());
        if (audio_) SDL_ResumeAudioStreamDevice(audio_);
        return Result::resume;
    }

    void color(SDL_Color value) const { SDL_SetRenderDrawColor(renderer_, value.r, value.g, value.b, value.a); }

    void rounded(SDL_FRect rect, float radius, SDL_Color value) const {
        if (rect.w <= 0 || rect.h <= 0) return;
        rect.x += offset_x_;
        rect.y += offset_y_;
        radius = std::min(radius, std::min(rect.w, rect.h) / 2);
        const SDL_FColor tint{value.r / 255.0f, value.g / 255.0f, value.b / 255.0f, value.a / 255.0f};
        constexpr int segments = 12;
        constexpr int perimeter = 4 * (segments + 1);
        std::array<SDL_Vertex, perimeter + 1> vertices{};
        std::array<int, perimeter * 3> indices{};
        vertices[0] = {{rect.x + rect.w / 2, rect.y + rect.h / 2}, tint, {}};
        constexpr float quarter = 1.57079632679f;
        const SDL_FPoint centers[]{
            {rect.x + rect.w - radius, rect.y + radius},
            {rect.x + rect.w - radius, rect.y + rect.h - radius},
            {rect.x + radius, rect.y + rect.h - radius},
            {rect.x + radius, rect.y + radius},
        };
        int vertex = 1;
        for (int corner = 0; corner < 4; ++corner) {
            for (int step = 0; step <= segments; ++step, ++vertex) {
                const float angle = quarter * (float(corner - 1) + float(step) / segments);
                const auto center = centers[corner];
                vertices[vertex] = {{center.x + SDL_cosf(angle) * radius,
                                     center.y + SDL_sinf(angle) * radius}, tint, {}};
                const int index = (vertex - 1) * 3;
                indices[index] = 0;
                indices[index + 1] = vertex;
                indices[index + 2] = vertex % perimeter + 1;
            }
        }
        SDL_RenderGeometry(renderer_, nullptr, vertices.data(), int(vertices.size()),
                           indices.data(), int(indices.size()));
    }

#ifdef _WIN32
    Texture make_label(const std::string& label) const {
        std::wstring wide(label.size(), L'\0');
        const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, label.data(), int(label.size()),
                                               wide.data(), int(wide.size()));
        Texture texture(nullptr, SDL_DestroyTexture);
        if (!count) return texture;
        wide.resize(count);
        HDC dc = CreateCompatibleDC(nullptr);
        if (!dc) return texture;
        HFONT font = CreateFontW(-label_pixels_, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                                  DEFAULT_PITCH, L"Trebuchet MS");
        if (!font) { DeleteDC(dc); return texture; }
        HGDIOBJ old_font = SelectObject(dc, font);
        SIZE size{};
        if (GetTextExtentPoint32W(dc, wide.data(), count, &size) && size.cx > 0 && size.cy > 0) {
            BITMAPINFO bitmap{};
            bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bitmap.bmiHeader.biWidth = size.cx;
            bitmap.bmiHeader.biHeight = -size.cy;
            bitmap.bmiHeader.biPlanes = 1;
            bitmap.bmiHeader.biBitCount = 32;
            bitmap.bmiHeader.biCompression = BI_RGB;
            void* bits{};
            HBITMAP dib = CreateDIBSection(dc, &bitmap, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (dib && bits) {
                HGDIOBJ old_bitmap = SelectObject(dc, dib);
                SetTextColor(dc, RGB(255, 255, 255));
                SetBkColor(dc, RGB(0, 0, 0));
                SetBkMode(dc, OPAQUE);
                TextOutW(dc, 0, 0, wide.data(), count);
                GdiFlush();
                auto* pixels = static_cast<Uint32*>(bits);
                for (long i = 0; i < size.cx * size.cy; ++i)
                    pixels[i] = ((pixels[i] & 255u) << 24u) | 0xFFFFFFu;
                texture.reset(SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888,
                                                SDL_TEXTUREACCESS_STATIC, size.cx, size.cy));
                if (texture && (!SDL_UpdateTexture(texture.get(), nullptr, bits, size.cx * 4) ||
                                !SDL_SetTextureBlendMode(texture.get(), SDL_BLENDMODE_BLEND) ||
                                !SDL_SetTextureScaleMode(texture.get(), SDL_SCALEMODE_LINEAR)))
                    texture.reset();
                SelectObject(dc, old_bitmap);
                DeleteObject(dib);
            }
        }
        SelectObject(dc, old_font);
        DeleteObject(font);
        DeleteDC(dc);
        return texture;
    }
#endif

    void text(const char* label, const char* ascii, SDL_FRect rect, SDL_Color value) {
        rect.x += offset_x_;
        rect.y += offset_y_;
#ifdef _WIN32
        auto found = labels_.find(label);
        if (found == labels_.end()) found = labels_.emplace(label, make_label(label)).first;
        auto* texture = found->second.get();
        float width{}, height{};
        if (texture && SDL_GetTextureSize(texture, &width, &height)) {
            width *= 18.0f / float(label_pixels_);
            height *= 18.0f / float(label_pixels_);
            const SDL_FRect bounds{rect.x + (rect.w - width) / 2, rect.y + (rect.h - height) / 2, width, height};
            SDL_SetTextureColorMod(texture, value.r, value.g, value.b);
            SDL_RenderTexture(renderer_, texture, nullptr, &bounds);
            return;
        }
#else
        (void)label;
#endif
        color(value);
        SDL_RenderDebugText(renderer_, rect.x + (rect.w - float(SDL_strlen(ascii) * 8)) / 2,
                            rect.y + (rect.h - 8) / 2, ascii);
    }

    void button(SDL_FRect rect, const char* label, bool selected) {
        rounded(rect, 8, selected ? gold : brass);
        if (!selected) rounded({rect.x + 1, rect.y + 1, rect.w - 2, rect.h - 2}, 7, field);
        text(label, label, rect, selected ? plum : cream);
    }

    void draw() {
#ifdef _WIN32
        int width{}, height{};
        if (SDL_GetRenderOutputSize(renderer_, &width, &height)) {
            const float scale = std::min(float(width) / logical_width_, float(height) / logical_height_);
            const int pixels = std::clamp(int(18 * scale + .5f), 18, 144);
            if (pixels != label_pixels_) {
                label_pixels_ = pixels;
                labels_.clear();
            }
        }
#endif
        color(plum);
        if (!SDL_RenderClear(renderer_) || !SDL_RenderTexture(renderer_, frame_, nullptr, nullptr))
            throw std::runtime_error(SDL_GetError());
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        color({19, 11, 22, 155});
        SDL_RenderFillRect(renderer_, nullptr);
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        rounded(box, 9, brass);
        rounded({box.x + 1, box.y + 1, box.w - 2, box.h - 2}, 8, panel);
        if (screen_ == Screen::main) {
            const auto* title = localized("Pausa", "Paused");
            text(title, title, {110, 44, 260, 28}, gold);
            button(rows[0], localized("Continuar", "Resume"), selected_ == 0);
            rounded(rows[1], 8, selected_ == 1 ? brass : field);
            rounded({131, 120, 218, 56}, 7, field);
            const auto label = std::string("Volume  ") + std::to_string(volume_) + "%";
            text(label.c_str(), label.c_str(), {130, 123, 220, 25}, cream);
            rounded(slider, 4, plum);
            rounded({slider.x, slider.y, slider.w * float(volume_) / 100.0f, slider.h}, 4, gold);
            const float knob = slider.x + slider.w * float(volume_) / 100.0f;
            rounded({knob - 6, slider.y - 2, 12, 12}, 6, gold);
            button(rows[2], localized("Reiniciar", "Restart"), selected_ == 2);
            button(rows[3], localized("Sair para o Desktop", "Exit to Desktop"), selected_ == 3);
        } else {
            const bool restart = screen_ == Screen::restart;
            const auto* title = restart ? localized("Reiniciar jogo?", "Restart game?")
                                        : localized("Sair para o Desktop?", "Exit to Desktop?");
            const auto* question = localized("Tem certeza que deseja", "Are you sure you want to");
            const auto* action = restart ? localized("reiniciar?", "restart?") : localized("fechar?", "exit?");
            text(title, title, {112, 55, 256, 38}, gold);
            text(question, question, {112, 101, 256, 24}, cream);
            text(action, action, {112, 123, 256, 24}, cream);
            text(localized("O progresso não salvo", "Unsaved progress"),
                 localized("O progresso nao salvo", "Unsaved progress"), {112, 145, 256, 24}, cream);
            text(localized("será perdido.", "will be lost."),
                 localized("sera perdido.", "will be lost."), {112, 167, 256, 24}, cream);
            button(confirmations[0], localized("Cancelar", "Cancel"), selected_ == 0);
            button(confirmations[1], restart ? localized("Reiniciar", "Restart") : localized("Sair", "Exit"), selected_ == 1);
        }
        if (!SDL_RenderPresent(renderer_)) throw std::runtime_error(SDL_GetError());
    }
};
