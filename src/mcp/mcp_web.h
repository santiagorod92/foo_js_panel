#pragma once
#include "mcp/mcp.h"

#include <atomic>
#include <functional>
#include <string>
#include <vector>

namespace jsp::mcp_web {

std::vector<pui::mcp::Tool> tools();
std::vector<pui::mcp::Tool> async_tools(const std::atomic<bool>& quitting, std::function<void(const std::string&)> trace);
std::string reference();
std::string template_dir();
std::string after_write(const std::string& path);

}
