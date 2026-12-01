#pragma once

#include "modern_ui/contracts.h"

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace modern_ui {

// 三层词库管理器（user -> dfcn -> builtin），支持 GlossaryLookup 与 Original 零分配实时查表
class I18nManager {
public:
    I18nManager() = default;

    // 仅在 init() 或配置变更时调用，严禁在每帧渲染循环内调用
    void loadAll(const std::string& game_root_path,
                 const std::string& hack_root_path,
                 const std::string& custom_glossary_path);

    // 仅重载用户自定义词表覆盖层
    void reloadUserGlossary(const std::string& game_root_path,
                            const std::string& custom_glossary_path);

    // 术语查询：Original 模式原样返回 raw；GlossaryLookup 按 user -> dfcn -> builtin（先精确再 ASCII 小写）查询
    std::string_view translateTerm(std::string_view raw, GlossaryMode mode) const noexcept;

    const LocalizationStatus& status() const noexcept { return status_; }
    const std::string& dfcnRuntimeDir() const noexcept { return status_.dfcn_runtime_dir; }

private:
    struct StringViewHash {
        using is_transparent = void;
        size_t operator()(std::string_view sv) const noexcept {
            return std::hash<std::string_view>{}(sv);
        }
        size_t operator()(const std::string& s) const noexcept {
            return std::hash<std::string_view>{}(s);
        }
        size_t operator()(const char* s) const noexcept {
            return std::hash<std::string_view>{}(s);
        }
    };

    using GlossaryMap = std::unordered_map<std::string, std::string, StringViewHash, std::equal_to<>>;

    struct GlossaryLayer {
        GlossaryMap exact;
        GlossaryMap lower;

        void clear() {
            exact.clear();
            lower.clear();
        }
        void reserve(size_t n) {
            exact.reserve(n);
            lower.reserve(n);
        }
        void insert(std::string_view key, std::string_view val, bool overwrite);
        bool find(std::string_view key, std::string_view& out) const noexcept;
    };

    void loadEmbeddedFallback();
    bool loadJsonFileIntoLayer(const std::string& path, GlossaryLayer& layer, bool overwrite);
    void discoverAndLoadDfcn(const std::string& game_root_path);
    void parseDfcnTranslationsTsv(const std::string& path);
    void parseDfcnProceduralTsv(const std::string& path);

    GlossaryLayer builtin_;
    GlossaryLayer dfcn_;
    GlossaryLayer user_;
    LocalizationStatus status_;
};

// 轻量级 UTF-8 文本与常用汉字拼音（全拼/首字母）子串匹配，纯 ASCII 查询同时匹配原文与拼音
bool matchesTextOrPinyin(std::string_view text, std::string_view query) noexcept;

} // namespace modern_ui
