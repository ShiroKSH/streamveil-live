#include "inference.hpp"
#include <chrono>
#include <cstdio>
#include <fcntl.h>
#include <io.h>

using namespace streamveil;

// One-byte text mode, optionally prefixed with 255 for QR, then a 1280 by 736 RGBA page.
// Only normalized masks and elapsed time leave the recognizer.
int wmain(int argc, wchar_t **argv)
{
    if (argc != 2) return 2;
    _setmode(_fileno(stdin), _O_BINARY);
    try {
        Inference detector(argv[1]);
        auto page = std::make_unique<Privacy>();
        for (int mode; (mode = getchar()) != EOF;) {
            bool qr = mode == 255;
            if (qr) mode = getchar();
            if (mode < 0 || mode > SV_ALL_TEXT) return 3;
            if (qr) mode |= SV_QR;
            if (fread(page->rgba, 1, sizeof(page->rgba), stdin) != sizeof(page->rgba)) return 3;
            auto start = std::chrono::steady_clock::now();
            detector.redact(*page, mode);
            auto elapsed = std::chrono::steady_clock::now() - start;
            printf("{\"ms\":%.3f,\"masks\":[", std::chrono::duration<double, std::milli>(elapsed).count());
            for (int j = 0; j < page->locks.count; j++) {
                Rect r = page->locks.boxes[j];
                printf("%s[%.5f,%.5f,%.5f,%.5f]", j ? "," : "", r.left, r.top, r.right, r.bottom);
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
