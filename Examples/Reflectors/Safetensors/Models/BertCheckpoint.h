#pragma once

#include <Safetensors/SafetensorsReflector.h>

#include <vector>

// The weights of google/bert_uncased_L-2_H-128_A-2 as plain structs. Each
// member's key is one segment of the checkpoint's tensor names, so
// bert.encoder.layer.1.attention.self.query.weight lands in
// checkpoint.bert.encoder.layer[1].attention.self.query.weight.
namespace BertCheckpoint
{

struct WeightAndBias
{
    MIRO_REFLECT(weight, bias)

    std::vector<float> weight;
    std::vector<float> bias;
};

struct Embedding
{
    MIRO_REFLECT(weight)

    std::vector<float> weight;
};

struct Embeddings
{
    MIRO_REFLECT_MEMBERS(layerNorm,
                         "LayerNorm",
                         positionEmbeddings,
                         "position_embeddings",
                         tokenTypeEmbeddings,
                         "token_type_embeddings",
                         wordEmbeddings,
                         "word_embeddings")

    WeightAndBias layerNorm;
    Embedding positionEmbeddings;
    Embedding tokenTypeEmbeddings;
    Embedding wordEmbeddings;
};

struct DenseWithLayerNorm
{
    MIRO_REFLECT_MEMBERS(dense, "dense", layerNorm, "LayerNorm")

    WeightAndBias dense;
    WeightAndBias layerNorm;
};

struct DenseLayer
{
    MIRO_REFLECT(dense)

    WeightAndBias dense;
};

struct SelfAttention
{
    MIRO_REFLECT(query, key, value)

    WeightAndBias query;
    WeightAndBias key;
    WeightAndBias value;
};

struct Attention
{
    MIRO_REFLECT_MEMBERS(selfAttention, "self", output, "output")

    SelfAttention selfAttention;
    DenseWithLayerNorm output;
};

struct EncoderLayer
{
    MIRO_REFLECT(attention, intermediate, output)

    Attention attention;
    DenseLayer intermediate;
    DenseWithLayerNorm output;
};

struct Encoder
{
    MIRO_REFLECT(layer)

    std::vector<EncoderLayer> layer;
};

struct Bert
{
    MIRO_REFLECT(embeddings, encoder, pooler)

    Embeddings embeddings;
    Encoder encoder;
    DenseLayer pooler;
};

struct Predictions
{
    MIRO_REFLECT(bias, transform)

    std::vector<float> bias;
    DenseWithLayerNorm transform;
};

struct Classifier
{
    MIRO_REFLECT_MEMBERS(predictions,
                         "predictions",
                         sequenceRelationship,
                         "seq_relationship")

    Predictions predictions;
    WeightAndBias sequenceRelationship;
};

struct Checkpoint
{
    MIRO_REFLECT_MEMBERS(bert, "bert", classifier, "cls")

    Bert bert;
    Classifier classifier;
};

} // namespace BertCheckpoint
