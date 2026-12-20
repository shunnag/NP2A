# Include this file only in the temporary upstream build. Redirect the
# frame calls in sdl/np2.c and leave every core translation unit alone.
# Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
set_property(SOURCE sdl/np2.c APPEND PROPERTY COMPILE_DEFINITIONS
             pccore_exec=np2a_record_frame)
set(NP2A_SDL_PROBE "${CMAKE_CURRENT_LIST_DIR}/sdl.c")
cmake_language(DEFER CALL target_sources sdlnp2kai PRIVATE "${NP2A_SDL_PROBE}")
cmake_language(DEFER CALL target_sources sdlnp21kai PRIVATE "${NP2A_SDL_PROBE}")

if(NP2A_UBSAN_SOURCES)
    set_property(SOURCE ${NP2A_UBSAN_SOURCES} APPEND PROPERTY COMPILE_OPTIONS
                 -fsanitize=undefined -fno-sanitize-recover=undefined)
    cmake_language(DEFER CALL target_link_options sdlnp2kai PRIVATE -fsanitize=undefined)
    cmake_language(DEFER CALL target_link_options sdlnp21kai PRIVATE -fsanitize=undefined)
endif()
