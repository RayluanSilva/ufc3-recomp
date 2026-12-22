# ufc3 - ReXGlue Recompiled Project (UFC Undisputed 3, Xbox 360 -> Android)
#
# SDK boilerplate lives in generated/rexglue.cmake.
# Android: tools\android\build_game_android.ps1 (libmain.so, loaded by SDL's Java activity).

cmake_minimum_required(VERSION 3.25)
project(ufc3 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# UFC3_REBORN: the same port built on the Undisputed Reborn 1.2 executable (tools/reborn/prepare.py makes generated/reborn),
# as libmain_reborn.so beside libmain.so in the same APK; the launcher's MODS page picks which one the game process loads.
option(UFC3_REBORN "Build the Undisputed Reborn variant" OFF)
if(UFC3_REBORN)
    include(generated/reborn/rexglue_reborn.cmake)
else()
    include(generated/rexglue.cmake)
endif()

# Sources
set(UFC3_SOURCES
    src/main.cpp
    src/perf_defaults.cpp
    src/dlc.cpp
    src/frame_stats.cpp
    src/frame_rate.cpp
    src/gpu_wait.cpp
    src/render_size.cpp
    src/screen_navi.cpp
    src/mod_text.cpp  # a mod's texts in the game's language
    src/native_fn.cpp  # native function factory + verify mode (wwe2k14-recomp native_fn.h)
    src/nf/memcpy_fwd.hooks.cpp  # native memcpy sub_82EFCAC0
    src/nf/mat4_mul.hooks.cpp  # native 4x4 matrix product sub_82221EA8
    src/nf/memcpy_vmx.hooks.cpp  # native vector memcpy sub_823C81F8
    src/nf/euler_mat4.hooks.cpp  # native Euler angles -> matrix sub_82235F58 (animation)
    src/nf/anim_sample.hooks.cpp  # native animation sampler sub_82236550
    src/nf/anim_blend.hooks.cpp  # native blended animation sampler sub_822376C8
    src/nf/bone_compose.hooks.cpp  # native bone composition sub_82D592C8
    src/nf/mat6_inv.hooks.cpp  # native 6x6 matrix inverse sub_8312E900 (character physics)
    src/nf/slerp.hooks.cpp  # native quaternion slerp sub_8238EAE8
    src/nf/cloth.hooks.cpp  # native cloth surface sub_8265CC30 + cube texel sub_8265C980
    src/nf/ak_limiter.hooks.cpp  # native Wwise 5.1 peak limiter sub_82FA6AE0 (audio)
    src/nf/spring_grid.hooks.cpp  # native spring grid link force sub_82DD72A0 + setup sub_82DD8228
    src/nf/cloth_solve.hooks.cpp  # native cloth distance constraints sub_82660C18 + plane contacts sub_826934C0
    src/nf/cloth_step.hooks.cpp  # native cloth particle copy + sphere push sub_826595F8 + point constraint sub_826600B8
    src/nf/cloth_mesh.hooks.cpp  # native cloth two-bone vertex transform sub_82663618 + four surface probes sub_8265D388
    src/nf/spring_step.hooks.cpp  # native spring grid object step sub_82DD6BA0 + box test sub_82CFCE78
    src/nf/small_vmx.hooks.cpp  # native point transform sub_8273FC90 + vertex shader constants sub_82371440
    src/nf/ak_dsp.hooks.cpp  # native Vorbis inverse MDCT sub_82F9EFB8 + mono int16 resampler sub_82F73420 (audio)
    src/nf/phys_solve_a.hooks.cpp  # native physics constraint solver sub_830C33D0
    src/nf/phys_solve_b.hooks.cpp  # native physics constraint builder sub_830CD1A8
    src/nf/aabb_batch.hooks.cpp  # native batch update of the physics entities' quantized boxes sub_825C5C70
    src/nf/sweep_cast.hooks.cpp  # native sweep-and-prune ray cast sub_830B8C38
    src/nf/draw_item_build.hooks.cpp  # native draw packet builder sub_8276E778
    src/nf/render_cmd.hooks.cpp  # native render command list sub_82767DE0 + display list sub_8278B588
    # TRUE NATIVE: the D3D-layer stack ported from wwe2k14-recomp (src/tn/PORT_*.md), off unless ufc3_d3d_owned
    src/tn/cvars_draw.cpp
    src/tn/cvars_copy.cpp
    src/tn/cvars_ring.cpp
    src/tn/cvars_tex.cpp
    src/tn/half2_hooks.hooks.cpp
    src/tn/d3d_layer_copy.hooks.cpp
    src/tn/d3d_noring.hooks.cpp
    src/tn/d3d_textures.hooks.cpp
    src/tn/vdswap_tn.cpp
)
if(ANDROID)
    list(APPEND UFC3_SOURCES src/android_touch.cpp src/android_driver.cpp)
endif()

if(ANDROID)
    add_library(ufc3 SHARED ${UFC3_SOURCES})
    set_target_properties(ufc3 PROPERTIES OUTPUT_NAME main)
elseif(WIN32)
    add_executable(ufc3 WIN32 ${UFC3_SOURCES})
else()
    add_executable(ufc3 ${UFC3_SOURCES})
endif()

rexglue_setup_target(ufc3)

if(UFC3_REBORN)
    target_sources(ufc3 PRIVATE src/mod_image.cpp src/mod_cache.cpp)
    target_compile_definitions(ufc3 PRIVATE UFC3_REBORN=1
        "UFC3_REBORN_DELTA=\"${CMAKE_CURRENT_SOURCE_DIR}/generated/reborn/reborn_delta.bin\"")
    set_source_files_properties(src/mod_image.cpp PROPERTIES
        OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/generated/reborn/reborn_delta.bin")
    # "generated/default/..." means the mod's generated code here.
    foreach(_t ufc3 ufc3_recomp)
        target_include_directories(${_t} BEFORE PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/generated/reborn")
    endforeach()
    set_target_properties(ufc3 PROPERTIES OUTPUT_NAME main_reborn)
endif()

if(ANDROID)
    # Codegen stays on the PC: the fork's PC rexglue.exe, never the Android build of the tool.
    if(TARGET rex::rexglue AND UFC3_PC_REXGLUE)
        set_target_properties(rex::rexglue PROPERTIES IMPORTED_LOCATION "${UFC3_PC_REXGLUE}"
                                                      IMPORTED_LOCATION_RELEASE "${UFC3_PC_REXGLUE}")
    endif()
    # Same as wwe2k14 / wwe2k15 on Android: no FP contraction (the guest's fused ops are explicit std::fma),
    # local binding of the library's own calls, Android system libraries.
    foreach(_t ufc3 ufc3_recomp)
        if(TARGET ${_t})
            target_compile_options(${_t} PRIVATE -ffp-contract=off)
            set_target_properties(${_t} PROPERTIES POSITION_INDEPENDENT_CODE ON)
            # AutoFDO (tools/android/make_autofdo.py): a profile sampled in a real fight guides inlining and code layout.
            if(UFC3_AFDO_PROFILE)
                target_compile_options(${_t} PRIVATE "-fprofile-sample-use=${UFC3_AFDO_PROFILE}")
            endif()
        endif()
    endforeach()
    target_link_libraries(ufc3 PRIVATE android log)
    # Custom Vulkan drivers (src/android_driver.cpp): libadrenotools (BSD-2-Clause). Its hook libraries
    # (libhook_impl.so, libmain_hook.so) go into the APK beside libmain.so (tools/android/build_apk.ps1).
    set(UFC3_ADRENOTOOLS "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/libadrenotools")
    if(NOT CMAKE_ANDROID_ARCH_ABI)
        set(CMAKE_ANDROID_ARCH_ABI ${ANDROID_ABI})
    endif()
    add_subdirectory("${UFC3_ADRENOTOOLS}" adrenotools EXCLUDE_FROM_ALL)
    target_link_libraries(ufc3 PRIVATE adrenotools)
    add_dependencies(ufc3 hook_impl main_hook)
    target_link_options(ufc3 PRIVATE "-Wl,-Bsymbolic-functions")
endif()
