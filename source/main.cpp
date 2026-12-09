// BrewShop - main.cpp
// Entry point for the 3DS storefront.
//
// Copyright (c) 2026 MikePinku (pinkythegawd)
// SPDX-License-Identifier: MIT

#include "app.hpp"
#include "logger.hpp"

#include <3ds.h>

#include <cstdio>

int main(int argc, char* argv[])
{
    (void)argc;
    (void)argv;

    bsw::Application app;
    if (!app.Init()) {
        // Fall back to a plain console screen so the failure is readable.
        gfxExit(); // app.Init() may have partially initialised graphics
        gfxInitDefault();
        consoleInit(GFX_TOP, nullptr);
        printf("\x1b[2;2H\x1b[31mBrewShop failed to initialise.\x1b[0m\n");
        printf("\x1b[4;2HCheck sdmc:/3ds/BrewShop/error.log for details.\n");
        printf("\x1b[6;2HPress START to exit.\n");

        while (aptMainLoop()) {
            hidScanInput();
            if (hidKeysDown() & KEY_START)
                break;
            gfxFlushBuffers();
            gfxSwapBuffers();
            gspWaitForVBlank();
        }
        gfxExit();
        return 1;
    }

    app.Run();
    app.Shutdown();
    return 0;
}
