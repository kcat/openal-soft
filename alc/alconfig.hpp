#ifndef ALC_ALCONFIG_HPP
#define ALC_ALCONFIG_HPP

#include <optional>
#include <string>
#include <string_view>


void ReadALConfig();

auto GetConfigValueBool(std::string_view devName, std::string_view blockName,
    std::string_view keyName, bool def) -> bool;

auto ConfigValueStr(std::string_view devName, std::string_view blockName, std::string_view keyName)
    -> std::optional<std::string>;
auto ConfigValueI32(std::string_view devName, std::string_view blockName, std::string_view keyName)
    -> std::optional<int>;
auto ConfigValueU32(std::string_view devName, std::string_view blockName, std::string_view keyName)
    -> std::optional<unsigned>;
auto ConfigValueF32(std::string_view devName, std::string_view blockName,
    std::string_view keyName) -> std::optional<float>;
auto ConfigValueBool(std::string_view devName, std::string_view blockName,
    std::string_view keyName) -> std::optional<bool>;

#endif /* ALC_ALCONFIG_HPP */
