#include "test.h"
#include "recording_canvas.h"
#include "core/error_view.h"

using namespace jsp;

TEST("error view: buttons sit under the heading and wrap in a narrow panel") {
    const ErrorReport r{ "/s/main.js", 12, "TypeError: x is undefined", {} };
    const auto wide = error_buttons(r, 600);
    CHECK_EQ(wide.size(), (size_t)3);
    CHECK_EQ(wide[0].label, std::string("Edit at line 12"));
    CHECK_EQ(wide[0].rect.y, wide[2].rect.y);
    const auto narrow = error_buttons(r, 150);
    CHECK(narrow[1].rect.y > narrow[0].rect.y);
    CHECK(narrow[2].rect.y > narrow[1].rect.y);
    CHECK(error_action_at(r, 600, wide[1].rect.x + 2, wide[1].rect.y + 2) == ErrorAction::Reload);
    CHECK(error_action_at(r, 600, wide[2].rect.x + 2, wide[2].rect.y + 2) == ErrorAction::Copy);
    CHECK(error_action_at(r, 600, 300, 300) == ErrorAction::None);
    const auto sample = error_buttons(ErrorReport{ "<sample>", 0, "", {} }, 600);
    CHECK_EQ(sample[0].label, std::string("Edit script"));
}

TEST("error view: heading, details and the missing APIs") {
    const ErrorReport r{ "C:\\fb2k\\scripts\\main.js", 3, "Error: boom\n    at f (main.js:3)", { "utils.Nope", "fb.Gone" } };
    CHECK_EQ(error_heading(r), std::string("Script error in main.js, line 3"));
    CHECK_EQ(error_heading(ErrorReport{ "<sample>", 0, "", {} }), std::string("Script error"));
    const std::string d = error_details(r, "1.23.0");
    CHECK(d.rfind("JS Panel 1.23.0: Script error in main.js, line 3\nScript: C:\\fb2k\\scripts\\main.js\n\nError: boom", 0) == 0);
    CHECK(d.find("doesn't have: utils.Nope fb.Gone") != std::string::npos);
    t::RecordingCanvas c;
    paint_error(c, r, ErrorAction::Copy);
    bool missing = false, copy = false;
    for (const std::string& op : c.ops) {
        missing = missing || op.find("doesn't have yet: utils.Nope fb.Gone") != std::string::npos;
        copy = copy || op.rfind("text \"Copy details\"", 0) == 0;
    }
    CHECK(missing);
    CHECK(copy);
}
