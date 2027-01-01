#include "property_form.h"
#include "mcp/json.h"

#include <cstdlib>

namespace jsp {

using pui::mcp::Json;

std::vector<PropertyField> properties_to_fields(const std::string& json) {
    Json root;
    if (!Json::parse(json, root) || !root.is_object()) return {};
    std::vector<PropertyField> fields;
    for (const std::string& key : root.keys()) {
        const Json& v = root[key];
        PropertyField f;
        f.name = key;
        if (v.is_string()) {
            f.type = PropertyField::Type::String;
            f.value = v.as_string();
        } else if (v.is_bool()) {
            f.type = PropertyField::Type::Boolean;
            f.value = v.as_bool() ? "true" : "false";
        } else if (v.is_number()) {
            f.type = PropertyField::Type::Number;
            f.value = v.dump();
        } else {
            f.type = PropertyField::Type::Json;
            f.value = v.dump();
        }
        fields.push_back(std::move(f));
    }
    return fields;
}

std::string properties_from_fields(const std::vector<PropertyField>& fields) {
    Json root = Json::object();
    for (const PropertyField& f : fields) {
        if (f.name.empty()) continue;
        switch (f.type) {
            case PropertyField::Type::String:
                root.set(f.name, Json(f.value));
                break;
            case PropertyField::Type::Boolean:
                root.set(f.name, Json(f.value == "true" || f.value == "1"));
                break;
            case PropertyField::Type::Number: {
                char* end = nullptr;
                const double d = std::strtod(f.value.c_str(), &end);
                if (end != f.value.c_str() && *end == '\0') root.set(f.name, Json(d));
                else root.set(f.name, Json(f.value));
                break;
            }
            case PropertyField::Type::Json: {
                Json j;
                if (Json::parse(f.value, j)) root.set(f.name, std::move(j));
                else root.set(f.name, Json(f.value));
                break;
            }
        }
    }
    return root.dump();
}

}
