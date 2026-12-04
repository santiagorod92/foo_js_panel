#pragma once
#include <string>
#include <utility>
#include <vector>

namespace jsp {

struct PackageZip {
    std::string id, name, error;
    std::vector<std::pair<std::string, std::string>> files;
};

bool valid_package_id(const std::string& id);
std::string package_json_field(const std::string& json, const std::string& key);
PackageZip read_package_zip(const std::string& zip);
bool install_package(const PackageZip& package, const std::string& packagesDir, std::string& error);
bool zip_package(const std::string& packageDir, std::string& zip, std::string& error);

}
