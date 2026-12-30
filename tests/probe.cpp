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
        fputs("probe DATA WIDTH HEIGHT [threshold] [strict] [interval-ms] [scene] [categories] [privacy]\n", stderr);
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
        opts.privacy = argc > 9 ? _wtoi(argv[9]) : 0;
        _setmode(_fileno(stdin), _O_BINARY);
        Inference detector(argv[1]);
        fprintf(stderr, "DirectML %s\n", detector.adapter().c_str());
        auto v = std::make_unique<Veil>();
        auto page = std::make_unique<Privacy>();
        while (true) {
            size_t n = fread(v->rgba, 1, sizeof(v->rgba), stdin);
            if (!n && feof(stdin)) break;
            if (n != sizeof(v->rgba)) return 3;
            if (opts.privacy && fread(page->rgba, 1, sizeof(page->rgba), stdin) != sizeof(page->rgba)) return 3;
            auto start = std::chrono::steady_clock::now();
            if (opts.privacy) detector.redact(*page, opts.privacy);
            int masks = detector.run(*v, view, opts, interval, page->cues, opts.privacy ? page->rgba : nullptr);
            double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            printf("{\"adult\":%.5f,\"strong\":%.5f,\"motion\":%.3f,\"score\":%.5f,\"player\":%d,"
                   "\"active\":%d,\"kind\":%d,\"extra\":%d,", v->supported, v->strongest, v->motion, v->rating,
                   v->portrait, v->fresh, v->clustered, page->cues);
            printf("\"guard\":%.3f,\"solid\":%d,", v->player, page->cues >= 3);
            printf("\"ms\":%.3f,\"broad\":%d,\"hold\":%d,\"risk\":%.4f,\"media\":[%d,%d,%d,%d],"
                   "\"detail\":[%d,%d,%d,%d],\"masks\":[", ms, v->broad, v->hold, v->risk,
                   v->media.x, v->media.y, v->media.w, v->media.h,
                   v->detail.x, v->detail.y, v->detail.w, v->detail.h);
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
            printf("],\"people\":[");
            for (int j = 0; j < v->crop_count; j++) {
                Crop c = v->crops[j];
                printf("%s[%.3f,%.3f,%.3f,%d,%.3f]", j ? "," : "", c.people, c.garment,
                       c.support, c.checked, c.local_risk);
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
