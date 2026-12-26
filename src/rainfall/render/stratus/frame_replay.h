#pragma once

#include "replay_commands.h"
#include <algorithm>
#include <array>
#include <stratus/stratus.h>
#include <vector>
#include "rainfall/dev/snapshot.h"
#include "rainfall/log.h"
#include "rainfall/platform.h"
#include "rainfall/render/gpu/gpu.h"

namespace rainfall::stratusgpu {

class FrameReplay {
public:
    FrameReplay(stratus::Device& device, uint32_t width, uint32_t height, dev::FrameReplayResult& result,
                bool sustained = false)
        : m_device(device), m_width(width), m_height(height), m_result(result), m_sustained(sustained) {}

    FrameReplay(const FrameReplay&) = delete;
    FrameReplay& operator=(const FrameReplay&) = delete;

    ~FrameReplay() {
        for (const auto& backup : m_backups)
            m_device.destroy(backup.saved);
        for (const auto handle : m_frames)
            if (handle)
                m_device.destroy(handle);
    }

    void markExported() { m_result.exported = true; }

    stratus::TextureHandle initialTexture(stratus::TextureHandle target) const {
        for (const auto& backup : m_backups)
            if (backup.target.id == target.id)
                return backup.saved;
        return target;
    }

    void save(stratus::CommandList& commands, stratus::TextureHandle target, uint32_t width,
              uint32_t height) {
        if (initialTexture(target).id != target.id)
            return;
        const auto saved =
            m_device.createTexture({.width = width, .height = height, .renderTarget = true});
        if (!saved) {
            m_failed = true;
            return;
        }
        m_backups.push_back({target, saved});
        if (!commands.blit({.source = target, .target = saved}))
            m_failed = true;
    }

    template <class Draw>
    void record(stratus::CommandList& commands, Draw draw) {
        constexpr size_t kReadbackBudget = 128 * 1024 * 1024;
        const size_t count = pixelBytes() ? std::min<size_t>(24, kReadbackBudget / pixelBytes()) : 0;
        if (m_failed || count < 2) {
            draw(commands);
            m_failed = true;
            return;
        }
        m_frames.reserve(count);
        m_samples.reserve(count);
        const size_t warmup = std::min<size_t>(3, count - 1);
        for (size_t i = 0; i < count; ++i) {
            if (i && !restore(commands)) {
                m_failed = true;
                return;
            }
            stratus::TextureHandle color;
            if (i < warmup) {
                ReplayCommands counted(commands);
                color = draw(counted);
                if (i && counted.counts != m_counts) {
                    logging::error("replay", "Command counts changed at iteration %zu", i);
                    m_failed = true;
                    return;
                }
                m_counts = std::move(counted.counts);
            } else {
                const u64 start = platform::getTicksNS();
                color = draw(commands);
                m_samples.push_back(platform::getTicksNS() - start);
            }
            const auto handle = commands.readback(color);
            if (!handle) {
                m_failed = true;
                return;
            }
            m_frames.push_back(handle);
        }
    }

    void verify(const gpu::FrameData& frame) {
        m_device.waitIdle();
        if (m_failed || m_samples.empty()) {
            logging::error("replay", "Cannot capture scene or allocate replay buffers");
            return;
        }
        std::vector<std::byte> reference(pixelBytes()), pixels(pixelBytes());
        for (size_t i = 0; i < m_frames.size(); ++i) {
            auto& output = i == 0 ? reference : pixels;
            if (m_device.collectReadback(m_frames[i], output) != stratus::ReadbackStatus::Ready) {
                logging::error("replay", "Readback failed at iteration %zu", i);
                return;
            }
            m_frames[i] = {};
            if (i && pixels != reference) {
                const auto diff = std::mismatch(reference.begin(), reference.end(), pixels.begin());
                const size_t pixel = (diff.first - reference.begin()) / 4;
                logging::error("replay", "Iteration %zu differs at pixel (%zu, %zu)", i,
                               pixel % m_width, pixel / m_width);
                return;
            }
        }
        std::sort(m_samples.begin(), m_samples.end());
        const u64 hash = gpu::hashBytes64(reference.data(), static_cast<u32>(pixelBytes()), 0);
        m_result.pixelHash = hash;
        m_result.draws = frame.postMergeCommandCount;
        m_result.copies = frame.efbCopyCount;
        m_result.uniformBytes = frame.uniformWriteOffset;
        m_result.samples = static_cast<u32>(m_samples.size());
        m_result.p10Us = percentile(m_samples, 10);
        m_result.medianUs = percentile(m_samples, 50);
        m_result.p90Us = percentile(m_samples, 90);
        m_result.commands = std::move(m_counts);
        logging::info("replay", "%ux%u draws=%u copies=%u uniforms=%u hash=%016llx samples=%zu "
                      "record_us p10=%.2f median=%.2f p90=%.2f",
                      m_width, m_height, frame.postMergeCommandCount, frame.efbCopyCount,
                      frame.uniformWriteOffset, static_cast<unsigned long long>(hash),
                      m_samples.size(), m_result.p10Us, m_result.medianUs, m_result.p90Us);
    }

    template <class Draw>
    void measureGpu(stratus::TextureHandle color, Draw draw) {
        std::vector<std::byte> pixels(pixelBytes());
        const auto submit = [&] {
            auto* commands = m_device.beginFrame();
            if (!commands) return false;
            draw(*commands);
            return m_device.endFrame();
        };
        const auto matches = [&] {
            return m_device.readTexture(color, pixels) &&
                   gpu::hashBytes64(pixels.data(), static_cast<u32>(pixels.size()), 0) == m_result.pixelHash;
        };

        std::vector<u64> samples;
        const size_t warmup = m_frames.size() - m_samples.size();
        for (size_t i = 0; i < m_frames.size(); ++i) {
            if (!m_backups.empty()) {
                auto* commands = m_device.beginFrame();
                if (!commands) break;
                const bool restored = restore(*commands);
                if (!m_device.endFrame() || !restored) break;
                m_device.waitIdle();
            }
            if (!submit()) break;
            m_device.waitIdle();
            const auto timings = m_device.timings();
            if (timings.empty() || timings.front().name != "frame" || !(timings.front().milliseconds > 0))
                break;
            if (!matches()) break;
            if (i >= warmup)
                samples.push_back(static_cast<u64>(timings.front().milliseconds * 1e6));
        }
        if (samples.size() != m_samples.size()) {
            logging::error("replay", "GPU timing or pixel verification failed");
            m_result = {};
            return;
        }
        std::sort(samples.begin(), samples.end());
        m_result.gpuSamples = static_cast<u32>(samples.size());
        m_result.gpuP10Us = percentile(samples, 10);
        m_result.gpuMedianUs = percentile(samples, 50);
        m_result.gpuP90Us = percentile(samples, 90);
        logging::info("replay", "gpu_us p10=%.2f median=%.2f p90=%.2f",
                      m_result.gpuP10Us, m_result.gpuMedianUs, m_result.gpuP90Us);
        if (m_sustained && !measureThroughput(submit, matches)) {
            logging::error("replay", "Sustained submission or pixel verification failed");
            m_result = {};
        }
    }

private:
    template <class Submit, class Verify>
    bool measureThroughput(Submit submit, Verify matches) {
        constexpr size_t kWarmup = 8;
        constexpr size_t kBatchSize = 80;
        std::array<double, 5> batches;
        for (size_t i = 0; i <= batches.size(); ++i) {
            const size_t count = i ? kBatchSize : kWarmup;
            const u64 start = platform::getTicksNS();
            for (size_t j = 0; j < count; ++j)
                if (!submit()) return false;
            m_device.waitIdle();
            const u64 elapsed = platform::getTicksNS() - start;
            if (!matches()) return false;
            if (i) batches[i - 1] = elapsed / (1000.0 * count);
        }
        std::sort(batches.begin(), batches.end());
        m_result.sustainedUs = batches[batches.size() / 2];
        logging::info("replay", "sustained_us=%.2f", m_result.sustainedUs);
        return true;
    }

    static double percentile(const std::vector<u64>& samples, size_t p) {
        return samples[(samples.size() - 1) * p / 100] / 1000.0;
    }

    bool restore(stratus::CommandList& commands) const {
        for (const auto& backup : m_backups)
            if (!commands.blit({.source = backup.saved, .target = backup.target}))
                return false;
        return true;
    }

    struct Backup {
        stratus::TextureHandle target;
        stratus::TextureHandle saved;
    };

    size_t pixelBytes() const { return size_t(m_width) * m_height * 4; }

    stratus::Device& m_device;
    uint32_t m_width;
    uint32_t m_height;
    dev::FrameReplayResult& m_result;
    dev::CommandCounts m_counts;
    bool m_sustained;
    bool m_failed = false;
    std::vector<Backup> m_backups;
    std::vector<stratus::ReadbackHandle> m_frames;
    std::vector<u64> m_samples;
};

}  // namespace rainfall::stratusgpu
