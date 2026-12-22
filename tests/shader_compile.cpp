#include <windows.h>
#include <d3dcompiler.h>

#include <filesystem>
#include <iostream>
#include <string>

#pragma comment(lib, "d3dcompiler.lib")

namespace {
bool compileEntryPoint(const std::filesystem::path& shaderPath, const char* entryPoint)
{
    ID3DBlob* bytecode = nullptr;
    ID3DBlob* errors = nullptr;
    const UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
    const HRESULT result = D3DCompileFromFile(shaderPath.c_str(), nullptr,
                                               D3D_COMPILE_STANDARD_FILE_INCLUDE,
                                               entryPoint, "cs_5_0", flags, 0,
                                               &bytecode, &errors);
    if (FAILED(result)) {
        std::cerr << "FAIL: " << entryPoint << " shader compilation failed (HRESULT 0x"
                  << std::hex << static_cast<unsigned>(result) << std::dec << ")\n";
        if (errors && errors->GetBufferPointer())
            std::cerr << static_cast<const char*>(errors->GetBufferPointer()) << "\n";
        if (errors) errors->Release();
        if (bytecode) bytecode->Release();
        return false;
    }

    std::cout << "PASS: " << entryPoint << " compiled as cs_5_0 ("
              << bytecode->GetBufferSize() << " bytes)\n";
    if (errors) errors->Release();
    if (bytecode) bytecode->Release();
    return true;
}
}

int wmain(int argc, wchar_t** argv)
{
    const auto executable = std::filesystem::absolute(argv[0]);
    const auto shader = executable.parent_path() / L"shaders" / L"scatter_resolve.hlsl";
    if (!std::filesystem::exists(shader)) {
        std::cerr << "Shader file not found: " << shader.string() << "\n";
        return 2;
    }

    const bool scatter = compileEntryPoint(shader, "ScatterCS");
    const bool resolve = compileEntryPoint(shader, "ResolveCS");
    return scatter && resolve ? 0 : 1;
}
