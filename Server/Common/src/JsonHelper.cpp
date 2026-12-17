#include "JsonHelper.h"

std::string JsonHelper::ToJson(const Json& json)
{
    return json.dump();
}

Json JsonHelper::FromJson(const std::string& json_str)
{
    try
    {
        return Json::parse(json_str);
    }
    catch (const std::exception&)
    {
        return Json();
    }
}

bool JsonHelper::ValidateSchema(const Json& json, const std::vector<std::string>& required_fields)
{
    for (const auto& field : required_fields)
    {
        if (!json.contains(field))
        {
            return false;
        }
    }
    return true;
}

template<typename T>
T JsonHelper::GetValue(const Json& json, const std::string& key, const T& default_value)
{
    try
    {
        if (json.contains(key))
        {
            return json[key].get<T>();
        }
    }
    catch (const std::exception&)
    {
    }
    return default_value;
}