#pragma once
#include <string>
#include <utility>
#include <vector>

namespace jsp {

struct CatalogEntry {
    enum class Kind { Script, Package };
    enum class Target { Scripts, Profile };
    std::string id, name, author, repo, commit;
    Kind kind = Kind::Script;
    Target target = Target::Scripts;
    std::string entry, fonts, note;
};

const std::vector<CatalogEntry>& script_catalog();
std::string catalog_url(const CatalogEntry& e);
std::string catalog_fonts_dir(const CatalogEntry& e, bool windows);

struct CatalogFiles {
    std::vector<std::pair<std::string, std::string>> files, fonts;
    std::string package, error;
};
CatalogFiles unpack_catalog_zip(const CatalogEntry& e, const std::string& zip, bool windows);

struct CatalogInstall {
    std::string script, error;
    int files = 0, fonts = 0;
};
CatalogInstall install_catalog(const CatalogEntry& e, const CatalogFiles& files, const std::string& profileDir);

struct DropInstall {
    enum class Kind { None, Script, Package };
    Kind kind = Kind::None;
    std::string path;
};
DropInstall classify_install_drop(const std::vector<std::string>& paths);

}
