#include "../../web/host.h"

namespace jsp::web {

std::string platform_name() { return "windows"; }

std::string bridge_transport() { return {}; }

WebWindow* open_popup(const Call&, const std::string&) { return nullptr; }

void file_dialog(WebWindow*, const FileDialog&, std::function<void(std::vector<std::string>)> done) { done({}); }

bool reveal_path(const std::string&) { return false; }

bool open_url(const std::string&) { return false; }

Json spawn_process(const std::string&, const std::vector<std::string>&, const std::string&, long long) { fail("NOT_SUPPORTED", "not available on Windows yet"); }

int popup_menu(WebWindow*, const Menu&) { return 0; }

}
