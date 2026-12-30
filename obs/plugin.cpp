#include <obs-module.h>
#include <graphics/vec2.h>
#include <graphics/vec4.h>
#include <util/platform.h>
#include "inference.hpp"
#include "scene.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>
#include <windows.h>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("streamveil", "en-US")
OBS_MODULE_AUTHOR("ShiroKSH")

namespace {
using namespace streamveil;
using Clock = std::chrono::steady_clock;
const char *tr(const char *text) { return obs_module_text(text); }

struct Result {
    Rect masks[SV_MAX_BOXES];
    Locks locks{};
    int count = 0;
    bool broad = false;
    int slot = -1;
    unsigned generation = 0;
    Clock::time_point sampled{};
};

struct Job {
    Options opts;
    View view;
    Result frame;
    Header header;
};

class Analyzer {
    enum class State { Loading, Idle, Queued, Busy, Done, Failed };
    std::mutex mutex;
    std::condition_variable wake;
    State state = State::Loading;
    bool stop = false;
    std::unique_ptr<Veil> frame;
    std::unique_ptr<Privacy> privacy;
    std::unique_ptr<Privacy> upper;
    Job job{};
    std::string gpu;
    int ms = 0;
    std::thread thread;

    void run(const std::filesystem::path &data) noexcept
    {
        try {
            Inference detector(data);
            frame = std::make_unique<Veil>();
            privacy = std::make_unique<Privacy>();
            upper = std::make_unique<Privacy>();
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
                int elapsed = 1000;
                if (generation == job.frame.generation && last != Clock::time_point{})
                    elapsed = int(std::chrono::duration_cast<std::chrono::milliseconds>(job.frame.sampled - last).count());
                if (generation != job.frame.generation) sv_reset(frame.get());
                generation = job.frame.generation;
                last = job.frame.sampled;
                detector.redact(*privacy, job.opts.privacy);
                int mode = job.header.count ? (job.opts.privacy & ~SV_QR) | SV_HEADER : 0;
                detector.redact(*upper, mode);
                job.frame.count = detector.run(*frame, job.view, job.opts, elapsed,
                                               std::max(privacy->cues, upper->cues),
                                               job.opts.privacy ? privacy->rgba : nullptr);
                job.frame.broad = frame->broad && job.frame.count;
                std::copy_n(frame->masks, job.frame.count, job.frame.masks);
                job.frame.locks = privacy->locks;
                if (mode) sv_header_locks(&job.header, &upper->locks, &job.frame.locks);
                const auto &o = job.opts;
                if (o.pin && o.w && o.h)
                    sv_lock(&job.frame.locks, {o.x * .01f, o.y * .01f, (o.x + o.w) * .01f, (o.y + o.h) * .01f});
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
    void submit(Job next, const uint8_t *rgba, uint32_t stride, const uint8_t *document, uint32_t pitch,
                const uint8_t *header, uint32_t line)
    {
        std::lock_guard lock(mutex);
        for (int y = 0; y < SV_HEIGHT; y++)
            std::memcpy(frame->rgba + y * SV_WIDTH * 4, rgba + y * stride, SV_WIDTH * 4);
        if (document) {
            for (int y = 0; y < SV_DOC_H; y++)
                std::memcpy(privacy->rgba + y * SV_DOC_W * 4, document + y * pitch, SV_DOC_W * 4);
        }
        if (header) {
            for (int y = 0; y < SV_DOC_H; y++)
                std::memcpy(upper->rgba + y * SV_DOC_W * 4, header + y * line, SV_DOC_W * 4);
        }
        job = next;
        state = State::Queued;
        wake.notify_one();
    }
};

struct Graphics {
    gs_texrender_t *slots[3]{};
    gs_texrender_t *preview = nullptr, *reduced = nullptr, *document = nullptr;
    gs_stagesurf_t *stage = nullptr, *text = nullptr, *header = nullptr;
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
        document = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
        text = gs_stagesurface_create(SV_DOC_W, SV_DOC_H, GS_RGBA);
        header = gs_stagesurface_create(SV_DOC_W, SV_DOC_H, GS_RGBA);
        mask = gs_texture_create(SV_WIDTH, SV_HEIGHT, GS_R8, 1, nullptr, GS_DYNAMIC);
        char *path = obs_module_file("veil.effect"), *errors = nullptr;
        if (path) effect = gs_effect_create_from_file(path, &errors);
        valid = slots[0] && slots[1] && slots[2] && preview && reduced && stage && mask && effect && document && text && header;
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
        gs_texrender_destroy(document);
        gs_stagesurface_destroy(text);
        gs_stagesurface_destroy(header);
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
    bool holding = false;
    Clock::time_point resume_until{};
    WindowGuard guard;
    std::atomic<GuardAction> guarded{GuardAction::Live};
    std::atomic<bool> error{false};
    int width = 0, height = 0, running = -1;
    unsigned generation = 1;
    Result visible, staged;
    Header header{};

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
        if (active.privacy) {
            if (!begin(g.document, SV_DOC_W, SV_DOC_H, 0)) return false;
            draw(tex, SV_DOC_W, SV_DOC_H);
            gs_texrender_end(g.document);
            gs_stage_texture(g.text, gs_texrender_get_texture(g.document));
            if (header.count) {
                if (!begin(g.document, SV_DOC_W, SV_DOC_H, 0)) return false;
                auto e = obs_get_base_effect(OBS_EFFECT_DEFAULT);
                gs_effect_set_texture(gs_effect_get_param_by_name(e, "image"), tex);
                while (gs_effect_loop(e, "Draw")) {
                    for (int j = 0; j < header.count; ++j) {
                        auto [s, d] = header.tiles[j];
                        gs_matrix_push();
                        gs_matrix_translate3f(float(d.x), float(d.y), 0);
                        gs_matrix_scale3f(float(d.w)/s.w, float(d.h)/s.h, 1);
                        gs_draw_sprite_subregion(tex, 0, s.x, s.y, s.w, s.h);
                        gs_matrix_pop();
                    }
                }
                gs_texrender_end(g.document);
                gs_stage_texture(g.header, gs_texrender_get_texture(g.document));
            }
        }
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
        for (int i = 0; i < visible.count + visible.locks.count; i++) {
            bool solid = i >= visible.count;
            Rect r = solid ? visible.locks.boxes[i - visible.count] : visible.masks[i];
            int x = int(r.left * float(SV_WIDTH)), top = int(r.top * float(SV_HEIGHT));
            int right = std::min<int>(int(r.right * float(SV_WIDTH)) + 1, SV_WIDTH);
            int bottom = std::min<int>(int(r.bottom * float(SV_HEIGHT)) + 1, SV_HEIGHT);
            for (int y = top; y < bottom; y++) std::memset(ptr + pitch * y + x, solid ? 255 : 127, right - x);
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
                resume_until = {};
                if ((visible.count || visible.locks.count) && !upload_mask()) return false;
            }
        }
        // Never reuse a full-resolution texture while its preview is being checked.
        if (staged.slot >= 0 && analyzer.idle()) {
            uint8_t *ptr = nullptr;
            uint32_t stride = 0;
            if (!gs_stagesurface_map(g.stage, &ptr, &stride)) return false;
            uint8_t *document = nullptr;
            uint32_t pitch = 0;
            if (active.privacy && !gs_stagesurface_map(g.text, &document, &pitch)) {
                gs_stagesurface_unmap(g.stage);
                return false;
            }
            uint8_t *upper = nullptr;
            uint32_t line = 0;
            if (header.count && !gs_stagesurface_map(g.header, &upper, &line)) {
                gs_stagesurface_unmap(g.text);
                gs_stagesurface_unmap(g.stage);
                return false;
            }
            analyzer.submit({active, sv_view(width, height), staged, header}, ptr, stride, document, pitch, upper, line);
            if (header.count) gs_stagesurface_unmap(g.header);
            if (active.privacy) gs_stagesurface_unmap(g.text);
            gs_stagesurface_unmap(g.stage);
            running = staged.slot;
            staged.slot = -1;
        }
        // Replace any unsent preview so a slow worker starts with the latest frame.
        return capture(target, parent);
    }

    bool present()
    {
        if (visible.slot < 0) return false;
        const auto now = Clock::now();
        if (!holding && now >= resume_until && now - visible.sampled > std::chrono::milliseconds(750)) return false;
        auto tex = gs_texrender_get_texture(g.slots[visible.slot]);
        if (!tex) return false;
        if (!visible.count && !visible.locks.count) {
            draw(tex, width, height);
            return true;
        }
        auto e = g.effect;
        int strength = visible.broad ? std::max(active.strength, std::min(width, height) / 18) : active.strength;
        int w = std::max(width / strength, 1);
        int h = std::max(height / strength, 1);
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

    static void inspect_source(obs_source_t *, obs_source_t *source, void *ptr)
    {
        auto &g = *static_cast<WindowGuard *>(ptr);
        const char *id = obs_source_get_unversioned_id(source);
        if (!id) return;
        bool desktop = !strcmp(id, "monitor_capture");
        if (!desktop && strcmp(id, "window_capture") && strcmp(id, "game_capture")) return;
        auto data = obs_source_get_settings(source);
        if (desktop) g.capture_desktop(obs_data_get_string(data, "monitor_id"));
        else g.capture_window(obs_data_get_string(data, "window"));
        obs_data_release(data);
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
        if (!processed || active.windows != opts.windows) {
            guard.begin(opts.windows);
            if (opts.windows.telegram || opts.windows.switcher) {
                inspect_source(nullptr, parent, &guard);
                obs_source_enum_active_tree(parent, inspect_source, &guard);
            }
            guarded = guard.action();
        }
        const GuardAction action = guarded.load();
        const bool dark = panic.load() || action == GuardAction::Block;
        const bool hold = !dark && action == GuardAction::Hold;
        if (width != w || height != h || active != opts || hidden != dark) {
            ++generation;
            visible = staged = {};
            resume_until = {};
            width = w;
            height = h;
            hidden = dark;
            active = opts;
            header = sv_header(w, h, active.fine ? active.privacy : 0);
        } else if (hold != holding) {
            // Discard queued work across a switch. Keep the approved texture
            // paired with its existing masks until the first new result.
            ++generation;
            staged = {};
            const auto now = Clock::now();
            if (hold && now >= resume_until && now - visible.sampled > std::chrono::milliseconds(750))
                visible = {};
            resume_until = hold ? Clock::time_point{} : now + std::chrono::milliseconds(350);
        }
        holding = hold;
        if (dark || !g.valid || error || analyzer.failed() || w > 8192 || h > 8192) {
            processed = true;
            blackout(w, h);
            return;
        }
        bool srgb = gs_framebuffer_srgb_enabled();
        gs_enable_framebuffer_srgb(false);
        if (!processed) {
            processed = true;
            gs_blend_state_push();
            gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
            if (!holding) error = !advance(target, parent);
            gs_blend_state_pop();
            if (error) blog(LOG_ERROR, "[StreamVeil] GPU transfer failed, output blocked");
        }
        if (error || !present()) blackout(w, h);
        gs_enable_framebuffer_srgb(srgb);
    }
};

struct Choice { const char *key, *title; int flag; };

constexpr Choice subjects[] = {{"chest", "Chest", SV_CHEST}, {"nipples", "Nipples", SV_NIPPLES},
    {"female", "Female", SV_FEMALE}, {"male", "Male", SV_MALE}, {"rear", "Rear", SV_REAR},
    {"torso", "Torso", SV_TORSO}, {"clothing", "Clothing", SV_CLOTHING},
    {"second", "Second", SV_SECOND}, {"scene", "Scene", SV_ADULT}, {"pages", "Pages", SV_PAGES}};
constexpr Choice violence[] = {{"blood", "Blood", SV_BLOOD}, {"violence", "Violence", SV_VIOLENCE}};
constexpr Choice private_data[] = {{"password", "Password", SV_PASSWORD}, {"keys", "Keys", SV_KEYS},
    {"ip", "IP", SV_IP}, {"email", "Email", SV_EMAIL}, {"phone", "Phone", SV_PHONE},
    {"numbers", "Numbers", SV_NUMBERS}, {"identity", "Identity", SV_IDENTITY}};

void defaults(obs_data_t *s)
{
    obs_data_set_default_int(s, "threshold", 28);
    obs_data_set_default_int(s, "padding", 30);
    obs_data_set_default_int(s, "strength", 20);
    for (auto item : subjects) obs_data_set_default_bool(s, item.key, item.flag & SV_DEFAULT);
    for (auto item : violence) obs_data_set_default_bool(s, item.key, true);
    for (auto item : private_data) obs_data_set_default_bool(s, item.key, true);
    obs_data_set_default_int(s, "privacy", 1);
    obs_data_set_default_bool(s, "qr", true);
    obs_data_set_default_bool(s, "sites", true);
    obs_data_set_default_bool(s, "gambling", true);
    obs_data_set_default_bool(s, "fine", true);
    obs_data_set_default_bool(s, "telegram", true);
    obs_data_set_default_bool(s, "switcher", true);
    obs_data_set_default_int(s, "zone_width", 25);
    obs_data_set_default_int(s, "zone_height", 10);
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
    auto flags = [s](const auto &choices) {
        int mask = 0;
        for (auto item : choices)
            if (obs_data_get_bool(s, item.key)) mask |= item.flag;
        return mask;
    };
    int privacy = value("privacy", 0, 2);
    int data = privacy == 2 ? SV_ALL_TEXT : privacy == 1 ? flags(private_data) : 0;
    if (obs_data_get_bool(s, "qr")) data |= SV_QR;
    if (obs_data_get_bool(s, "sites")) data |= SV_SITES;
    if (obs_data_get_bool(s, "gambling")) data |= SV_GAMBLING;
    std::lock_guard lock(f.options_lock);
    f.settings = {value("threshold", 10, 90) / 100.f, value("padding", 5, 80) / 100.f,
                  value("style", 0, 2), value("strength", 8, 64), obs_data_get_bool(s, "strict"),
                  flags(subjects) | flags(violence),
                  data,
                  value("zone_x", 0, 99), value("zone_y", 0, 99),
                  value("zone_width", 1, 100), value("zone_height", 1, 100),
                  obs_data_get_bool(s, "pin"),
                  {obs_data_get_bool(s, "telegram"), obs_data_get_bool(s, "switcher"),
                   DWORD(value("telegram_pid", 0, INT_MAX))}, obs_data_get_bool(s, "fine")};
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
    if (f->guarded.load() != GuardAction::Live && !f->analyzer.failed()) return tr("Protected");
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
    auto windows = obs_properties_create();
    auto telegram = obs_properties_add_bool(windows, "telegram", tr("Telegram"));
    obs_property_set_long_description(telegram, tr("TelegramTip"));
    auto pid = obs_properties_add_int(windows, "telegram_pid", tr("ClientPID"), 0, INT_MAX, 1);
    obs_property_set_long_description(pid, tr("ClientTip"));
    obs_property_set_modified_callback(telegram, [](obs_properties_t *p, obs_property_t *, obs_data_t *s) {
        obs_property_set_enabled(obs_properties_get(p, "telegram_pid"), obs_data_get_bool(s, "telegram"));
        return true;
    });
    auto switcher = obs_properties_add_bool(windows, "switcher", tr("Switcher"));
    obs_property_set_long_description(switcher, tr("SwitcherTip"));
    obs_properties_add_group(props, "windows", tr("Windows"), OBS_GROUP_NORMAL, windows);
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
    auto group = [props](const char *key, const char *title, const auto &choices) {
        auto section = obs_properties_create();
        for (auto item : choices) obs_properties_add_bool(section, item.key, tr(item.title));
        obs_properties_add_group(props, key, tr(title), OBS_GROUP_NORMAL, section);
        return section;
    };
    auto body = group("subjects", "Body", subjects);
    obs_property_set_long_description(obs_properties_get(body, "scene"), tr("SceneTip"));
    obs_property_set_long_description(obs_properties_get(body, "pages"), tr("PagesTip"));
    auto dependencies = [](obs_properties_t *p, obs_property_t *, obs_data_t *s) {
        bool all = true;
        for (auto item : subjects) {
            if (item.flag & SV_EXPOSED) all &= obs_data_get_bool(s, item.key);
        }
        if (auto adult = obs_properties_get(p, "scene")) obs_property_set_enabled(adult, all);
        if (auto pages = obs_properties_get(p, "pages"))
            obs_property_set_enabled(pages, all && obs_data_get_bool(s, "scene"));
        if (auto gore = obs_properties_get(p, "violence"))
            obs_property_set_enabled(gore, obs_data_get_bool(s, "blood"));
        return true;
    };
    for (auto item : subjects)
        if (item.flag & (SV_EXPOSED | SV_ADULT))
            obs_property_set_modified_callback(obs_properties_get(body, item.key), dependencies);
    auto strict = obs_properties_add_bool(body, "strict", tr("Strict"));
    obs_property_set_long_description(strict, tr("StrictTip"));
    auto graphic = group("injuries", "Graphic", violence);
    obs_property_set_long_description(obs_properties_get(graphic, "violence"), tr("ViolenceTip"));
    obs_property_set_modified_callback(obs_properties_get(graphic, "blood"), dependencies);
    auto privacy = obs_properties_add_list(props, "privacy", tr("Privacy"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(privacy, tr("Off"), 0);
    obs_property_list_add_int(privacy, tr("Selected"), 1);
    obs_property_list_add_int(privacy, tr("All"), 2);
    group("fields", "Fields", private_data);
    obs_property_set_modified_callback(privacy, [](obs_properties_t *p, obs_property_t *, obs_data_t *s) {
        obs_property_set_visible(obs_properties_get(p, "fields"), obs_data_get_int(s, "privacy") == 1);
        return true;
    });
    auto qr = obs_properties_add_bool(props, "qr", tr("QR"));
    obs_property_set_long_description(qr, tr("QRTip"));
    auto sites = obs_properties_add_bool(props, "sites", tr("Sites"));
    obs_property_set_long_description(sites, tr("SitesTip"));
    auto gambling = obs_properties_add_bool(props, "gambling", tr("Gambling"));
    obs_property_set_long_description(gambling, tr("GamblingTip"));
    auto fine = obs_properties_add_bool(props, "fine", tr("Fine"));
    obs_property_set_long_description(fine, tr("FineTip"));
    auto pin = obs_properties_create();
    auto slider = [pin](const char *key, const char *title, int min) {
        auto prop = obs_properties_add_int_slider(pin, key, tr(title), min, 99 + min, 1);
        obs_property_int_set_suffix(prop, "%");
    };
    slider("zone_x", "Left", 0);
    slider("zone_y", "Top", 0);
    slider("zone_width", "Width", 1);
    slider("zone_height", "Height", 1);
    obs_properties_add_group(props, "pin", tr("Zone"), OBS_GROUP_CHECKABLE, pin);
    obs_properties_add_text(props, "notice", tr("Notice"), OBS_TEXT_INFO);
    return props;
}
void add_scene_command()
{
    // The frontend is absent in standalone libobs hosts.
    auto frontend = GetModuleHandleW(L"obs-frontend-api.dll");
    if (!frontend) return;
    using Menu = void (*)(const char *, void (*)(void *), void *);
    using Current = obs_source_t *(*)();
    using Open = void (*)(obs_source_t *);
    auto menu = reinterpret_cast<Menu>(GetProcAddress(frontend, "obs_frontend_add_tools_menu_item"));
    static auto current = reinterpret_cast<Current>(GetProcAddress(frontend, "obs_frontend_get_current_scene"));
    static auto open_filters = reinterpret_cast<Open>(GetProcAddress(frontend, "obs_frontend_open_source_filters"));
    if (!menu || !current || !open_filters) return;
    menu(tr("Protect"), [](void *) {
        auto scene = current();
        if (!scene) return;
        if (protect_scene(scene)) open_filters(scene);
        else blog(LOG_ERROR, "[StreamVeil] Unable to attach the scene filter");
        obs_source_release(scene);
    }, nullptr);
}
} // namespace

const char *obs_module_name() { return "StreamVeil Live"; }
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
    add_scene_command();
    return true;
}

void obs_module_unload() { close_runtime(); }
