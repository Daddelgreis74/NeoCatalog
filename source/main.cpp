#include "config.hpp"
#include "install/es_service.hpp"
#include "install/ns_ext.hpp"
#include "ui.hpp"

#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <SDL2/SDL_ttf.h>
#include <curl/curl.h>
#include <switch.h>

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;

    socketInitializeDefault();
    nifmInitialize(NifmServiceType_User);
    plInitialize(PlServiceType_User);
    ncmInitialize();
    nsInitialize();
    nsExtInitialize();
    esInitialize();
    curl_global_init(CURL_GLOBAL_DEFAULT);

    if (SDL_Init(SDL_INIT_VIDEO) == 0) {
        IMG_Init(IMG_INIT_JPG | IMG_INIT_PNG | IMG_INIT_WEBP);
        TTF_Init();

        SDL_Window* window = SDL_CreateWindow(
            "Switch-Game-Katalog",
            SDL_WINDOWPOS_CENTERED,
            SDL_WINDOWPOS_CENTERED,
            1280,
            720,
            SDL_WINDOW_FULLSCREEN | SDL_WINDOW_SHOWN
        );
        SDL_Renderer* renderer = window
            ? SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC)
            : nullptr;

        if (renderer) {
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            AppConfig cfg;
            loadConfig(cfg);

            std::string nroPath = (argc > 0 && argv[0] && argv[0][0] != '\0')
                ? std::string(argv[0])
                : "sdmc:/switch/Switch-Game-Katalog/SwitchGameKatalog.nro";

            AppUI ui(renderer, cfg, nroPath);
            if (ui.initFonts()) {
                ui.run();
            }
        }

        if (renderer) SDL_DestroyRenderer(renderer);
        if (window) SDL_DestroyWindow(window);

        TTF_Quit();
        IMG_Quit();
        SDL_Quit();
    }

    curl_global_cleanup();
    esExit();
    nsExtExit();
    nsExit();
    ncmExit();
    plExit();
    nifmExit();
    socketExit();
    return 0;
}
