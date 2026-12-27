#pragma once
#include "project.hpp"
namespace bindgen {
string collision_key(const string &name);
string portable(const string &name);
fs::path local(const fs::path &root, string name, bool directory = false);
V providers(Review &, V readers);
void archive_inputs(Review &, const fs::path &file, bool shipping);
} // namespace bindgen