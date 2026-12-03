include(CMake/DownloadPinnedFile.cmake)

add_library(MiroSafetensors STATIC
        Source/Safetensors/Safetensors.cpp
        Source/Safetensors/SafetensorsReflector.cpp
        Source/Safetensors/TensorFileFormat.cpp)

target_include_directories(MiroSafetensors PUBLIC Source)
target_link_libraries(MiroSafetensors PUBLIC Miro PRIVATE miro_warnings)

find_package(NanoTest REQUIRED)

nano_add_executable(MiroSafetensorsTests SOURCES
        Tests/SafetensorsTests.cpp
        TARGETS MiroSafetensors)

target_link_libraries(MiroSafetensorsTests PRIVATE miro_warnings)

set(safetensorsDownloadDirectory "${CMAKE_CURRENT_BINARY_DIR}/Downloads")

# A cross build cannot run its tests on the host, so it downloads nothing.
if (CMAKE_CROSSCOMPILING)
    set(downloadTestFileByDefault OFF)
else ()
    set(downloadTestFileByDefault ON)
endif ()

option(MIRO_SAFETENSORS_DOWNLOAD_TEST_FILE
        "Download a 17 MB BERT checkpoint for the safetensors example's tests"
        ${downloadTestFileByDefault})

option(MIRO_SAFETENSORS_DOWNLOAD_STABLE_AUDIO
        "Download Stable Audio 3's 2.3 GB diffusion checkpoint for the safetensors benchmark"
        OFF)

# google/bert_uncased_L-2_H-128_A-2, Apache-2.0, 17,739,144 bytes, pinned
# to a commit of the Hugging Face repository.
set(bertCheckpointUrl
        "https://huggingface.co/google/bert_uncased_L-2_H-128_A-2/resolve/30b0a37ccaaa32f332884b96992754e246e48c5f/model.safetensors")
set(bertCheckpointSha256
        "7fb69ad9f6866d8983183c930e33828f326470bf6ad8bbb2ad4ed957a92e9414")
set(bertCheckpointPath "${safetensorsDownloadDirectory}/bert_uncased_L-2_H-128_A-2.safetensors")

# stabilityai/stable-audio-3-small-music-base, Stability AI Community
# License (free below US $1M annual revenue; downloading it means
# accepting that licence), 2,270,384,940 bytes, not gated, pinned to a
# commit of the Hugging Face repository.
set(stableAudioCheckpointUrl
        "https://huggingface.co/stabilityai/stable-audio-3-small-music-base/resolve/4249e9179cd64a03fc016919c88d0e6f2c5617f3/model.safetensors")
set(stableAudioCheckpointSha256
        "79691fac2a08a99a229b98963f8377ddc78c16f5c63f7e3a022375c311093ab4")
set(stableAudioCheckpointPath
        "${safetensorsDownloadDirectory}/stable-audio-3-small-music-base.safetensors")

set(hasBertCheckpoint FALSE)

if (MIRO_SAFETENSORS_DOWNLOAD_TEST_FILE)
    miro_download_pinned_file("${bertCheckpointUrl}" "${bertCheckpointSha256}"
            "${bertCheckpointPath}" hasBertCheckpoint)
endif ()

if (hasBertCheckpoint)
    nano_add_executable(MiroSafetensorsDownloadedFileTests SOURCES
            Tests/SafetensorsDownloadedFileTests.cpp
            TARGETS MiroSafetensors)

    target_link_libraries(MiroSafetensorsDownloadedFileTests PRIVATE miro_warnings)
    target_compile_definitions(MiroSafetensorsDownloadedFileTests PRIVATE
            MIRO_SAFETENSORS_BERT_CHECKPOINT="${bertCheckpointPath}")
endif ()

set(hasStableAudioCheckpoint FALSE)

if (MIRO_SAFETENSORS_DOWNLOAD_STABLE_AUDIO)
    miro_download_pinned_file("${stableAudioCheckpointUrl}"
            "${stableAudioCheckpointSha256}"
            "${stableAudioCheckpointPath}" hasStableAudioCheckpoint)
endif ()

add_executable(MiroSafetensorsBenchmark Benchmark/SafetensorsBenchmark.cpp)
target_link_libraries(MiroSafetensorsBenchmark PRIVATE MiroSafetensors miro_warnings)
target_compile_definitions(MiroSafetensorsBenchmark PRIVATE
        MIRO_SAFETENSORS_GENERATED_FILE="${CMAKE_CURRENT_BINARY_DIR}/generated-benchmark.safetensors")

if (hasBertCheckpoint)
    target_compile_definitions(MiroSafetensorsBenchmark PRIVATE
            MIRO_SAFETENSORS_BERT_CHECKPOINT="${bertCheckpointPath}")
endif ()

if (hasStableAudioCheckpoint)
    target_compile_definitions(MiroSafetensorsBenchmark PRIVATE
            MIRO_SAFETENSORS_STABLE_AUDIO_CHECKPOINT="${stableAudioCheckpointPath}")
endif ()
