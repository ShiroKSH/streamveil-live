#include <obs.h>
#include "../obs/scene.hpp"
#include <graphics/vec4.h>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <windows.h>

using namespace std::chrono_literals;
namespace fs = std::filesystem;
static uint32_t W = 1280, H = 720;
static std::vector<uint8_t> pixels(W * H * 4);
static gs_texture_t *texture;
static gs_texture_t *empty_scene;
static std::atomic<bool> alternate{false};
static std::atomic<bool> blank_source{false};
static bool checking_switch = false, expect_hold = false;
static unsigned bad_switch = 0, dark_switch = 0, switch_frames = 0;
static std::atomic<unsigned> motion{0};
static std::ofstream recording;
static unsigned recorded;
static std::vector<size_t> covered;
static unsigned masked_frames, clear_frames, mismatched;
static std::mutex guard;
static std::condition_variable changed;
static std::vector<uint8_t> last(W * H * 4);
static unsigned frames = 0, light = 0, first_light = 0, consecutive = 0;

static void collect(void *, video_data *frame)
{
    std::lock_guard lock(guard);
    ++frames;
    for (unsigned y = 0; y < H; y++)
        memcpy(last.data() + W * 4 * y, frame->data[0] + y * frame->linesize[0], W * 4);
    for (size_t i = 0; i < last.size(); i += 4) std::swap(last[i], last[i+2]);
    if (checking_switch) {
        ++switch_frames;
        const size_t middle = (W/2)*4;
        if (last[middle] < 20) ++dark_switch;
        if (last[0] > 22 || (expect_hold && last[middle+1] > 90)) ++bad_switch;
    }
    if (recording.is_open() && recorded < 360 && recorded++ % 2 == 0)
        recording.write(reinterpret_cast<char *>(last.data()), last.size());
    int peak = 0;
    // All-text mode can remove every bright glyph from a dark interface.
    for (size_t i = 0; i < last.size(); i += 512)
        for (size_t c = 0; c < 3; c++) peak = std::max(peak, int(last[i+c]));
    if (peak > 22) {
        if (alternate) {
            unsigned dark = 0, plain = 0;
            for (auto k : covered) {
                dark += last[k] < 23 && last[k+1] < 23 && last[k+2] < 23;
                plain += last[k] > 225 && last[k+1] > 225 && last[k+2] > 225;
            }
            if (plain == covered.size()) ++clear_frames;
            else if (dark * 10 >= covered.size() * 9) ++masked_frames;
            else ++mismatched;
        }
        ++light;
        if (!first_light) first_light = frames;
        ++consecutive;
    } else {
        consecutive = 0;
    }
    changed.notify_all();
}

static bool wait_for(unsigned count, bool lit)
{
    std::unique_lock lock(guard);
    unsigned start = frames;
    consecutive = 0;
    return changed.wait_for(lock, 25s, [&] {
        return frames >= start + count && (!lit || consecutive >= 10);
    });
}

static void output(const fs::path &path)
{
    std::lock_guard lock(guard);
    if (!std::ofstream(path, std::ios::binary).write(reinterpret_cast<char *>(last.data()), last.size()))
        throw std::runtime_error("Cannot write test frame");
}

static bool check_switch(obs_source_t *filter, obs_data_t *settings, bool display)
{
    WNDCLASSW cls{};
    cls.lpfnWndProc = DefWindowProcW;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"TaskSwitcherWnd";
    if (!RegisterClassW(&cls)) return false;
    HWND preview = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
        cls.lpszClassName, L"", WS_POPUP, 10, 10, 16, 16, nullptr, nullptr, cls.hInstance, nullptr);
    if (!preview) return false;
    obs_data_set_int(settings, "privacy", 0);
    obs_data_set_bool(settings, "pin", true);
    obs_data_set_bool(settings, "switcher", true);
    obs_source_update(filter, settings);
    bool ok = wait_for(30, true);
    {
        std::lock_guard lock(guard);
        checking_switch = true;
        expect_hold = display;
    }
    ShowWindow(preview, SW_SHOWNOACTIVATE);
    ok &= wait_for(12, false);
    blank_source = true;
    // Keep the mock overlay alive past the normal 750 ms freshness limit.
    ok &= wait_for(86, false);
    {
        std::lock_guard lock(guard);
        ok &= (last[(W/2)*4+1] > 220) == !display;
        expect_hold = false;
    }
    ShowWindow(preview, SW_HIDE);
    ok &= wait_for(40, false);
    {
        std::lock_guard lock(guard);
        checking_switch = false;
        ok &= last[(W/2)*4+1] > 220 && !dark_switch && !bad_switch;
        printf("Switcher %s, %u frames, %u dark, %u mismatched\n",
               display ? "display" : "window", switch_frames, dark_switch, bad_switch);
    }
    ShowWindow(preview, SW_SHOWNOACTIVATE);
    ok &= wait_for(12, false);
    obs_data_set_bool(settings, "blackout", true);
    obs_source_update(filter, settings);
    ok &= wait_for(12, false);
    {
        std::lock_guard lock(guard);
        ok &= last[(W/2)*4] < 20;
    }
    DestroyWindow(preview);
    UnregisterClassW(cls.lpszClassName, cls.hInstance);
    return ok;
}

static void register_pattern(const char *id)
{
    obs_source_info s{};
    s.id = id;
    s.type = OBS_SOURCE_TYPE_INPUT;
    s.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW;
    s.get_name = [](void *) { return "Test pattern"; };
    s.create = [](obs_data_t *, obs_source_t *self) -> void * {
        obs_enter_graphics();
        const uint8_t *ptr = pixels.data();
        texture = gs_texture_create(W, H, GS_RGBA, 1, &ptr, 0);
        std::vector<uint8_t> blank(pixels.size(), 255);
        ptr = blank.data();
        empty_scene = gs_texture_create(W, H, GS_RGBA, 1, &ptr, 0);
        obs_leave_graphics();
        return self;
    };
    s.destroy = [](void *) {
        obs_enter_graphics();
        gs_texture_destroy(texture);
        gs_texture_destroy(empty_scene);
        obs_leave_graphics();
    };
    s.get_width = [](void *) { return W; };
    s.get_height = [](void *) { return H; };
    s.video_render = [](void *, gs_effect_t *) {
        auto effect = obs_get_base_effect(OBS_EFFECT_DEFAULT);
        static unsigned sequence;
        auto current = blank_source || (alternate && ++sequence % 2) ? empty_scene : texture;
        const unsigned step = motion.load();
        if (step) {
            motion.store(step+1);
            gs_matrix_push();
            gs_matrix_translate3f(std::round(52.f * std::sin(step*.035f)),
                                 std::round(28.f * std::sin(step*.070f)), 0);
        }
        gs_effect_set_texture(gs_effect_get_param_by_name(effect, "image"), current);
        while (gs_effect_loop(effect, "Draw")) gs_draw_sprite(current, 0, W, H);
        if (step) gs_matrix_pop();
    };
    obs_register_source(&s);
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        puts("obs_test DIRECTORY OUTPUT_DIRECTORY [FRAME_1280x720.rgba [--alternate|--switches|--record|--wide] | --broken | --switch-display | --switch-window]");
        return 2;
    }
    bool broken = argc > 3 && std::string(argv[3]) == "--broken";
    bool display = argc > 3 && std::string(argv[3]) == "--switch-display";
    bool switching = display || (argc > 3 && std::string(argv[3]) == "--switch-window");
    bool sample = argc > 3 && !broken && !switching;
    bool wide = argc > 4 && std::string(argv[4]) == "--wide";
    if (wide) {
        W = 3440;
        H = 1440;
        pixels.resize(W*H*4);
        last.resize(W*H*4);
    }
    if (sample) {
        if (!std::ifstream(argv[3], std::ios::binary).read(reinterpret_cast<char *>(pixels.data()), pixels.size())) return 2;
    } else {
        for (size_t i = 0; i < pixels.size(); i += 4) {
            pixels[i] = 170;
            pixels[i+1] = 55;
            pixels[i+2] = 110;
            pixels[i+3] = 255;
        }
    }
    fs::path root = fs::absolute(argv[1]), dest = fs::absolute(argv[2]);
    fs::create_directories(dest);
    if (!obs_startup("ru-RU", nullptr, nullptr)) return 3;
    printf("OBS %s\n", obs_get_version_string());
    obs_audio_info ai{48000, SPEAKERS_STEREO};
    if (!obs_reset_audio(&ai)) return 3;
    obs_video_info vi{};
    vi.graphics_module = "libobs-d3d11";
    vi.fps_num = 60;
    vi.fps_den = 1;
    vi.base_width = vi.output_width = W;
    vi.base_height = vi.output_height = H;
    vi.output_format = VIDEO_FORMAT_BGRA;
    vi.colorspace = VIDEO_CS_709;
    vi.range = VIDEO_RANGE_FULL;
    vi.scale_type = OBS_SCALE_BILINEAR;
    if (obs_reset_video(&vi) != OBS_VIDEO_SUCCESS) return 4;
    obs_module_t *module = nullptr;
    auto bin = (root / "bin/64bit/streamveil.dll").generic_string();
    auto data = (root / "data").generic_string();
    if (obs_open_module(&module, bin.c_str(), data.c_str()) != MODULE_SUCCESS || !obs_init_module(module)) return 5;
    const char *id = display ? "monitor_capture" : "window_capture";
    register_pattern(id);
    auto pattern = obs_source_create(id, "Pattern", nullptr, nullptr);
    auto scene = obs_scene_create_private("StreamVeil test");
    auto source = obs_scene_get_source(scene);
    if (!pattern || !source || !streamveil::protect_scene(source) || !streamveil::protect_scene(source)) return 6;
    auto item = obs_scene_add(scene, pattern);
    if (!item || obs_source_filter_count(source) != 1) return 6;
    auto filter = obs_source_get_filter_by_name(source, "StreamVeil Live");
    if (!filter) return 6;
    obs_source_set_name(filter, "StreamVeil");
    if (!streamveil::protect_scene(source) || obs_source_filter_count(source) != 1) return 6;
    auto settings = obs_source_get_settings(filter);
    if (!obs_data_get_bool(settings, "telegram") || !obs_data_get_bool(settings, "switcher")) return 6;
    obs_data_release(settings);
    settings = obs_data_create();
    obs_data_set_bool(settings, "switcher", false);
    obs_data_set_bool(settings, "telegram", false);
    obs_source_update(filter, settings);
    obs_add_raw_video_callback(nullptr, collect, nullptr);
    obs_set_output_source(0, source);
    bool ok = wait_for(broken ? 180 : 30, !broken);
    auto props = obs_source_properties(filter);
    for (auto key : {"chest", "nipples", "female", "male", "rear", "clothing", "torso",
                     "second", "blood", "violence", "scene", "pages", "privacy", "pin", "ip", "password",
                     "keys", "phone", "email", "numbers", "identity", "qr", "telegram", "switcher",
                     "telegram_pid", "sites", "gambling", "fine"})
        if (!obs_properties_get(props, key)) return 7;
    std::string state = obs_property_description(obs_properties_get(props, "state"));
    printf("State %s\n", state.c_str());
    if (broken) ok &= state == obs_module_get_locale_text(module, "Error");
    else ok &= state.find("DirectML") != std::string::npos;
    obs_properties_destroy(props);
    if (!broken) {
        output(dest / "blur.rgba");
        if (switching) {
            ok &= check_switch(filter, settings, display);
        } else if (!sample) {
            {
                std::lock_guard lock(guard);
                printf("RGB %u %u %u\n", last[0], last[1], last[2]);
                ok &= abs(int(last[0]) - 170) < 4 && abs(int(last[1]) - 55) < 4 && abs(int(last[2]) - 110) < 4;
            }
            obs_data_set_int(settings, "privacy", 0);
            obs_data_set_bool(settings, "pin", true);
            obs_source_update(filter, settings);
            ok &= wait_for(30, true);
            {
                std::lock_guard lock(guard);
                ok &= last[0] < 20 && last[1] < 20 && last[2] < 20 && last[3] == 255;
                ok &= last[(W / 2) * 4] > 160;
            }
            obs_data_set_bool(settings, "pin", false);
            obs_source_update(filter, settings);
            ok &= wait_for(30, true);
            {
                std::lock_guard lock(guard);
                ok &= last[0] > 160;
            }
            auto window = obs_data_create();
            obs_data_set_string(window, "window", "demo:class:AyuGram.exe");
            obs_source_update(pattern, window);
            obs_data_release(window);
            obs_data_set_bool(settings, "telegram", true);
            obs_source_update(filter, settings);
            ok &= wait_for(12, false);
            unsigned before;
            {
                std::lock_guard lock(guard);
                before = light;
            }
            ok &= wait_for(90, false);
            {
                std::lock_guard lock(guard);
                ok &= light == before;
                printf("Direct messenger capture, exposed frames %u / 90\n", light - before);
            }
            output(dest / "messenger.rgba");
            obs_data_set_bool(settings, "telegram", false);
            obs_source_update(filter, settings);
            ok &= wait_for(30, true);
        } else {
            for (int i = 1; i <= 2; i++) {
                obs_data_set_int(settings, "style", i);
                obs_source_update(filter, settings);
                ok &= wait_for(30, true);
                output(dest / (i == 1 ? "mosaic.rgba" : "solid.rgba"));
            }
            if (wide) {
                obs_data_set_bool(settings, "fine", false);
                obs_source_update(filter, settings);
                ok &= wait_for(30, true);
                output(dest / "no-fine.rgba");
            }
            if (argc > 4 && std::string(argv[4]) == "--switches") {
                for (auto key : {"blood", "ip", "password", "keys", "phone", "email", "numbers",
                                 "identity", "chest", "nipples", "male", "female", "rear", "clothing",
                                 "scene", "pages", "violence", "second", "qr", "sites", "gambling"}) {
                    obs_data_set_bool(settings, key, false);
                    obs_source_update(filter, settings);
                    ok &= wait_for(30, true);
                    output(dest / (std::string("no-") + key + ".rgba"));
                    obs_data_set_bool(settings, key, true);
                }
                for (int mode : {2, 0, 1}) {
                    obs_data_set_int(settings, "privacy", mode);
                    obs_source_update(filter, settings);
                    ok &= wait_for(30, true);
                    output(dest / ("privacy-" + std::to_string(mode) + ".rgba"));
                }
            }
            if (argc > 4 && std::string(argv[4]) == "--record") {
                obs_data_set_bool(settings, "pin", true);
                obs_source_update(filter, settings);
                ok &= wait_for(30, true);
                output(dest / "pinned.rgba");
                obs_data_set_bool(settings, "pin", false);
                obs_source_update(filter, settings);
                ok &= wait_for(30, true);
                {
                    std::lock_guard lock(guard);
                    recording.open(dest / "motion.rgba", std::ios::binary);
                    motion.store(1);
                }
                ok &= wait_for(360, false);
                std::lock_guard lock(guard);
                recording.close();
                ok &= recorded == 360 && recording.good();
            }
            if (argc > 4 && std::string(argv[4]) == "--alternate") {
                {
                    std::lock_guard lock(guard);
                    for (size_t k = 0; k < last.size(); k += 4 * 13) {
                        if (last[k] < 23 && last[k+1] < 23 && last[k+2] < 23 &&
                            pixels[k] > 65 && pixels[k+1] < 215)
                            covered.push_back(k);
                    }
                    alternate = true;
                }
                ok &= wait_for(180, true);
                std::lock_guard lock(guard);
                alternate = false;
                printf("Regions sampled %zu, masked %u, clear %u, mismatched %u\n",
                       covered.size(), masked_frames, clear_frames, mismatched);
                ok &= covered.size() > 25 && masked_frames > 20 && clear_frames > 20 && !mismatched;
            }
        }
        obs_data_set_bool(settings, "blackout", true);
        obs_source_update(filter, settings);
        ok &= wait_for(12, false);
        output(dest / "blackout.rgba");
    }
    {
        std::lock_guard lock(guard);
        printf("Frames %u, visible %u, first visible %u\n", frames, light, first_light);
        ok &= broken ? light == 0 : (first_light >= 3 && light > 0);
        for (size_t i = 0; i < last.size(); i += 4)
            if (last[i] > 22 || last[i+1] > 22 || last[i+2] > 22) ok = false;
    }
    obs_remove_raw_video_callback(collect, nullptr);
    obs_set_output_source(0, nullptr);
    obs_source_filter_remove(source, filter);
    obs_sceneitem_remove(item);
    obs_data_release(settings);
    obs_source_release(filter);
    obs_scene_release(scene);
    obs_source_release(pattern);
    obs_wait_for_destroy_queue();
    obs_shutdown();
    puts(ok ? "OBS pipeline passed" : "OBS pipeline failed");
    return ok ? 0 : 7;
}
