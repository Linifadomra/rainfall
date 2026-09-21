#pragma once
#if RAINFALL_USE_INICPP
#ifndef RAINFALL_CONFIGURATION_H
#define RAINFALL_CONFIGURATION_H

#include <cstdio>
#include <stdexcept>
#include <string>
#include <tuple>
#include "ini.h"

template <typename V>
struct ConfigEntry {
    std::string key;
    V value;
    operator V() const { return value; }
};

template <typename T>
static inline ConfigEntry<T> CONFIG_ENTRY(std::string key, T val) {
    return ConfigEntry<T>{std::move(key), val};
}

template <typename T>
concept ConfigSection = requires(T t) {
    { t.header } -> std::convertible_to<const char*>;
    { t.entries() };
};

template <typename T>
T GetEntry(const inih::INIReader& r, const char* header, const ConfigEntry<T>& entry) {
    return r.Get<T>(header, entry.key, std::move(T(entry.value)));
}

template <ConfigSection TConfig>
void ParseSection(inih::INIReader& r, TConfig& cfg) {
    std::apply([&](auto&... entry) {
        ((entry.value = GetEntry(r, cfg.header, entry)), ...);
    }, cfg.entries());
}

template <typename T>
concept CustomSection = requires(T t, inih::INIReader& r) {
    { t.header } -> std::convertible_to<const char*>;
    { t.ParseSection(r) };
    { t.WriteSection(r) };
};

template <typename T>
concept Section = ConfigSection<T> || CustomSection<T>;

template <ConfigSection TConfig>
void WriteSection(inih::INIReader& r, TConfig& cfg) {
    std::apply([&](auto&... entry) {
        (r.InsertEntry(cfg.header, entry.key, entry.value), ...);
    }, cfg.entries());
}

template <CustomSection TConfig>
void ParseSection(inih::INIReader& r, TConfig& cfg) {
    cfg.ParseSection(r);
}

template <CustomSection TConfig>
void WriteSection(inih::INIReader& r, TConfig& cfg) {
    cfg.WriteSection(r);
}

template <Section... TSections>
void parseConfiguration(const std::string& path, TSections&... sections) {
    inih::INIReader r{path};
    (ParseSection(r, sections), ...);
}

template <Section... TSections>
void writeConfiguration(const std::string& path, TSections&... sections) {
    std::string tempPath = path + ".tmp";
    inih::INIReader r;
    (WriteSection(r, sections), ...);
    inih::INIWriter::write(tempPath, r);
    std::remove(path.c_str());
    if (std::rename(tempPath.c_str(), path.c_str()) != 0) {
        std::remove(tempPath.c_str());
        throw std::runtime_error("Failed to write config: could not rename temp file to " + path);
    }
}

#endif
#endif
