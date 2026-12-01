# OpenOrbis's SDL2 (static; its PS4 audio and joystick drivers - its video driver is a plain framebuffer, so reVC draws
# through Piglet instead): the SDL2::SDL2 target OpenAL Soft's SDL2 backend and reVC link.
set(SDL2_FOUND TRUE)
if(NOT TARGET SDL2::SDL2)
    add_library(SDL2::SDL2 STATIC IMPORTED)
    set_target_properties(SDL2::SDL2 PROPERTIES
        IMPORTED_LOCATION "${OO_PS4_TOOLCHAIN}/lib/libSDL2.a"
        INTERFACE_INCLUDE_DIRECTORIES "${OO_PS4_TOOLCHAIN}/include/SDL2;${OO_PS4_TOOLCHAIN}/include")
endif()
set(SDL2_INCLUDE_DIRS "${OO_PS4_TOOLCHAIN}/include/SDL2")
set(SDL2_LIBRARIES SDL2::SDL2)
