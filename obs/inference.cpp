#include "inference.hpp"

#define ORT_API_MANUAL_INIT
#include <windows.h>
#include <dxgi.h>
#include <wrl/client.h>
#include <onnxruntime_cxx_api.h>
#include <dml_provider_factory.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
#include <mutex>
#include <stdexcept>

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

namespace streamveil {
namespace {
struct Library {
    HMODULE handle;
    explicit Library(const fs::path &path)
    {
        handle = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!handle) throw std::runtime_error("Cannot load " + path.filename().string() +
                                              " (Windows " + std::to_string(GetLastError()) + ")");
    }
    ~Library() { FreeLibrary(handle); }
};

struct Runtime {
    Library dml, ort;
    Ort::Env env{nullptr};
    const OrtDmlApi *api = nullptr;
    struct Adapter { int index; SIZE_T memory; std::string name; };
    std::vector<Adapter> adapters;

    explicit Runtime(const fs::path &dir) : dml(dir / "DirectML.dll"), ort(dir / "onnxruntime.dll")
    {
        auto get = reinterpret_cast<decltype(&OrtGetApiBase)>(GetProcAddress(ort.handle, "OrtGetApiBase"));
        auto table = get ? get()->GetApi(ORT_API_VERSION) : nullptr;
        if (!table) throw std::runtime_error("Unexpected ONNX Runtime version");
        Ort::InitApi(table);
        env = Ort::Env(ORT_LOGGING_LEVEL_ERROR, "streamveil");
        env.DisableTelemetryEvents();
        const void *provider = nullptr;
        Ort::ThrowOnError(table->GetExecutionProviderApi("DML", ORT_API_VERSION, &provider));
        api = static_cast<const OrtDmlApi *>(provider);
        ComPtr<IDXGIFactory1> factory;
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
            throw std::runtime_error("DXGI unavailable");
        for (UINT i = 0;; i++) {
            ComPtr<IDXGIAdapter1> gpu;
            if (FAILED(factory->EnumAdapters1(i, &gpu))) break;
            DXGI_ADAPTER_DESC1 desc{};
            if (FAILED(gpu->GetDesc1(&desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) continue;
            char name[512]{};
            WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof(name), nullptr, nullptr);
            adapters.push_back({int(i), desc.DedicatedVideoMemory, name});
        }
        if (adapters.empty() || !api) throw std::runtime_error("DirectML hardware unavailable");
        std::stable_sort(adapters.begin(), adapters.end(), [](const auto &a, const auto &b) {
            return a.memory > b.memory;
        });
    }

    enum class Input { Fixed, Context, Rating, Scene, Text, Read };
    Ort::Session load(const fs::path &path, Input input, int device)
    {
        Ort::SessionOptions opt;
        opt.DisableMemPattern().SetExecutionMode(ORT_SEQUENTIAL).SetIntraOpNumThreads(1);
        opt.AddConfigEntry("session.disable_cpu_ep_fallback", "1");
        if (input == Input::Scene) {
            opt.AddFreeDimensionOverrideByName("batch_size", 1);
        } else if (input == Input::Text || input == Input::Read) {
            bool text = input == Input::Text;
            opt.AddFreeDimensionOverrideByName("DynamicDimension.0", text ? 1 : SV_BATCH);
            opt.AddFreeDimensionOverrideByName("DynamicDimension.1", text ? SV_DOC_H : SV_WORD_W);
            if (text) opt.AddFreeDimensionOverrideByName("DynamicDimension.2", SV_DOC_W);
        } else if (input != Input::Fixed) {
            const int side = input == Input::Context ? SV_SIDE : SV_RATING_SIDE;
            opt.AddFreeDimensionOverrideByName(side == SV_SIDE ? "batch_size" : "batch", 1);
            if (side == SV_SIDE) opt.AddFreeDimensionOverrideByName("num_channels", 3);
            opt.AddFreeDimensionOverrideByName("width", side);
            opt.AddFreeDimensionOverrideByName("height", side);
        }
        Ort::ThrowOnError(api->SessionOptionsAppendExecutionProvider_DML(opt, device));
        return Ort::Session(env, path.c_str(), opt);
    }
};

std::mutex runtime_mutex;
std::shared_ptr<Runtime> global_runtime;
std::shared_ptr<Runtime> runtime(const fs::path &data)
{
    std::lock_guard lock(runtime_mutex);
    if (!global_runtime) global_runtime = std::make_shared<Runtime>(fs::absolute(data / "runtime"));
    return global_runtime;
}

template <size_t N, size_t M, size_t D>
void infer(Ort::Session &session, const Ort::MemoryInfo &memory, const char *input, const char *output,
           float (&src)[N], float (&dst)[M], int w, int h, std::array<int64_t, D> shape, int batch = 1)
{
    int64_t dims[] = {batch, 3, h, w};
    size_t input_count = size_t(w) * h * 3 * batch, output_count = 1;
    for (auto dim : shape) output_count *= size_t(dim);
    if (input_count > N || output_count > M) throw std::runtime_error("Invalid model dimensions");
    auto x = Ort::Value::CreateTensor<float>(memory, src, input_count, dims, 4);
    auto y = Ort::Value::CreateTensor<float>(memory, dst, output_count, shape.data(), D);
    session.Run(Ort::RunOptions{nullptr}, &input, &x, 1, &output, &y, 1);
    if (!std::all_of(dst, dst + output_count, [](float value) { return std::isfinite(value); }))
        throw std::runtime_error("Invalid model result");
}
} // namespace

struct Inference::Impl {
    std::shared_ptr<Runtime> rt;
    std::string adapter;
    Ort::Session detector{nullptr}, guard{nullptr}, rating{nullptr}, scene{nullptr};
    Ort::Session blood{nullptr}, second{nullptr}, text{nullptr}, read{nullptr};
    std::mutex inference_lock;
    Ort::MemoryInfo memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);

    explicit Impl(const fs::path &data) : rt(runtime(data))
    {
        for (auto file : {"big.onnx", "mobile.onnx", "rating.onnx", "scene.onnx",
                          "blood.onnx", "hot.onnx", "text.onnx", "read.onnx"})
            if (!fs::is_regular_file(data / file)) throw std::runtime_error("Model file missing");
        for (const auto &gpu : rt->adapters) {
            try {
                using Input = Runtime::Input;
                detector = rt->load(data / "big.onnx", Input::Fixed, gpu.index);
                guard = rt->load(data / "mobile.onnx", Input::Context, gpu.index);
                rating = rt->load(data / "rating.onnx", Input::Rating, gpu.index);
                scene = rt->load(data / "scene.onnx", Input::Scene, gpu.index);
                blood = rt->load(data / "blood.onnx", Input::Fixed, gpu.index);
                second = rt->load(data / "hot.onnx", Input::Fixed, gpu.index);
                text = rt->load(data / "text.onnx", Input::Text, gpu.index);
                read = rt->load(data / "read.onnx", Input::Read, gpu.index);
                adapter = gpu.name;
                return;
            } catch (const Ort::Exception &) {
                if (&gpu == &rt->adapters.back()) throw;
            }
        }
        throw std::runtime_error("DirectML hardware unavailable");
    }
};

Inference::Inference(const fs::path &data)
{
    // Multiple protected OBS scenes use one set of GPU weights. DirectML
    // disallows concurrent Run calls on the same session.
    static std::mutex loading;
    static std::weak_ptr<Impl> sessions;
    static fs::path directory;
    std::lock_guard lock(loading);
    if (directory == data) impl = sessions.lock();
    if (!impl) {
        impl = std::make_shared<Impl>(data);
        directory = data;
        sessions = impl;
    }
}
Inference::~Inference() = default;
std::string Inference::adapter() const { return impl->adapter; }

int Inference::run(Veil &v, View view, const Options &opts, int elapsed, int cues,
                   const unsigned char *detail_rgba)
{
    std::lock_guard lock(impl->inference_lock);
    sv_select(&v, opts.categories);
    if (!(opts.categories & (SV_BODY | SV_BLOOD))) return 0;
    sv_prepare(&v, view, elapsed);
    int crops = 0;
    if (opts.categories & SV_BODY) {
        infer(impl->detector, impl->memory, "images", "output0", v.image, v.predictions, SV_WIDTH, SV_HEIGHT,
              std::array<int64_t, 3>{1, SV_PLANES, SV_ANCHORS});
        if (opts.categories & SV_SECOND) {
            sv_second_input(&v);
            infer(impl->second, impl->memory, "images", "output0", v.second, v.auxiliary, SV_HOT_SIDE, SV_HOT_SIDE,
                  std::array<int64_t, 3>{1, SV_HOT_PLANES, SV_HOT_ANCHORS});
            sv_fuse(&v, opts.threshold);
        }
        crops = sv_decode(&v, opts.threshold, opts.strict);
    }
    auto classify = [&] {
        infer(impl->guard, impl->memory, "pixel_values", "logits", v.patch, v.logits, SV_SIDE, SV_SIDE,
              std::array<int64_t, 2>{1, SV_CLASSES});
    };
    auto rate = [&] {
        infer(impl->rating, impl->memory, "input", "output", v.patch, v.logits, SV_RATING_SIDE, SV_RATING_SIDE,
              std::array<int64_t, 2>{1, 3});
    };
    auto scene = [&] {
        infer(impl->scene, impl->memory, "image", "probabilities", v.patch, v.logits, SV_SIDE, SV_SIDE,
              std::array<int64_t, 2>{1, 3});
    };
    for (int i = 0; i < crops; i++) {
        sv_crop(&v, i);
        classify();
        sv_classify(&v, i);
        if (sv_rating_input(&v, i, opts.strict)) {
            rate();
            sv_rate(&v, i);
        }
        if (sv_people_input(&v, i, opts.strict)) {
            scene();
            sv_people_check(&v, i);
        }
    }
    int masks = (opts.categories & SV_BODY) ? sv_finish(&v, opts.padding, elapsed, opts.strict) : 0;
    if (opts.categories & SV_BLOOD) {
        sv_blood_input(&v);
        infer(impl->blood, impl->memory, "frame", "blood", v.patch, v.logits, SV_BLOOD_W, SV_BLOOD_H,
              std::array<int64_t, 2>{1, SV_HEAT + 1});
        const int regions = sv_blood_detect(&v);
        for (int i = 0; i < regions; i++) {
            sv_blood_crop(&v, i);
            classify();
            masks = sv_blood_finish(&v, masks, i);
        }
    }
    if (!sv_scene_needed(&v, masks)) return masks;
    v.detail_rgba = detail_rgba;
    sv_scene_input(&v);
    int decision = SV_CLEAR, detail = 0;
    do {
        scene();
        decision = sv_scene_check(&v);
        if (decision == SV_CONTEXT) {
            classify();
            decision = sv_scene_confirm(&v);
        }
        if (decision == SV_RATING) {
            rate();
            decision = sv_scene_rate(&v);
        }
    } while (decision == SV_CLEAR && sv_detail_input(&v, detail++));
    return sv_combine(&v, masks, decision, elapsed, cues);
}

void Inference::redact(Privacy &p, int mode)
{
    if (!mode) {
        if (p.mode) sv_private_reset(&p);
        return;
    }
    if (sv_private_match(&p, mode) >= 0) return;
    if (mode & (SV_PRIVATE | SV_ALL_TEXT | SV_WEB)) {
        sv_private_input(&p);
        std::lock_guard lock(impl->inference_lock);
        infer(impl->text, impl->memory, "x", "fetch_name_0", p.image, p.scores, SV_DOC_W, SV_DOC_H,
              std::array<int64_t, 4>{1, 1, SV_DOC_H, SV_DOC_W});
    }
    sv_lines(&p, mode);
    while (sv_batch(&p)) {
        std::lock_guard lock(impl->inference_lock);
        infer(impl->read, impl->memory, "x", "fetch_name_0", p.words, p.values, SV_WORD_W, SV_WORD_H,
              std::array<int64_t, 3>{SV_BATCH, SV_STEPS, SV_SYMBOLS}, SV_BATCH);
        sv_recognize(&p);
    }
    sv_redact(&p);
}

void close_runtime()
{
    std::lock_guard lock(runtime_mutex);
    global_runtime.reset();
}
}
