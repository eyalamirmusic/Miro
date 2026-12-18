build_directory := "build"

# Configure and build Miro and its tests.
build:
    cmake -B {{build_directory}} -G Ninja -DCMAKE_BUILD_TYPE=Release -DMIRO_UNITY_BUILD=OFF
    cmake --build {{build_directory}}

# Run the tests.
test: build
    ctest --test-dir {{build_directory}} --output-on-failure

# Time loading safetensors files into plain structs with the packed hooks taken and declined. stable_audio="ON" also downloads Stable Audio 3's 2.3 GB checkpoint and times it.
safetensors-benchmark stable_audio="OFF":
    cmake -B {{build_directory}} -G Ninja -DCMAKE_BUILD_TYPE=Release -DMIRO_UNITY_BUILD=OFF -DMIRO_SAFETENSORS_DOWNLOAD_STABLE_AUDIO={{stable_audio}}
    cmake --build {{build_directory}} --target MiroSafetensorsBenchmark
    {{build_directory}}/Examples/Reflectors/Safetensors/MiroSafetensorsBenchmark

