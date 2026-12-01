// SPDX-License-Identifier: GPL-2.0-only OR Apache-2.0
#pragma once
#include <cmath>
#include <array>
#include <optional>
#include <iomanip>
#include <istream>
#include <locale>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace arr {

inline constexpr std::string_view tp_header = "ARRCEA_TP_V1";

enum class EquilibriumMode { tp, hp, sp, tv, uv, sv };
enum class Constraint { temperature, pressure, volume, enthalpy, energy, entropy };

struct ModeSpec {
    EquilibriumMode mode;
    std::string_view name, header;
    Constraint first, second;
};

inline constexpr std::array<ModeSpec, 6> modes{{
    {EquilibriumMode::tp, "TP", tp_header, Constraint::temperature, Constraint::pressure},
    {EquilibriumMode::hp, "HP", "ARRCEA_HP_V1", Constraint::enthalpy, Constraint::pressure},
    {EquilibriumMode::sp, "SP", "ARRCEA_SP_V1", Constraint::entropy, Constraint::pressure},
    {EquilibriumMode::tv, "TV", "ARRCEA_TV_V1", Constraint::temperature, Constraint::volume},
    {EquilibriumMode::uv, "UV", "ARRCEA_UV_V1", Constraint::energy, Constraint::volume},
    {EquilibriumMode::sv, "SV", "ARRCEA_SV_V1", Constraint::entropy, Constraint::volume}
}};

inline const ModeSpec* equilibrium_mode(std::string_view deck) {
    auto header = deck.substr(0, deck.find('\n'));
    if (!header.empty() && header.back() == '\r') header.remove_suffix(1);
    for (const auto& mode : modes) {
        if (header == mode.header) return &mode;
    }
    return nullptr;
}

struct StateField {
    std::string_view key;
    Constraint constraint;
    double scale = 1;
    double offset = 0;
};

inline constexpr StateField state_fields[] = {
    {"temperature_K", Constraint::temperature},
    {"temperature_C", Constraint::temperature, 1, 273.15},
    {"pressure_bar", Constraint::pressure},
    {"pressure_kPa", Constraint::pressure, 0.01},
    {"pressure_MPa", Constraint::pressure, 10},
    {"pressure_atm", Constraint::pressure, 1.01325},
    {"volume_m3_kg", Constraint::volume},
    {"enthalpy_kJ_kg", Constraint::enthalpy},
    {"internal_energy_kJ_kg", Constraint::energy},
    {"entropy_kJ_kgK", Constraint::entropy}
};

inline const StateField* state_field(std::string_view key) {
    for (const auto& field : state_fields) {
        if (key == field.key) return &field;
    }
    return nullptr;
}

inline bool requires_positive(Constraint constraint) {
    return constraint == Constraint::temperature || constraint == Constraint::pressure ||
           constraint == Constraint::volume;
}

struct SpeciesAmount {
    std::string name;
    double amount;
    std::vector<std::string> elements;
    std::vector<double> coefficients;
};

struct EquilibriumCase {
    ModeSpec mode;
    double first, second;
    std::vector<SpeciesAmount> species;
    double total_amount = 0;
    bool mole_basis = false, ions = false, transport = false;
    std::optional<double> trace;
    std::vector<std::string> only, omit, insert;
};

class CaseInputError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

inline EquilibriumCase parse_equilibrium_case(std::istream& input) {
    std::string line;
    if (!std::getline(input, line)) throw CaseInputError("Missing equilibrium case header");
    const auto* mode = equilibrium_mode(line);
    if (!mode) throw CaseInputError("Expected an ARRCEA equilibrium deck header");
    std::optional<double> first, second;
    EquilibriumCase result{*mode, 0, 0, {}};
    std::set<std::string> names, options;
    std::size_t lines = 0;
    while (std::getline(input, line)) {
        if (++lines > 10000) throw CaseInputError("Too many input lines");
        std::istringstream fields(line);
        fields.imbue(std::locale::classic());
        std::string key, extra;
        if (!(fields >> key) || key.front() == '#') continue;
        if (const auto* field = state_field(key)) {
            if (field->constraint != mode->first && field->constraint != mode->second) {
                throw CaseInputError("State field does not apply to " + std::string(mode->name) + ": " + key);
            }
            auto& canonical = field->constraint == mode->first ? first : second;
            if (canonical) throw CaseInputError("Duplicate state field: " + key);
            double value;
            if (!(fields >> value) || !std::isfinite(value) || fields >> extra) {
                throw CaseInputError("Invalid state: " + key);
            }
            value = value * field->scale + field->offset;
            if (!std::isfinite(value) || (requires_positive(field->constraint) && value <= 0)) {
                throw CaseInputError("Invalid absolute state: " + key);
            }
            canonical = value;
        } else if (key == "species" || key == "reactant") {
            SpeciesAmount species;
            if (!(fields >> std::quoted(species.name) >> species.amount) ||
                species.name.empty() || species.name.size() > 100 ||
                species.name.find('\0') != std::string::npos ||
                !std::isfinite(species.amount) || species.amount <= 0 ||
                !names.insert(species.name).second) {
                throw CaseInputError("Invalid or duplicate species amount");
            }
            if (key == "reactant") {
                std::set<std::string> elements;
                for (std::string element; fields >> element;) {
                    for (char& letter : element) {
                        if (letter >= 'a' && letter <= 'z') letter -= 'a' - 'A';
                        if (letter < 'A' || letter > 'Z') {
                            throw CaseInputError("Expected an element symbol in inline reactant");
                        }
                    }
                    double coefficient;
                    if (element.size() > 2 || !(fields >> coefficient) ||
                        !std::isfinite(coefficient) || coefficient <= 0 ||
                        !elements.insert(element).second || elements.size() > 5) {
                        throw CaseInputError("Invalid element or coefficient in inline reactant");
                    }
                    species.elements.push_back(element);
                    species.coefficients.push_back(coefficient);
                }
                if (species.elements.empty()) throw CaseInputError("Inline reactant requires an elemental formula");
            } else if (fields >> extra) {
                throw CaseInputError("Unexpected value after species amount");
            }
            result.total_amount += species.amount;
            result.species.push_back(species);
        } else if (key == "only" || key == "omit" || key == "insert") {
            auto& list = key == "only" ? result.only : key == "omit" ? result.omit : result.insert;
            std::string name;
            while (fields >> std::ws && fields.peek() != std::char_traits<char>::eof()) {
                if (!(fields >> std::quoted(name)) || name.empty() || name.size() > 100 ||
                    name.find('\0') != std::string::npos || list.size() >= 100) {
                    throw CaseInputError("Invalid product list: " + key);
                }
                list.push_back(name);
            }
            if (list.empty()) throw CaseInputError("Empty product list: " + key);
        } else if (key == "basis" || key == "ions" || key == "transport" || key == "trace") {
            if (!options.insert(key).second) throw CaseInputError("Duplicate option: " + key);
            if (key == "trace") {
                double value;
                if (!(fields >> value) || !std::isfinite(value) || value <= 0 || value > 1 || fields >> extra) {
                    throw CaseInputError("Trace must be greater than zero and at most one");
                }
                result.trace = value;
            } else {
                std::string value;
                if (!(fields >> value) || fields >> extra) throw CaseInputError("Invalid option: " + key);
                if (key == "basis") {
                    if (value != "mass" && value != "mole") throw CaseInputError("Basis must be mass or mole");
                    result.mole_basis = value == "mole";
                } else {
                    if (value != "yes" && value != "no") throw CaseInputError("Use yes or no for " + key);
                    (key == "ions" ? result.ions : result.transport) = value == "yes";
                }
            }
        } else {
            throw CaseInputError("Unknown input field: " + key);
        }
    }
    if (input.bad()) throw CaseInputError("Cannot read input");
    if (!first || !second || result.species.empty() || result.species.size() > 100 ||
        !std::isfinite(result.total_amount)) {
        throw CaseInputError("Both state constraints and 1–100 positive species amounts are required");
    }
    if (!result.only.empty() && !result.omit.empty()) {
        throw CaseInputError("Select only or omit, not both");
    }
    result.first = *first;
    result.second = *second;
    return result;
}

} // namespace arr
