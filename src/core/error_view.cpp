#include "error_view.h"
#include "js_api_util.h"
#include <algorithm>

namespace jsp {

namespace {

using pui::gfx::Color;
using pui::gfx::Rect;

constexpr Color kBack(96, 24, 24);
constexpr Color kText(255, 230, 230);
constexpr Color kDim(230, 180, 180);
constexpr Color kButton(130, 44, 44);
constexpr Color kButtonHover(165, 62, 62);
constexpr Color kButtonEdge(200, 110, 110);
constexpr int kPad = 8, kTop = 32, kButtonH = 26, kGap = 8;

std::string file_name(const std::string& path) {
    const size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

int buttons_bottom(const std::vector<ErrorButton>& buttons) {
    int bottom = kTop;
    for (const ErrorButton& b : buttons) bottom = std::max(bottom, b.rect.bottom());
    return bottom;
}

}

std::vector<ErrorButton> error_buttons(const ErrorReport& report, int width) {
    std::vector<ErrorButton> out = {
        { ErrorAction::Edit, report.line > 0 ? "Edit at line " + std::to_string(report.line) : "Edit script", {} },
        { ErrorAction::Reload, "Reload", {} },
        { ErrorAction::Copy, "Copy details", {} },
    };
    int x = kPad, y = kTop;
    for (ErrorButton& b : out) {
        const int w = 24 + 7 * (int)b.label.size();
        if (x > kPad && x + w > width - kPad) {
            x = kPad;
            y += kButtonH + kGap;
        }
        b.rect = Rect{ x, y, w, kButtonH };
        x += w + kGap;
    }
    return out;
}

ErrorAction error_action_at(const ErrorReport& report, int width, int x, int y) {
    for (const ErrorButton& b : error_buttons(report, width))
        if (b.rect.contains(x, y)) return b.action;
    return ErrorAction::None;
}

std::string error_heading(const ErrorReport& report) {
    std::string out = "Script error";
    if (!report.file.empty() && report.file[0] != '<') out += " in " + file_name(report.file);
    if (report.line > 0) out += ", line " + std::to_string(report.line);
    return out;
}

std::string error_details(const ErrorReport& report, const std::string& version) {
    std::string out = "JS Panel " + version + ": " + error_heading(report) + "\n";
    if (!report.file.empty()) out += "Script: " + report.file + "\n";
    out += "\n" + report.message + "\n";
    if (!report.missing.empty()) {
        out += "\nAPIs the script uses that JS Panel doesn't have:";
        for (const std::string& m : report.missing) out += " " + m;
        out += "\n";
    }
    return out;
}

void paint_error(pui::gfx::Canvas& canvas, const ErrorReport& report, ErrorAction hover) {
    const int w = canvas.width(), h = canvas.height();
    canvas.fill_rect(Rect{ 0, 0, w, h }, kBack);
    canvas.set_font(font_spec("Segoe UI", 15, kFontBold));
    canvas.draw_text(error_heading(report), Rect{ kPad, 6, w - 2 * kPad, 22 }, pui::gfx::kSingleLine | pui::gfx::kEndEllipsis | pui::gfx::kVCenter, kText);
    const std::vector<ErrorButton> buttons = error_buttons(report, w);
    canvas.set_font(font_spec("Segoe UI", 13, 0));
    for (const ErrorButton& b : buttons) {
        canvas.fill_round_rect(b.rect, 4, 4, b.action == hover ? kButtonHover : kButton);
        canvas.frame_rect(b.rect, kButtonEdge);
        canvas.draw_text(b.label, b.rect, pui::gfx::kAlignCenter | pui::gfx::kVCenter | pui::gfx::kSingleLine, kText);
    }
    int y = buttons_bottom(buttons) + 10;
    std::string body = report.message;
    if (!report.missing.empty()) {
        body += "\n\nThis script uses APIs JS Panel doesn't have yet:";
        for (const std::string& m : report.missing) body += " " + m;
    }
    canvas.draw_text(body, Rect{ kPad, y, w - 2 * kPad, h - y - 28 }, pui::gfx::kWordWrap, kText);
    if (h - y > 60)
        canvas.draw_text("Right-click for the panel menu", Rect{ kPad, h - 20, w - 2 * kPad, 16 }, pui::gfx::kAlignRight | pui::gfx::kSingleLine, kDim);
}

}
