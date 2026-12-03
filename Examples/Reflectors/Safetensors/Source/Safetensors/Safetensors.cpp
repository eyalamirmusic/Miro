#include "Safetensors.h"

#include "TensorFileFormat.h"

namespace Safetensors
{

TensorFile readTensorFile(const std::string& path)
{
    auto reader = Detail::TensorFileReader {path};
    const auto& header = reader.getHeader();

    auto file = TensorFile {};
    file.metadata = header.metadata;

    for (const auto& [name, location]: header.tensors)
    {
        auto tensor = Tensor {};
        tensor.dataType = location.dataType;
        tensor.shape = location.shape;
        tensor.bytes.resize(static_cast<std::size_t>(location.end - location.begin));
        reader.readTensorBytes(name, location, tensor.bytes);
        file.tensors.emplace(name, std::move(tensor));
    }

    return file;
}

void writeTensorFile(const std::string& path, const TensorFile& file)
{
    auto tensors = std::vector<Detail::TensorToWrite> {};

    for (const auto& [name, tensor]: file.tensors)
        tensors.push_back({name, tensor.dataType, tensor.shape, tensor.bytes});

    Detail::writeTensors(path, tensors, file.metadata);
}

} // namespace Safetensors
