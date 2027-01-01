cmake_minimum_required(VERSION 3.22.1)

project(nativeruntime C CXX)

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(NATIVERUNTIME_SOURCES
        renderer.c
        jni_bridge.c

        platform/android_audio.c
        platform/android_crash_log.c
        platform/android_files.c
        platform/android_files_jni.c
        platform/android_saves.c
        platform/android_viewport.c
        platform/android_platform.c
        platform/android_dxt.c
        platform/android_gles.c
        platform/android_input_jni.c

        third_party/ooz/kraken_port.cpp
        third_party/ooz/pk_oodle.cpp
        third_party/binkaudio/pk_binka.c

        engine/core/android_pk_compat.c
        engine/core/pk_bmfont.c
        engine/core/pk_board.c
        engine/core/pk_bpclass.c
        engine/core/pk_camfx.c
        engine/core/pk_cammix.c
        engine/core/pk_cardburn.c
        engine/core/pk_check.c
        engine/core/pk_chobi.c
        engine/core/pk_chooser.c
        engine/core/pk_collide.c
        engine/core/pk_comickey.c
        engine/core/pk_confirm.c
        engine/core/pk_credits.c
        engine/core/pk_cursor.c
        engine/core/pk_difficulty.c
        engine/core/pk_dirty.c
        engine/core/pk_dxt.c
        engine/core/pk_fammouth.c
        engine/core/pk_font.c
        engine/core/pk_fx.c
        engine/core/pk_gamemenu.c
        engine/core/pk_glass.c
        engine/core/pk_glow.c
        engine/core/pk_glyph.c
        engine/core/pk_growth.c
        engine/core/pk_help.c
        engine/core/pk_hitch.c
        engine/core/pk_hud.c
        engine/core/pk_install.c
        engine/core/pk_interact.c
        engine/core/pk_iostore.c
        engine/core/pk_light.c
        engine/core/pk_light_bake.c
        engine/core/pk_linebreak.c
        engine/core/pk_liquid.c
        engine/core/pk_lookdata.c
        engine/core/pk_lz4.c
        engine/core/pk_maingame.c
        engine/core/pk_material.c
        engine/core/pk_mgext.c
        engine/core/pk_mp4.c
        engine/core/pk_notice.c
        engine/core/pk_overlay.c
        engine/core/pk_pak.c
        engine/core/pk_player.c
        engine/core/pk_prefetch.c
        engine/core/pk_progress.c
        engine/core/pk_proof.c
        engine/core/pk_puke.c
        engine/core/pk_rabbit.c
        engine/core/pk_resume.c
        engine/core/pk_run.c
        engine/core/pk_save.c
        engine/core/pk_scene.c
        engine/core/pk_scenefx.c
        engine/core/pk_schema_gen.c
        engine/core/pk_searchui.c
        engine/core/pk_settings.c
        engine/core/pk_shot.c
        engine/core/pk_smesh.c
        engine/core/pk_soul.c
        engine/core/pk_soulrow.c
        engine/core/pk_texlz.c
        engine/core/pk_text.c
        engine/core/pk_tipslist.c
        engine/core/pk_tour.c
        engine/core/pk_trick.c
        engine/core/pk_trickfade.c
        engine/core/pk_tricklist.c
        engine/core/pk_trickui.c
        engine/core/pk_trophy.c
        engine/core/pk_uifonts.c
        engine/core/pk_uimask.c
        engine/core/pk_uprops.c
        engine/core/pk_vis.c
        engine/core/pk_widget.c
        engine/core/pk_zen.c

        engine/audio/pk_audio.c
        engine/audio/pk_ueba.c
        engine/audio/pk_voicefx.c

        engine/gfx/pk_avc.c
        engine/gfx/pk_bench.c
        engine/gfx/pk_log.c
        engine/gfx/pk_look.c
        engine/gfx/pk_msgscreen.c
        engine/gfx/pk_post.c
        engine/gfx/pk_saver.c
        engine/gfx/pk_shcache.c
        engine/gfx/pk_shlab.c
        engine/gfx/pk_texture.c
        engine/gfx/pk_trophy_np.c
        engine/gfx/pk_trophyui.c
        engine/gfx/pk_ui.c
        engine/gfx/pk_uiw.c
        engine/gfx/pk_video.c
        engine/gfx/pk_visdraw.c
        engine/gfx/pk_watch.c
        engine/gfx/pk_world.c

        engine/pk_main.c
        engine/android_engine_jni.c
)

add_library(nativeruntime SHARED ${NATIVERUNTIME_SOURCES})

target_include_directories(nativeruntime PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/platform
        ${CMAKE_CURRENT_SOURCE_DIR}/engine
        ${CMAKE_CURRENT_SOURCE_DIR}/engine/include
        ${CMAKE_CURRENT_SOURCE_DIR}/engine/core
        ${CMAKE_CURRENT_SOURCE_DIR}/engine/gfx
        ${CMAKE_CURRENT_SOURCE_DIR}/engine/audio
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/ooz
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/binkaudio
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb
)

target_compile_options(nativeruntime PRIVATE
        -Wall
        -Wextra
        "-ffile-prefix-map=${CMAKE_CURRENT_SOURCE_DIR}=src"
        "-fmacro-prefix-map=${CMAKE_CURRENT_SOURCE_DIR}=src"
        "-fdebug-compilation-dir=."
        $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions -fno-rtti>
)

if(NOT CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    target_compile_options(nativeruntime PRIVATE
            "-ffile-prefix-map=${CMAKE_SOURCE_DIR}=src"
            "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}=src"
    )
endif()

if(ANDROID AND CMAKE_ANDROID_NDK)
    target_compile_options(nativeruntime PRIVATE "-ffile-prefix-map=${CMAKE_ANDROID_NDK}=ndk")

    # Clang may resolve a junction in the SDK path before locating its headers.
    execute_process(COMMAND "${CMAKE_C_COMPILER}" -print-resource-dir
            RESULT_VARIABLE NATIVERUNTIME_RESOURCE_DIR_STATUS
            OUTPUT_VARIABLE NATIVERUNTIME_RESOURCE_DIR
            OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NATIVERUNTIME_RESOURCE_DIR_STATUS STREQUAL "0" AND IS_ABSOLUTE "${NATIVERUNTIME_RESOURCE_DIR}")
        get_filename_component(NATIVERUNTIME_CLANG_ROOT "${NATIVERUNTIME_RESOURCE_DIR}/../../.." ABSOLUTE)
        target_compile_options(nativeruntime PRIVATE "-ffile-prefix-map=${NATIVERUNTIME_CLANG_ROOT}=ndk-toolchain")
    endif()
endif()

target_link_libraries(nativeruntime
        GLESv3
        aaudio
        z
        log
        m
        android
)
