#include "test.h"
#include "core/property_form.h"

using jsp::PropertyField;
using jsp::properties_to_fields;
using jsp::properties_from_fields;
using Type = jsp::PropertyField::Type;

TEST("property form: typed fields from a properties object") {
    const auto f = properties_to_fields("{\"name\":\"Eole\",\"count\":3,\"ratio\":1.5,\"dark\":true,\"tags\":[1,2]}");
    CHECK_EQ(f.size(), (std::size_t)5);
    CHECK_EQ(f[0].name, std::string("name"));
    CHECK(f[0].type == Type::String);
    CHECK_EQ(f[0].value, std::string("Eole"));
    CHECK(f[1].type == Type::Number);
    CHECK_EQ(f[1].value, std::string("3"));
    CHECK(f[2].type == Type::Number);
    CHECK_EQ(f[2].value, std::string("1.5"));
    CHECK(f[3].type == Type::Boolean);
    CHECK_EQ(f[3].value, std::string("true"));
    CHECK(f[4].type == Type::Json);
    CHECK_EQ(f[4].value, std::string("[1,2]"));
}

TEST("property form: invalid or non-object json yields no fields") {
    CHECK(properties_to_fields("not json").empty());
    CHECK(properties_to_fields("[1,2,3]").empty());
    CHECK(properties_to_fields("42").empty());
}

TEST("property form: rebuild json from fields") {
    std::vector<PropertyField> f = {
        { "name", Type::String, "Eole" },
        { "count", Type::Number, "3" },
        { "dark", Type::Boolean, "true" },
        { "tags", Type::Json, "[1,2]" },
    };
    CHECK_EQ(properties_from_fields(f), std::string("{\"name\":\"Eole\",\"count\":3,\"dark\":true,\"tags\":[1,2]}"));
}

TEST("property form: round-trips a properties object") {
    const std::string json = "{\"a\":\"x\",\"b\":10,\"c\":false,\"d\":{\"k\":1}}";
    CHECK_EQ(properties_from_fields(properties_to_fields(json)), json);
}

TEST("property form: a bad number field falls back to a string") {
    std::vector<PropertyField> f = { { "n", Type::Number, "not a number" } };
    CHECK_EQ(properties_from_fields(f), std::string("{\"n\":\"not a number\"}"));
}

TEST("property form: an unnamed field is dropped") {
    std::vector<PropertyField> f = { { "", Type::String, "x" }, { "k", Type::String, "y" } };
    CHECK_EQ(properties_from_fields(f), std::string("{\"k\":\"y\"}"));
}
