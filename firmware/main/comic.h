#pragma once
#include <string>
#include "ui.h"

namespace comic {
int PageCount();
bool Prefetch(const echo::Data& data,std::string& error);
bool Render(ui::Canvas& canvas, const echo::Data& data, int page, std::string& error);
}  // namespace comic
