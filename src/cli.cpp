// SPDX-License-Identifier: GPL-2.0-only
#include "batch.hpp"
#include "csv.hpp"
#include <csignal>
#include <iostream>
#include <stdexcept>
#include <unordered_map>

namespace {
std::atomic_bool stop{false};
void interrupt(int) { stop = true; }

unsigned parse_timeout(const std::string& input) {
    size_t consumed = 0;
    const auto seconds = std::stoul(input, &consumed);
    if (consumed != input.size() || seconds < 1 || seconds > 86400) {
        throw std::runtime_error("Timeout must be 1–86400 seconds");
    }
    return static_cast<unsigned>(seconds);
}

std::vector<arr::Case> load_manifest(const arr::fs::path& path) {
    const auto manifest = arr::fs::absolute(path);
    return arr::parse_manifest(arr::read(manifest), manifest.parent_path());
}

int run(const arr::Config& cfg, const std::vector<arr::Case>& cases) {
    std::signal(SIGINT, interrupt);
    return arr::run(cfg, cases, stop, [](size_t n, size_t total, const std::string& state) {
        std::cout << n << "/" << total << " " << state << std::endl;
    });
}

int run_project(const arr::fs::path& file, const arr::fs::path& output) {
    const auto project = arr::fs::absolute(file);
    const auto fields = studio::parse_csv(arr::read(project));
    studio::validate_rectangular(fields);
    if (fields.front() != studio::Row{"key", "value"}) {
        throw std::runtime_error("Project CSV requires key,value headers");
    }
    std::unordered_map<std::string, std::string> values;
    for (size_t i = 1; i < fields.size(); ++i) {
        const auto& row = fields[i];
        const auto& key = row[0];
        if (key != "manifest" && key != "solver" && key != "backend" &&
            key != "data" && key != "timeout_seconds") {
            throw std::runtime_error("Unknown project key: " + key);
        }
        if (!values.emplace(key, row[1]).second) {
            throw std::runtime_error("Duplicate project key: " + key);
        }
    }
    if (values["manifest"].empty() || values["solver"].empty()) {
        throw std::runtime_error("Project requires manifest and solver paths");
    }
    const auto& backend = values["backend"];
    if (backend != "native" && backend != "api") {
        throw std::runtime_error("Project backend must be native or api");
    }
    const auto& data = values["data"];
    const auto& timeout = values["timeout_seconds"];
    const auto base = project.parent_path();
    arr::Config cfg;
    cfg.solver = base / arr::fs::u8path(values["solver"]);
    cfg.output = output;
    cfg.api = backend == "api";
    if (!data.empty()) cfg.data = base / arr::fs::u8path(data);
    if (!timeout.empty()) cfg.timeout = parse_timeout(timeout);
    return run(cfg, load_manifest(base / arr::fs::u8path(values["manifest"])));
}
}

int main(int argc, char** argv) {
    try {
        if (argc < 3) {
            std::cerr << "arrCEA " ARRCEA_VERSION "\n"
                      << "arrcea_batch preview manifest.csv\n"
                      << "arrcea_batch run manifest.csv CEA_EXECUTABLE NEW_RUN_DIR [DATA_DIR|-] [TIMEOUT_SECONDS]\n"
                      << "arrcea_batch run-api manifest.csv API_WORKER NEW_RUN_DIR DATA_DIR [TIMEOUT_SECONDS]\n"
                      << "arrcea_batch run-project project.csv NEW_RUN_DIR\n";
            return 1;
        }
        const std::string mode = argv[1];
        const auto file = arr::fs::u8path(argv[2]);
        if (mode == "preview" && argc == 3) {
            std::cout << arr::preview(load_manifest(file));
            return 0;
        }
        if (mode == "run-project" && argc == 4) {
            return run_project(file, arr::fs::u8path(argv[3]));
        }
        if ((mode != "run" && mode != "run-api") || argc < 5 || argc > 7) {
            throw std::runtime_error("Invalid arguments");
        }
        arr::Config cfg{arr::fs::u8path(argv[3]), {}, arr::fs::u8path(argv[4]), 60, mode == "run-api"};
        if (argc > 5 && std::string(argv[5]) != "-") cfg.data = arr::fs::u8path(argv[5]);
        if (argc > 6) cfg.timeout = parse_timeout(argv[6]);
        return run(cfg, load_manifest(file));
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
