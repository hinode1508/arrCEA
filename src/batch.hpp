// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "thermochemical_case.hpp"
#include <atomic>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>
namespace arr {
namespace fs=std::filesystem;
struct Case {
    std::string id, deck, parameter, value;
    const ModeSpec* mode() const { return equilibrium_mode(deck); }
};
struct RocketIngredient {
    std::string species, weight_grams;
};
struct RocketSweep {
    std::vector<RocketIngredient> fuel, oxidizer;
    std::string chamber_pressure_bar;
    std::string fuel_temperature_K, oxidizer_temperature_K;
    std::string of_points, expansion_points;
};
Case make_rocket_sweep(const RocketSweep& input);
struct Config {fs::path solver, data, output; unsigned timeout=60; bool api=false;};
using Progress=std::function<void(size_t,size_t,const std::string&)>;
std::string read(const fs::path& p);
void write(const fs::path& p,const std::string& s);
std::vector<Case> parse_manifest(const std::string& text,const fs::path& base);
std::string preview(const std::vector<Case>& cases);
std::string sweep_manifest(const std::string& id,const std::string& file,const std::string& parameter,const std::string& start,const std::string& stop,const std::string& step);
int run(const Config&,const std::vector<Case>&,std::atomic_bool&,Progress={});
}
