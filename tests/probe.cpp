#include "inference.hpp"
#include <fcntl.h>
#include <io.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <cmath>

using namespace streamveil;

// Consume one already-letterboxed RGBA preview at a time without storing source images.
int wmain(int argc, wchar_t **argv)
{
    if (argc < 4) {
        fputs("probe DATA WIDTH HEIGHT [threshold] [strict] [interval-ms] [scene] [categories]\n", stderr);
        return 2;
    }
    try {
        const View view = sv_view(_wtoi(argv[2]), _wtoi(argv[3]));
        if (!view.w || !view.h) return 2;
        Options opts;
        if (argc > 4) opts.threshold = float(_wtof(argv[4]));
        if (argc > 5) opts.strict = _wtoi(argv[5]) != 0;
        const int interval = argc > 6 ? _wtoi(argv[6]) : 250;
        if (argc > 7 && !_wtoi(argv[7])) opts.categories &= ~(SV_ADULT | SV_VIOLENCE);
        if (argc > 8) opts.categories = _wtoi(argv[8]);
        _setmode(_fileno(stdin), _O_BINARY);
        Inference detector(argv[1]);
        fprintf(stderr, "DirectML %s\n", detector.adapter().c_str());
        auto v = std::make_unique<Veil>();
        while (true) {
            size_t n = fread(v->rgba, 1, sizeof(v->rgba), stdin);
            if (!n && feof(stdin)) break;
            if (n != sizeof(v->rgba)) return 3;
            auto start = std::chrono::steady_clock::now();
            int masks = detector.run(*v, view, opts, interval);
            double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            printf("{\"ms\":%.3f,\"masks\":[", ms);
            for (int j = 0; j < masks; j++) {
                auto r = v->masks[j];
                printf("%s[%.4f,%.4f,%.4f,%.4f]", j ? "," : "", r.left, r.top, r.right, r.bottom);
            }
            printf("],\"hits\":[");
            for (int j = 0; j < v->count; j++) {
                auto d = v->found[j];
                Crop c = d.crop >= 0 ? v->crops[d.crop] : Crop{};
                printf("%s[%d,%.3f,%.2f,%.2f,%.2f,%.1f,%.1f,%.1f,%.1f]", j ? "," : "",
                       d.label, d.score, c.pig, c.art, c.animal, d.rect.left, d.rect.top, d.rect.right, d.rect.bottom);
            }
            printf("],\"context\":[");
            for (int j = 0; j < v->crop_count; j++) {
                Crop c = v->crops[j];
                printf("%s[%d,%d,%d,%d,%.2f,%.2f,%.2f,%d]", j ? "," : "", c.x, c.y, c.w, c.h,
                       c.pig, c.animal, c.clothing, c.rated_safe);
            }
            puts("]}");
            fflush(stdout);
        }
    } catch (const std::exception &error) {
        fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    close_runtime();
    return 0;
}
