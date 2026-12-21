#pragma once

#include "CommonDef.h"
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

using Json = nlohmann::json;

class JsonHelper
{
public:
    static std::string ToJson(const Json& json);
    static Json FromJson(const std::string& json_str);
    static bool ValidateSchema(const Json& json, const std::vector<std::string>& required_fields);

    template<typename T>
    static T GetValue(const Json& json, const std::string& key, const T& default_value);
};