#pragma once
#include "modern_ui/contracts.h"
#include <filesystem>
#include <string>
namespace modern_ui {
// Also used by CLI status output so paths always produce valid JSON strings.
std::string jsonQuote(const std::string& value);
class ConfigStore {
public:
    explicit ConfigStore(std::filesystem::path game_root);
    bool load(ModConfig& config, std::string& error) const;
    bool save(const ModConfig& config, std::string& error) const;
    const std::filesystem::path& path() const { return path_; }
private:
    std::filesystem::path path_;
};
}
