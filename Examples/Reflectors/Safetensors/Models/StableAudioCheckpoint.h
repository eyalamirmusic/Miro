#pragma once

#include <Safetensors/SafetensorsReflector.h>

#include <vector>

// The diffusion transformer of stabilityai/stable-audio-3-small-music-base
// as plain structs: every tensor under model.model.transformer, 20 layers
// of 21 tensors plus 8 more, 1.8 GB of F32.
namespace StableAudioCheckpoint
{

struct Weight
{
    MIRO_REFLECT(weight)

    std::vector<float> weight;
};

struct WeightAndBias
{
    MIRO_REFLECT(weight, bias)

    std::vector<float> weight;
    std::vector<float> bias;
};

struct Norm
{
    MIRO_REFLECT(gamma)

    std::vector<float> gamma;
};

// A Linear, an activation without weights, then a Linear: PyTorch numbers
// the two Linears 0 and 2.
struct TwoLinearLayers
{
    MIRO_REFLECT_MEMBERS(first, "0", second, "2")

    WeightAndBias first;
    WeightAndBias second;
};

struct SelfAttention
{
    MIRO_REFLECT_MEMBERS(queryNorm,
                         "q_norm",
                         keyNorm,
                         "k_norm",
                         toQueryKeyValue,
                         "to_qkv",
                         toOutput,
                         "to_out")

    Norm queryNorm;
    Norm keyNorm;
    Weight toQueryKeyValue;
    Weight toOutput;
};

struct CrossAttention
{
    MIRO_REFLECT_MEMBERS(queryNorm,
                         "q_norm",
                         keyNorm,
                         "k_norm",
                         toQuery,
                         "to_q",
                         toKeyValue,
                         "to_kv",
                         toOutput,
                         "to_out")

    Norm queryNorm;
    Norm keyNorm;
    Weight toQuery;
    Weight toKeyValue;
    Weight toOutput;
};

struct GatedProjection
{
    MIRO_REFLECT_MEMBERS(projection, "proj")

    WeightAndBias projection;
};

struct FeedForwardLayers
{
    MIRO_REFLECT_MEMBERS(gatedProjection, "0", output, "2")

    GatedProjection gatedProjection;
    WeightAndBias output;
};

struct FeedForward
{
    MIRO_REFLECT_MEMBERS(layers, "ff")

    FeedForwardLayers layers;
};

struct TransformerLayer
{
    MIRO_REFLECT_MEMBERS(preNorm,
                         "pre_norm",
                         selfAttention,
                         "self_attn",
                         crossAttendNorm,
                         "cross_attend_norm",
                         crossAttention,
                         "cross_attn",
                         feedForwardNorm,
                         "ff_norm",
                         feedForward,
                         "ff",
                         toLocalEmbedding,
                         "to_local_embed",
                         toScaleShiftGate,
                         "to_scale_shift_gate")

    Norm preNorm;
    SelfAttention selfAttention;
    Norm crossAttendNorm;
    CrossAttention crossAttention;
    Norm feedForwardNorm;
    FeedForward feedForward;
    TwoLinearLayers toLocalEmbedding;
    std::vector<float> toScaleShiftGate;
};

struct RotaryPositionEmbedding
{
    MIRO_REFLECT_MEMBERS(inverseFrequencies, "inv_freq")

    std::vector<float> inverseFrequencies;
};

struct Transformer
{
    MIRO_REFLECT_MEMBERS(layers,
                         "layers",
                         memoryTokens,
                         "memory_tokens",
                         projectIn,
                         "project_in",
                         projectOut,
                         "project_out",
                         rotaryPositionEmbedding,
                         "rotary_pos_emb",
                         globalConditionEmbedder,
                         "global_cond_embedder")

    std::vector<TransformerLayer> layers;
    std::vector<float> memoryTokens;
    Weight projectIn;
    Weight projectOut;
    RotaryPositionEmbedding rotaryPositionEmbedding;
    TwoLinearLayers globalConditionEmbedder;
};

struct DiffusionModel
{
    MIRO_REFLECT(transformer)

    Transformer transformer;
};

struct DiffusionWrapper
{
    MIRO_REFLECT(model)

    DiffusionModel model;
};

struct Checkpoint
{
    MIRO_REFLECT(model)

    DiffusionWrapper model;
};

} // namespace StableAudioCheckpoint
