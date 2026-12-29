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

    enum class Input { Detector, Context, Rating, Scene };
    Ort::Session load(const fs::path &path, Input input, int device)
    {
        Ort::SessionOptions opt;
        opt.DisableMemPattern().SetExecutionMode(ORT_SEQUENTIAL).SetIntraOpNumThreads(1);
        opt.AddConfigEntry("session.disable_cpu_ep_fallback", "1");
        if (input == Input::Scene) {
            opt.AddFreeDimensionOverrideByName("batch_size", 1);
        } else if (input != Input::Detector) {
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
           float (&src)[N], float (&dst)[M], int w, int h, std::array<int64_t, D> shape)
{
    int64_t dims[] = {1, 3, h, w};
    size_t input_count = size_t(w) * h * 3, output_count = 1;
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
    Ort::MemoryInfo memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);

    explicit Impl(const fs::path &data) : rt(runtime(data))
    {
        if (!fs::is_regular_file(data / "big.onnx") || !fs::is_regular_file(data / "mobile.onnx") ||
            !fs::is_regular_file(data / "rating.onnx") || !fs::is_regular_file(data / "scene.onnx"))
            throw std::runtime_error("Model file missing");
        for (const auto &gpu : rt->adapters) {
            try {
                auto first = rt->load(data / "big.onnx", Runtime::Input::Detector, gpu.index);
                auto second = rt->load(data / "mobile.onnx", Runtime::Input::Context, gpu.index);
                auto third = rt->load(data / "rating.onnx", Runtime::Input::Rating, gpu.index);
                auto fourth = rt->load(data / "scene.onnx", Runtime::Input::Scene, gpu.index);
                detector = std::move(first);
                guard = std::move(second);
                rating = std::move(third);
                scene = std::move(fourth);
                adapter = gpu.name;
                return;
            } catch (const Ort::Exception &) {
                if (&gpu == &rt->adapters.back()) throw;
            }
        }
        throw std::runtime_error("DirectML hardware unavailable");
    }
};

Inference::Inference(const fs::path &data) : impl(std::make_unique<Impl>(data)) {}
Inference::~Inference() = default;
std::string Inference::adapter() const { return impl->adapter; }

int Inference::run(Veil &v, View view, const Options &opts, int elapsed)
{
    sv_prepare(&v, view, elapsed);
    infer(impl->detector, impl->memory, "images", "output0", v.image, v.predictions, SV_WIDTH, SV_HEIGHT,
          std::array<int64_t, 3>{1, SV_PLANES, SV_ANCHORS});
    const int crops = sv_decode(&v, opts.threshold, opts.strict);
    auto classify = [&] {
        infer(impl->guard, impl->memory, "pixel_values", "logits", v.patch, v.logits, SV_SIDE, SV_SIDE,
              std::array<int64_t, 2>{1, SV_CLASSES});
    };
    auto rate = [&] {
        infer(impl->rating, impl->memory, "input", "output", v.patch, v.logits, SV_RATING_SIDE, SV_RATING_SIDE,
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
    }
    int masks = sv_finish(&v, opts.padding, elapsed, opts.strict);
    if (masks || !opts.scene) return masks;
    sv_scene_input(&v);
    infer(impl->scene, impl->memory, "image", "probabilities", v.patch, v.logits, SV_SIDE, SV_SIDE,
          std::array<int64_t, 2>{1, 3});
    int decision = sv_scene_check(&v);
    if (decision == SV_CONTEXT) {
        classify();
        decision = sv_scene_confirm(&v);
    }
    if (decision == SV_RATING) {
        rate();
        decision = sv_scene_rate(&v);
    }
    return decision;
}

void close_runtime()
{
    std::lock_guard lock(runtime_mutex);
    global_runtime.reset();
}
}
