#pragma once

#include <string>

namespace fg {

bool is_installed_edition();
std::wstring get_module_exe_path();

#ifndef FG_PORTABLE
bool is_context_menu_installed();
bool install_context_menu_hklm(const std::wstring& exe_path);
bool uninstall_context_menu_hklm();
#endif

} // namespace fg
