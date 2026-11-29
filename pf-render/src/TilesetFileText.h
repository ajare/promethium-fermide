#pragma once

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include <yaml-cpp/yaml.h>

// The one file read shared by the two authored tileset loaders (#1131).
//
// Both loaders now parse text and take the file read off their own critical
// path: `loadFromText()` is the loader, and `load(path)` is a wrapper that
// reads the file and delegates. That leaves the read itself wanted twice,
// once per loader, and a read whose failure is part of what the install
// reports. Reading it in each loader would be two copies of the same lines
// that have to stay identical for a reason no reader can see, so it is
// written once here.
//
// The failure is the same `YAML::BadFile` the loaders threw when they
// called `YAML::LoadFile` themselves - same type, same message - because
// that is what an unopenable file was to them. The install catches it per
// slot and falls back to magenta rather than taking the application down,
// and a check that reads a tileset by path sees exactly what it saw
// before this seam opened.
inline std::string readTilesetFile(std::filesystem::path const& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input) throw YAML::BadFile(path.string());
    return {std::istreambuf_iterator<char>(input),
        std::istreambuf_iterator<char>()};
}
