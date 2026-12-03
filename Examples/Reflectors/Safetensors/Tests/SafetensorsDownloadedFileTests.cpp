#include "../Models/BertCheckpoint.h"

#include <Safetensors/Safetensors.h>

#include <NanoTest/NanoTest.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <span>
#include <string>
#include <vector>

// Facts about google/bert_uncased_L-2_H-128_A-2's model.safetensors at
// commit 30b0a37ccaaa32f332884b96992754e246e48c5f, read with an independent
// Python reader (struct and json only).

using namespace nano;

namespace
{

constexpr auto checkpointPath = MIRO_SAFETENSORS_BERT_CHECKPOINT;
constexpr auto tensorCount = std::size_t {46};
constexpr auto byteBufferSize = std::uint64_t {17'733'872};
constexpr auto vocabularySize = std::uint64_t {30'522};
constexpr auto hiddenSize = std::uint64_t {128};
constexpr auto encoderLayerCount = std::size_t {2};
constexpr auto bytesPerGigabyte = 1e9;
constexpr auto millisecondsPerSecond = 1000.0;

// The sum of every word embedding, added in file order as doubles.
constexpr auto wordEmbeddingSum = 12170.735135215411;
constexpr auto wordEmbeddingSumTolerance = 1e-6;

std::uint32_t getFloatBits(float value)
{
    auto bits = std::uint32_t {0};
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

std::span<const float> viewFloats(const Safetensors::Tensor& tensor)
{
    return {reinterpret_cast<const float*>(tensor.bytes.data()),
            tensor.bytes.size() / sizeof(float)};
}

double addInOrder(std::span<const float> values)
{
    auto sum = 0.0;

    for (auto value: values)
        sum += static_cast<double>(value);

    return sum;
}

auto dynamicReaderListsEveryTensor = test(
    "Safetensors download: the BERT checkpoint's header lists what it holds") = []
{
    auto file = Safetensors::readTensorFile(checkpointPath);

    check(file.tensors.size() == tensorCount);
    check(file.metadata.at("format") == "pt");

    auto totalBytes = std::uint64_t {0};

    for (const auto& [name, tensor]: file.tensors)
    {
        check(tensor.dataType == Safetensors::DataType::Float32);
        totalBytes += tensor.bytes.size();
    }

    check(totalBytes == byteBufferSize);

    const auto& words = file.tensors.at("bert.embeddings.word_embeddings.weight");
    check(words.shape == std::vector<std::uint64_t> {vocabularySize, hiddenSize});
    check(std::abs(addInOrder(viewFloats(words)) - wordEmbeddingSum)
          < wordEmbeddingSumTolerance);

    const auto& query =
        file.tensors.at("bert.encoder.layer.1.attention.self.query.bias");
    check(query.shape == std::vector<std::uint64_t> {hiddenSize});
    check(file.tensors.at("cls.seq_relationship.weight").shape
          == std::vector<std::uint64_t> {2, hiddenSize});
};

auto reflectorLoadsEachTensorInOneRead = test(
    "Safetensors download: plain structs load the checkpoint, one read per tensor") =
    []
{
    auto checkpoint = BertCheckpoint::Checkpoint {};

    auto start = std::chrono::steady_clock::now();
    auto report = Safetensors::loadFromTensorFile(checkpointPath, checkpoint);
    auto elapsed =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start);

    auto bytesPerSecond = static_cast<double>(byteBufferSize) / elapsed.count();
    std::cout << "Loaded " << byteBufferSize << " bytes in "
              << elapsed.count() * millisecondsPerSecond << " ms ("
              << bytesPerSecond / bytesPerGigabyte << " GB/s)\n";

    check(report.bulkTransferCount == tensorCount);
    check(report.elementVisitCount == 0);

    const auto& bert = checkpoint.bert;
    check(bert.encoder.layer.size() == encoderLayerCount);
    check(bert.embeddings.wordEmbeddings.weight.size()
          == vocabularySize * hiddenSize);
    check(std::abs(addInOrder(bert.embeddings.wordEmbeddings.weight)
                   - wordEmbeddingSum)
          < wordEmbeddingSumTolerance);

    const auto& layerNormWeight = bert.embeddings.layerNorm.weight;
    check(getFloatBits(layerNormWeight[0]) == 0x3fbfbbcd);
    check(getFloatBits(layerNormWeight[1]) == 0x3f9ff957);

    const auto& outputWeight = bert.encoder.layer[1].output.dense.weight;
    check(getFloatBits(outputWeight[0]) == 0x3da43c10);
    check(getFloatBits(outputWeight[1]) == 0x3cef86a4);

    const auto& relationshipBias = checkpoint.classifier.sequenceRelationship.bias;
    check(getFloatBits(relationshipBias[0]) == 0xbb26b841);
    check(getFloatBits(relationshipBias[1]) == 0x3c0b901d);
};

} // namespace
