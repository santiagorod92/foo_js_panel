#pragma once
#include "gfx/canvas.h"
#include <string>
#include <vector>

namespace jsp {

enum class ErrorAction { None, Edit, Reload, Copy };

struct ErrorButton {
    ErrorAction action;
    std::string label;
    pui::gfx::Rect rect;
};

struct ErrorReport {
    std::string file;
    int line = 0;
    std::string message;
    std::vector<std::string> missing;
};

std::vector<ErrorButton> error_buttons(const ErrorReport& report, int width);
ErrorAction error_action_at(const ErrorReport& report, int width, int x, int y);
std::string error_heading(const ErrorReport& report);
std::string error_details(const ErrorReport& report, const std::string& version);
void paint_error(pui::gfx::Canvas& canvas, const ErrorReport& report, ErrorAction hover);

}
