#include "../Models/BertCheckpoint.h"
#include "../Models/StableAudioCheckpoint.h"

#include <Safetensors/Safetensors.h>
#include <Safetensors/SafetensorsReflector.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

// Times loading safetensors files into plain structs with the tryVisit hook
// taking each tensor whole (one read per tensor) and declining it (one visit
// per number).

namespace
{

constexpr auto generatedSampleCount = std::size_t {100'000'000};
constexpr auto bytesPerGigabyte = 1e9;
constexpr auto millisecondsPerSecond = 1000.0;

struct Samples
{
    MIRO_REFLECT(samples)

    std::vector<float> samples;
};

struct Timing
{
    double seconds = 0.0;
    Safetensors::TransferReport report;
};

template <typename Checkpoint>
Timing timeLoad(const std::string& path, Safetensors::PackedHooks packedHooks)
{
    auto checkpoint = Checkpoint {};
    auto start = std::chrono::steady_clock::now();
    auto report = Safetensors::loadFromTensorFile(path, checkpoint, packedHooks);
    auto elapsed =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start);
    return {elapsed.count(), report};
}

void printTiming(const std::string& label, const Timing& timing)
{
    auto byteCount = static_cast<double>(timing.report.transferredByteCount);
    std::cout << "  " << label << ": " << byteCount / bytesPerGigabyte << " GB in "
              << timing.seconds * millisecondsPerSecond << " ms, "
              << byteCount / timing.seconds / bytesPerGigabyte << " GB/s, "
              << timing.report.bulkTransferCount << " bulk reads, "
              << timing.report.elementVisitCount << " element visits\n";
}

template <typename Checkpoint>
void compareHooks(const std::string& title, const std::string& path)
{
    std::cout << title << " (" << path << ")\n";
    printTiming("hooks taken   ",
                timeLoad<Checkpoint>(path, Safetensors::PackedHooks::taken));
    printTiming("hooks declined",
                timeLoad<Checkpoint>(path, Safetensors::PackedHooks::declined));
}

void writeGeneratedFile(const std::string& path)
{
    auto generated = Samples {};
    generated.samples.resize(generatedSampleCount);

    for (auto i = std::size_t {0}; i < generated.samples.size(); ++i)
        generated.samples[i] = static_cast<float>(i);

    Safetensors::saveToTensorFile(path, generated);
}

} // namespace

int main()
{
#ifdef MIRO_SAFETENSORS_BERT_CHECKPOINT
    compareHooks<BertCheckpoint::Checkpoint>("BERT checkpoint, 46 tensors",
                                             MIRO_SAFETENSORS_BERT_CHECKPOINT);
#endif

    auto generatedPath = std::string {MIRO_SAFETENSORS_GENERATED_FILE};
    writeGeneratedFile(generatedPath);
    compareHooks<Samples>("Generated file, 100 million floats in one tensor",
                          generatedPath);
    std::remove(generatedPath.c_str());

#ifdef MIRO_SAFETENSORS_STABLE_AUDIO_CHECKPOINT
    compareHooks<StableAudioCheckpoint::Checkpoint>(
        "Stable Audio 3 small-music-base diffusion transformer, 428 of its 685 tensors",
        MIRO_SAFETENSORS_STABLE_AUDIO_CHECKPOINT);
#endif

    return 0;
}
