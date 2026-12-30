#pragma once
#include <string>

namespace jsp {

bool verbose_logging();
void set_verbose_logging(bool on);
std::string default_script();
void set_default_script(const std::string& path);
std::string default_font_face();
int default_font_size();
void set_default_font(const std::string& face, int size);
void apply_default_font();
std::string panel_font(const std::string& path);
void set_panel_font(const std::string& path, const std::string& spec);
bool navidrome_in_library();
void set_navidrome_in_library(bool on);
bool hot_reload();
void set_hot_reload(bool on);
bool scale_dpi();
void set_scale_dpi(bool on);
void show_preferences();
void keep_original(const std::string& path);
std::string profile_dir();
std::string stored_script_path(const std::string& path);
std::string script_from_stored(const std::string& stored);

}
