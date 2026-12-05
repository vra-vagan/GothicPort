#pragma once

#include <string>
#include <vector>

int cmd_disasm(const std::string& game_dir, const std::string& name, bool brief);
int cmd_calls(const std::string& game_dir, const std::string& prefix);
int cmd_callers(const std::string& game_dir, const std::string& name);
int cmd_externals(const std::string& game_dir, const std::vector<std::string>& names);
