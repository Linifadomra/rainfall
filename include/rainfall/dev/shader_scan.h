#pragma once

#ifndef RF_DEV_SHADER_SCAN_H
#define RF_DEV_SHADER_SCAN_H

#include "dolphin/types.h"

#include <functional>
#include <memory>
#include <string>

#if RAINFALL_DEV_MODE

namespace rainfall::dev {
enum class ShaderScanState {
    Loading,
    Ready,
    Failed,
};

struct ShaderScanFile {
    std::string directory;
    std::string name;
};

struct ShaderScanProgress {
    u32 done;
    u32 failed;
    u32 total;
};

class ShaderScanJob {
public:
    virtual ~ShaderScanJob() = default;

    virtual ShaderScanState load() = 0;
    virtual void draw(int frame) = 0;
    virtual int frameCount() const = 0;
};

using ShaderScanCreate = std::function<std::unique_ptr<ShaderScanJob>(const ShaderScanFile& file)>;

void shaderScanRegister(const char* extension, ShaderScanCreate create);
void shaderScanStart(const char* directory);
void shaderScanDraw();
ShaderScanProgress shaderScanGetProgress();
} // namespace rainfall::dev

#endif

#endif
