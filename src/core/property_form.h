#pragma once
#include <string>
#include <vector>

namespace jsp {

struct PropertyField {
    enum class Type { String, Number, Boolean, Json };
    std::string name;
    Type type = Type::String;
    std::string value;
};

std::vector<PropertyField> properties_to_fields(const std::string& json);
std::string properties_from_fields(const std::vector<PropertyField>& fields);

}
