#include <obs-module.h>
#include <graphics/vec2.h>
#include <graphics/vec4.h>
#include <util/platform.h>
#include "inference.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("streamveil", "en-US")
OBS_MODULE_AUTHOR("ShiroKSH")

namespace {
using namespace streamveil;
using Clock = std::chrono::steady_clock;
const char *tr(const char *text) { return obs_module_text(text); }

struct Result {
    Rect masks[SV_MAX_BOXES];
    int count = 0;
    int slot = -1;
    unsigned generation = 0;
    Clock::time_point sampled{};
};

struct Job {
    Options opts;
    View view;
    Result frame;
};

class Analyzer {
    enum class State { Loading, Idle, Queued, Busy, Done, Failed };
    std::mutex mutex;
    std::condition_variable wake;
    State state = State::Loading;
    bool stop = false;
    Veil frame{};
    Job job{};
    std::string gpu;
    int ms = 0;
    std::thread thread;

    void run(const std::filesystem::path &data) noexcept
    {
        try {
            Inference detector(data);
            auto adapter = detector.adapter();
            blog(LOG_INFO, "[StreamVeil] DirectML on %s", adapter.c_str());
            std::unique_lock lock(mutex);
            gpu = adapter;
            state = State::Idle;
            Clock::time_point last{};
            unsigned generation = 0;
            while (true) {
                wake.wait(lock, [&]{ return stop || state == State::Queued; });
                if (stop) return;
                state = State::Busy;
                lock.unlock();

                auto start = Clock::now();
                int elapsed = 500;
                if (generation == job.frame.generation && last != Clock::time_point{})
                    elapsed = int(std::chrono::duration_cast<std::chrono::milliseconds>(job.frame.sampled - last).count());
                generation = job.frame.generation;
                last = job.frame.sampled;
                job.frame.count = detector.run(frame, job.view, job.opts, elapsed);
                std::copy_n(frame.masks, job.frame.count, job.frame.masks);
                lock.lock();
                ms = int(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count());
                state = State::Done;
            }
        } catch (const std::exception &err) {
            blog(LOG_ERROR, "[StreamVeil] DirectML error, output blocked: %s", err.what());
            std::lock_guard lock(mutex);
            state = State::Failed;
        }
    }

public:
    explicit Analyzer(const std::filesystem::path &data) : thread(&Analyzer::run, this, data) {}
    ~Analyzer()
    {
        {
            std::lock_guard lock(mutex);
            stop = true;
        }
        wake.notify_one();
        thread.join();
    }
    std::string status()
    {
        std::lock_guard lock(mutex);
        if (state == State::Failed) return tr("Error");
        if (state == State::Loading) return tr("Loading");
        return std::string(tr("Ready")) + " / DirectML / " + gpu + " / " + std::to_string(ms) + " ms";
    }
    bool failed()
    {
        std::lock_guard lock(mutex);
        return state == State::Failed;
    }
    bool consume(Result &out)
    {
        std::lock_guard lock(mutex);
        if (state != State::Done) return false;
        out = job.frame;
        state = State::Idle;
        return true;
    }
    bool idle()
    {
        std::lock_guard lock(mutex);
        return state == State::Idle;
    }
    void submit(Job next, const uint8_t *rgba, uint32_t stride)
    {
        std::lock_guard lock(mutex);
        for (int y = 0; y < SV_HEIGHT; y++)
            std::memcpy(frame.rgba + y * SV_WIDTH * 4, rgba + y * stride, SV_WIDTH * 4);
        job = next;
        state = State::Queued;
        wake.notify_one();
    }
};

struct Graphics {
    gs_texrender_t *slots[3]{};
    gs_texrender_t *preview = nullptr, *reduced = nullptr;
    gs_stagesurf_t *stage = nullptr;
    gs_texture_t *mask = nullptr;
    gs_effect_t *effect = nullptr;
    bool valid = false;

    Graphics()
    {
        obs_enter_graphics();
        for (auto &slot : slots) slot = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
        preview = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
        reduced = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
        stage = gs_stagesurface_create(SV_WIDTH, SV_HEIGHT, GS_RGBA);
        mask = gs_texture_create(SV_WIDTH, SV_HEIGHT, GS_R8, 1, nullptr, GS_DYNAMIC);
        char *path = obs_module_file("veil.effect"), *errors = nullptr;
        if (path) effect = gs_effect_create_from_file(path, &errors);
        valid = slots[0] && slots[1] && slots[2] && preview && reduced && stage && mask && effect;
        if (!valid) blog(LOG_ERROR, "[StreamVeil] Unable to create graphics resources: %s", errors ? errors : "");
        bfree(errors);
        bfree(path);
        obs_leave_graphics();
    }
    ~Graphics()
    {
        obs_enter_graphics();
        for (auto slot : slots) gs_texrender_destroy(slot);
        gs_texrender_destroy(preview);
        gs_texrender_destroy(reduced);
        gs_stagesurface_destroy(stage);
        gs_texture_destroy(mask);
        gs_effect_destroy(effect);
        obs_leave_graphics();
    }
};

static void blackout(uint32_t w, uint32_t h)
{
    auto solid = obs_get_base_effect(OBS_EFFECT_SOLID);
    vec4 ink;
    vec4_set(&ink, .025f, .03f, .04f, 1.f);
    gs_effect_set_vec4(gs_effect_get_param_by_name(solid, "color"), &ink);
    while (gs_effect_loop(solid, "Solid")) gs_draw_sprite(nullptr, 0, w, h);
}

static void draw(gs_texture_t *tex, int w, int h)
{
    auto e = obs_get_base_effect(OBS_EFFECT_DEFAULT);
    gs_effect_set_texture(gs_effect_get_param_by_name(e, "image"), tex);
    while (gs_effect_loop(e, "Draw")) gs_draw_sprite(tex, 0, w, h);
}

static bool begin(gs_texrender_t *fbo, int w, int h, float gray)
{
    gs_texrender_reset(fbo);
    if (!gs_texrender_begin(fbo, w, h)) return false;
    vec4 fill;
    vec4_set(&fill, gray, gray, gray, gray > 0 ? 1.f : 0.f);
    gs_clear(GS_CLEAR_COLOR, &fill, 0, 0);
    gs_ortho(0.f, float(w), 0.f, float(h), -100.f, 100.f);
    return true;
}

struct Filter {
    obs_source_t *self;
    Graphics g;
    Analyzer analyzer;
    std::mutex options_lock;
    Options settings, active;
    std::atomic<bool> panic{false};
    obs_hotkey_id hotkey = OBS_INVALID_HOTKEY_ID;
    bool processed = false, hidden = false;
    std::atomic<bool> error{false};
    int width = 0, height = 0, running = -1;
    unsigned generation = 1;
    Result visible, staged;

    explicit Filter(obs_source_t *source)
        : self(source), analyzer(std::filesystem::path(
              reinterpret_cast<const char8_t *>(obs_get_module_data_path(obs_current_module())))) {}
    ~Filter()
    {
        if (hotkey != OBS_INVALID_HOTKEY_ID) obs_hotkey_unregister(hotkey);
    }

    bool capture(obs_source_t *target, obs_source_t *parent)
    {
        int i = 0;
        while (i == running || i == visible.slot) ++i;
        auto frame = g.slots[i];
        if (!begin(frame, width, height, 0)) return false;
        uint32_t flags = obs_source_get_output_flags(target);
        if (target == parent && !(flags & (OBS_SOURCE_CUSTOM_DRAW | OBS_SOURCE_ASYNC)))
            obs_source_default_render(target);
        else
            obs_source_video_render(target);
        gs_texrender_end(frame);

        auto tex = gs_texrender_get_texture(frame);
        if (!tex || !begin(g.preview, SV_WIDTH, SV_HEIGHT, 114.f / 255.f)) return false;
        View q = sv_view(width, height);
        gs_matrix_push();
        gs_matrix_translate3f(float(q.x), float(q.y), 0);
        draw(tex, q.w, q.h);
        gs_matrix_pop();
        gs_texrender_end(g.preview);
        gs_stage_texture(g.stage, gs_texrender_get_texture(g.preview));
        staged = {};
        staged.slot = i;
        staged.sampled = Clock::now();
        staged.generation = generation;
        return true;
    }

    bool upload_mask()
    {
        uint8_t *ptr = nullptr;
        uint32_t pitch = 0;
        if (!gs_texture_map(g.mask, &ptr, &pitch)) return false;
        for (int y = 0; y < SV_HEIGHT; y++) std::memset(ptr + pitch * y, 0, SV_WIDTH);
        for (int i = 0; i < visible.count; i++) {
            Rect r = visible.masks[i];
            int x = int(r.left * float(SV_WIDTH)), top = int(r.top * float(SV_HEIGHT));
            int right = std::min<int>(int(r.right * float(SV_WIDTH)) + 1, SV_WIDTH);
            int bottom = std::min<int>(int(r.bottom * float(SV_HEIGHT)) + 1, SV_HEIGHT);
            for (int y = top; y < bottom; y++) std::memset(ptr + pitch * y + x, 255, right - x);
        }
        gs_texture_unmap(g.mask);
        return true;
    }

    bool advance(obs_source_t *target, obs_source_t *parent)
    {
        Result result;
        if (analyzer.consume(result)) {
            running = -1;
            if (result.generation == generation) {
                visible = result;
                if (visible.count && !upload_mask()) return false;
            }
        }
        // Never reuse a full-resolution texture while its preview is being checked.
        if (staged.slot >= 0 && analyzer.idle()) {
            uint8_t *ptr = nullptr;
            uint32_t stride = 0;
            if (!gs_stagesurface_map(g.stage, &ptr, &stride)) return false;
            analyzer.submit({active, sv_view(width, height), staged}, ptr, stride);
            gs_stagesurface_unmap(g.stage);
            running = staged.slot;
            staged.slot = -1;
        }
        // Replace any unsent preview so a slow worker starts with the latest frame.
        return capture(target, parent);
    }

    bool present()
    {
        if (visible.slot < 0 || Clock::now() - visible.sampled > std::chrono::milliseconds(750)) return false;
        auto tex = gs_texrender_get_texture(g.slots[visible.slot]);
        if (!tex) return false;
        if (!visible.count) {
            draw(tex, width, height);
            return true;
        }
        auto e = g.effect;
        int w = std::max(width / active.strength, 1);
        int h = std::max(height / active.strength, 1);
        vec2 step;
        vec2_set(&step, 1.f / w, 1.f / h);
        gs_effect_set_vec2(gs_effect_get_param_by_name(e, "step_uv"), &step);
        gs_effect_set_texture(gs_effect_get_param_by_name(e, "image"), tex);
        if (!begin(g.reduced, w, h, 0)) return false;
        while (gs_effect_loop(e, "Shrink")) gs_draw_sprite(tex, 0, w, h);
        gs_texrender_end(g.reduced);
        gs_effect_set_int(gs_effect_get_param_by_name(e, "style"), active.style);
        gs_effect_set_vec2(gs_effect_get_param_by_name(e, "step_uv"), &step);
        gs_effect_set_texture(gs_effect_get_param_by_name(e, "image"), tex);
        gs_effect_set_texture(gs_effect_get_param_by_name(e, "regions"), g.mask);
        gs_effect_set_texture(gs_effect_get_param_by_name(e, "blurred"), gs_texrender_get_texture(g.reduced));
        while (gs_effect_loop(e, "Compose")) gs_draw_sprite(tex, 0, width, height);
        return true;
    }

    void render()
    {
        auto target = obs_filter_get_target(self);
        auto parent = obs_filter_get_parent(self);
        if (!target || !parent) return;
        int w = int(obs_source_get_base_width(target)), h = int(obs_source_get_base_height(target));
        if (w < 1 || h < 1) return;
        Options opts;
        {
            std::lock_guard lock(options_lock);
            opts = settings;
        }
        bool dark = panic.load();
        if (width != w || height != h || active != opts || hidden != dark) {
            ++generation;
            visible = staged = {};
            width = w;
            height = h;
            hidden = dark;
            active = opts;
        }
        if (dark || !g.valid || error || analyzer.failed() || w > 8192 || h > 8192) {
            blackout(w, h);
            return;
        }
        bool srgb = gs_framebuffer_srgb_enabled();
        gs_enable_framebuffer_srgb(false);
        if (!processed) {
            processed = true;
            gs_blend_state_push();
            gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
            error = !advance(target, parent);
            gs_blend_state_pop();
            if (error) blog(LOG_ERROR, "[StreamVeil] GPU transfer failed, output blocked");
        }
        if (error || !present()) blackout(w, h);
        gs_enable_framebuffer_srgb(srgb);
    }
};

void defaults(obs_data_t *s)
{
    obs_data_set_default_int(s, "threshold", 28);
    obs_data_set_default_int(s, "padding", 30);
    obs_data_set_default_int(s, "strength", 20);
    obs_data_set_default_bool(s, "scene", true);
}

// OBS bypasses a filter that returns null from create. Keep a small handle even
// if allocation of the frame buffers or startup of the worker fails.
struct Source {
    obs_source_t *self;
    std::unique_ptr<Filter> filter;
};

void update(void *ptr, obs_data_t *s)
{
    auto &filter = static_cast<Source *>(ptr)->filter;
    if (!filter) return;
    auto &f = *filter;
    auto value = [s](const char *key, int a, int b) {
        return int(std::clamp<long long>(obs_data_get_int(s, key), a, b));
    };
    f.panic.store(obs_data_get_bool(s, "blackout"));
    std::lock_guard lock(f.options_lock);
    f.settings = {value("threshold", 10, 90) / 100.f, value("padding", 5, 80) / 100.f,
                  value("style", 0, 2), value("strength", 8, 64), obs_data_get_bool(s, "strict"),
                  obs_data_get_bool(s, "scene")};
}

void toggle(void *ptr, obs_hotkey_id, obs_hotkey_t *, bool pressed)
{
    if (!pressed) return;
    auto &f = *static_cast<Filter *>(ptr);
    bool next = !f.panic.load();
    f.panic.store(next);
    auto s = obs_data_create();
    obs_data_set_bool(s, "blackout", next);
    obs_source_update(f.self, s);
    obs_data_release(s);
    obs_source_update_properties(f.self);
}

void *create(obs_data_t *s, obs_source_t *self)
{
    auto source = new (bmalloc(sizeof(Source))) Source{self, nullptr};
    try {
        auto &f = source->filter;
        f = std::make_unique<Filter>(self);
        update(source, s);
        f->hotkey = obs_hotkey_register_source(self, "streamveil.blackout", tr("Hotkey"), toggle, f.get());
    } catch (const std::exception &err) {
        source->filter.reset();
        blog(LOG_ERROR, "[StreamVeil] Initialization failed: %s", err.what());
    }
    return source;
}

std::string status_text(void *ptr)
{
    if (!ptr) return tr("Loading");
    auto &f = static_cast<Source *>(ptr)->filter;
    if (!f || !f->g.valid || f->error) return tr("Error");
    return f->analyzer.status();
}

obs_properties_t *properties(void *ptr)
{
    auto props = obs_properties_create();
    obs_properties_add_text(props, "state", status_text(ptr).c_str(), OBS_TEXT_INFO);
    obs_properties_add_button2(props, "refresh", tr("Refresh"),
        [](obs_properties_t *p, obs_property_t *, void *f) {
            obs_property_set_description(obs_properties_get(p, "state"), status_text(f).c_str());
            return true;
        }, ptr);
    obs_properties_add_bool(props, "blackout", tr("Panic"));
    auto mode = obs_properties_add_list(props, "style", tr("Style"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(mode, tr("Blur"), 0);
    obs_property_list_add_int(mode, tr("Mosaic"), 1);
    obs_property_list_add_int(mode, tr("Solid"), 2);
    auto strength = obs_properties_add_int_slider(props, "strength", tr("Strength"), 8, 64, 1);
    obs_property_int_set_suffix(strength, " px");
    auto margin = obs_properties_add_int_slider(props, "padding", tr("Margin"), 5, 80, 1);
    obs_property_int_set_suffix(margin, "%");
    auto threshold = obs_properties_add_int_slider(props, "threshold", tr("Threshold"), 10, 90, 1);
    obs_property_int_set_suffix(threshold, "%");
    obs_property_set_long_description(threshold, tr("ThresholdTip"));
    auto scene = obs_properties_add_bool(props, "scene", tr("Scene"));
    obs_property_set_long_description(scene, tr("SceneTip"));
    auto strict = obs_properties_add_bool(props, "strict", tr("Strict"));
    obs_property_set_long_description(strict, tr("StrictTip"));
    obs_properties_add_text(props, "notice", tr("Notice"), OBS_TEXT_INFO);
    return props;
}
} // namespace

const char *obs_module_name() { return "StreamVeil"; }
const char *obs_module_description() { return tr("Description"); }
bool obs_module_load()
{
    obs_source_info info{};
    info.id = "streamveil";
    info.type = OBS_SOURCE_TYPE_FILTER;
    info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW;
    info.get_name = [](void *) { return tr("Name"); };
    info.create = create;
    info.destroy = [](void *ptr) {
        static_cast<Source *>(ptr)->~Source();
        bfree(ptr);
    };
    info.update = update;
    info.get_defaults = defaults;
    info.get_properties = properties;
    info.video_tick = [](void *ptr, float) {
        if (auto &f = static_cast<Source *>(ptr)->filter) f->processed = false;
    };
    info.video_render = [](void *ptr, gs_effect_t *) {
        auto &source = *static_cast<Source *>(ptr);
        if (source.filter) source.filter->render();
        else if (auto target = obs_filter_get_target(source.self))
            blackout(obs_source_get_base_width(target), obs_source_get_base_height(target));
    };
    obs_register_source(&info);
    return true;
}

void obs_module_unload() { close_runtime(); }
