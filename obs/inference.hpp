#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include "privacy.h"

namespace streamveil {
struct Options {
    float threshold = .28f;
    float padding = .30f;
    int style = 0;
    int strength = 20;
    bool strict = false;
    int categories = SV_DEFAULT;
    int privacy = SV_PRIVATE | SV_QR;
    int x = 0, y = 0, w = 0, h = 0;
    bool pin = false;
    bool operator==(const Options &) const = default;
};

class Inference {
    struct Impl;
    std::shared_ptr<Impl> impl;
public:
    explicit Inference(const std::filesystem::path &data);
    ~Inference();
    std::string adapter() const;
    int run(Veil &, View, const Options &, int elapsed_ms);
    void redact(Privacy &, int mode);
};

void close_runtime();
}
