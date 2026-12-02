#pragma once
#include "i18n.h"
namespace modern_ui {
inline constexpr const char* uiText(bool en, const char* zh, const char* en_text) noexcept {
    return en ? en_text : zh;
}
inline const char* uiText(const I18nManager& i18n, const char* zh, const char* en_text) noexcept {
    return i18n.isEnglishUi() ? en_text : zh;
}
} // namespace modern_ui
