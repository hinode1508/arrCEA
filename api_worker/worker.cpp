// SPDX-License-Identifier: Apache-2.0
// Standalone executable; no GPL application sources are linked.
#include "cea.h"
#include "thermochemical_case.hpp"
#include <cmath>
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <filesystem>
namespace fs=std::filesystem;
struct Failure : std::runtime_error { int code; Failure(int c,const std::string& m):std::runtime_error(m),code(c){} };
void require(cea_err e,const char* op){if(e==CEA_SUCCESS)return; int n=0;std::string msg; if(cea_last_error_message_len(&n)==CEA_SUCCESS&&n>0&&n<65536){std::vector<char> b(n+1,0);if(cea_last_error_message_buf(b.data(),int(b.size()))==CEA_SUCCESS)msg=b.data();}throw Failure(3,std::string(op)+" CEA code="+std::to_string(e)+(msg.empty()?"":": "+msg));}
struct Handles {cea_mixture reactants=nullptr,products=nullptr;cea_eqsolver solver=nullptr;cea_eqsolution solution=nullptr;cea_eqpartials partials=nullptr;~Handles(){if(partials)cea_eqpartials_destroy(&partials);if(solution)cea_eqsolution_destroy(&solution);if(solver)cea_eqsolver_destroy(&solver);if(products)cea_mixture_destroy(&products);if(reactants)cea_mixture_destroy(&reactants);}};
std::string csv(const std::string& s){std::string r="\"";for(char c:s){r+=c;if(c=='\"')r+='\"';}return r+'\"';}
void save(const std::string& name,const std::string& text){std::ofstream f(name+".tmp",std::ios::binary);f<<text;f.close();if(!f)throw Failure(4,"Cannot write "+name);fs::rename(name+".tmp",name);}
// CEA's internal constraints use R-normalized enthalpy, energy and entropy.
double solver_constraint(arr::Constraint constraint, double value) {
    using arr::Constraint;
    if (constraint == Constraint::enthalpy || constraint == Constraint::energy ||
        constraint == Constraint::entropy) {
        constexpr double cea_gas_constant_kJ_per_kmol_K = 8.3145100;
        return value / cea_gas_constant_kJ_per_kmol_K;
    }
    return value;
}

cea_equilibrium_type solver_mode(arr::EquilibriumMode mode) {
    using arr::EquilibriumMode;
    switch (mode) {
        case EquilibriumMode::tp: return CEA_TP;
        case EquilibriumMode::hp: return CEA_HP;
        case EquilibriumMode::sp: return CEA_SP;
        case EquilibriumMode::tv: return CEA_TV;
        case EquilibriumMode::uv: return CEA_UV;
        case EquilibriumMode::sv: return CEA_SV;
    }
    throw Failure(4, "Unknown equilibrium mode");
}

double read_constraint(cea_eqsolution solution, arr::Constraint constraint) {
    using arr::Constraint;
    cea_property_type property;
    switch (constraint) {
        case Constraint::temperature: property = CEA_TEMPERATURE; break;
        case Constraint::pressure: property = CEA_PRESSURE; break;
        case Constraint::volume: property = CEA_VOLUME; break;
        case Constraint::enthalpy: property = CEA_ENTHALPY; break;
        case Constraint::energy: property = CEA_ENERGY; break;
        case Constraint::entropy: property = CEA_ENTROPY; break;
        default: throw Failure(4, "Unknown equilibrium constraint");
    }
    double value;
    require(cea_eqsolution_get_property(solution, property, &value), "state constraint");
    return value;
}

void verify_constraint(cea_eqsolution solution, arr::Constraint constraint, double expected) {
    const double actual = read_constraint(solution, constraint);
    const double tolerance = std::abs(expected) * 1e-7 + 1e-7;
    if (!std::isfinite(actual) || std::abs(actual - expected) > tolerance) {
        throw Failure(5, "Equilibrium state closure failed: expected " + std::to_string(expected) +
                         ", got " + std::to_string(actual));
    }
}

int main(int argc,char** argv){try{if(argc!=2||std::string(argv[1])!="case")throw Failure(2,"Usage: arrcea_api_worker case (reads case.inp in current directory)");std::ifstream input("case.inp");const auto in=arr::parse_equilibrium_case(input);require(cea_set_log_level(CEA_LOG_WARNING),"log level");int major=0,minor=0,patch=0;require(cea_version_major(&major),"version");require(cea_version_minor(&minor),"version");require(cea_version_patch(&patch),"version");if(major!=3||minor!=3||patch!=4)throw Failure(3,"Expected CEA 3.3.4");require(cea_init(),"initialize databases");Handles h;std::vector<const char*> names;std::vector<double> weights;
for (const auto& species : in.species) {
    names.push_back(species.name.c_str());
    weights.push_back(species.amount / in.total_amount);
}
const auto name_pointers = [](const auto& list) {
    std::vector<const char*> pointers;
    for (const auto& name : list) pointers.push_back(name.c_str());
    return pointers;
};
const auto create_mixture = in.ions ? cea_mixture_create_w_ions : cea_mixture_create;
const auto has_inline = std::any_of(in.species.begin(), in.species.end(),
                                    [](const auto& species) { return !species.elements.empty(); });
std::vector<std::vector<const char*>> elements;
std::vector<cea_reactant_input> reactant_inputs;
if (has_inline) {
    elements.reserve(in.species.size());
    for (const auto& species : in.species) {
        elements.push_back(name_pointers(species.elements));
        cea_reactant_input reactant{};
        reactant.name = species.name.c_str();
        reactant.num_elements = int(elements.back().size());
        reactant.elements = elements.back().data();
        reactant.coefficients = species.coefficients.data();
        reactant_inputs.push_back(reactant);
    }
    const auto create_reactants = in.ions ? cea_mixture_create_from_input_reactants_w_ions :
                                            cea_mixture_create_from_input_reactants;
    require(create_reactants(&h.reactants, int(reactant_inputs.size()), reactant_inputs.data()),
            "inline reactants");
} else {
    require(create_mixture(&h.reactants, int(names.size()), names.data()), "reactants");
}
if (in.mole_basis) {
    std::vector<double> converted(weights.size());
    require(cea_mixture_moles_to_weights(h.reactants, int(weights.size()), weights.data(), converted.data()),
            "mole to mass conversion");
    weights.swap(converted);
}
if (in.only.empty()) {
    const auto omit = name_pointers(in.omit);
    if (has_inline) {
        const auto create_products = in.ions ? cea_mixture_create_products_from_input_reactants_w_ions :
                                               cea_mixture_create_products_from_input_reactants;
        require(create_products(&h.products, int(reactant_inputs.size()), reactant_inputs.data(),
                                int(omit.size()), omit.data()), "products from inline reactants");
    } else {
        const auto create_products = in.ions ? cea_mixture_create_from_reactants_w_ions :
                                               cea_mixture_create_from_reactants;
        require(create_products(&h.products, int(names.size()), names.data(), int(omit.size()), omit.data()),
                "products");
    }
} else {
    const auto only = name_pointers(in.only);
    require(create_mixture(&h.products, int(only.size()), only.data()), "selected products");
}
const auto insert = name_pointers(in.insert);
cea_solver_opts options;
require(cea_solver_opts_init(&options), "initialize solver options");
options.reactants = h.reactants;
options.ions = in.ions;
options.transport = in.transport;
options.trace = in.trace.value_or(options.trace);
options.ninsert = int(insert.size());
options.insert = insert.data();
require(cea_eqsolver_create_with_options(&h.solver, h.products, options), "solver");
require(cea_eqsolution_create(&h.solution,h.solver),"solution");require(cea_eqpartials_create(&h.partials,h.solver),"partials");auto rc=cea_eqsolver_solve_with_partials(h.solver,solver_mode(in.mode.mode),solver_constraint(in.mode.first,in.first),solver_constraint(in.mode.second,in.second),weights.data(),h.solution,h.partials);int converged=0;require(cea_eqsolution_get_converged(h.solution,&converged),"converged flag");if(rc!=CEA_SUCCESS||converged!=1)throw Failure(5,"CEA did not report convergence; return="+std::to_string(rc));struct Prop{const char* name;cea_property_type type;};const Prop props[]={{"temperature_K",CEA_TEMPERATURE},{"pressure_bar",CEA_PRESSURE},{"density_kg_m3",CEA_DENSITY},{"volume_m3_kg",CEA_VOLUME},{"enthalpy_kJ_kg",CEA_ENTHALPY},{"entropy_kJ_kgK",CEA_ENTROPY},{"cp_equilibrium_kJ_kgK",CEA_EQUILIBRIUM_CP},{"cp_frozen_kJ_kgK",CEA_FROZEN_CP},{"gamma_s",CEA_GAMMA_S},
{"internal_energy_kJ_kg",CEA_ENERGY},{"gibbs_energy_kJ_kg",CEA_GIBBS_ENERGY},
{"cv_equilibrium_kJ_kgK",CEA_EQUILIBRIUM_CV},{"cv_frozen_kJ_kgK",CEA_FROZEN_CV},
{"molar_mass_kg_kmol",CEA_M},{"gas_molar_mass_kg_kmol",CEA_MW}};std::ostringstream header,row;row.imbue(std::locale::classic());row<<std::setprecision(17);for(const auto& prop:props){double v;require(cea_eqsolution_get_property(h.solution,prop.type,&v),prop.name);if(!std::isfinite(v))throw Failure(5,std::string("Nonfinite property: ")+prop.name);if(prop.type==CEA_DENSITY||prop.type==CEA_VOLUME||prop.type==CEA_EQUILIBRIUM_CP||prop.type==CEA_FROZEN_CP||prop.type==CEA_GAMMA_S)if(v<=0)throw Failure(5,std::string("Nonpositive property: ")+prop.name);header<<','<<prop.name;row<<','<<v;}const Prop transport[] = {
    {"viscosity_millipoise", CEA_VISCOSITY},
    {"conductivity_equilibrium_mW_cmK", CEA_EQUILIBRIUM_CONDUCTIVITY},
    {"conductivity_frozen_mW_cmK", CEA_FROZEN_CONDUCTIVITY},
    {"prandtl_equilibrium", CEA_EQUILIBRIUM_PRANDTL},
    {"prandtl_frozen", CEA_FROZEN_PRANDTL}
};
for (const auto& prop : transport) {
    header << ',' << prop.name;
    row << ',';
    if (in.transport) {
        double value;
        require(cea_eqsolution_get_property(h.solution, prop.type, &value), prop.name);
        if (!std::isfinite(value) || value <= 0) {
            throw Failure(5, std::string("Transport property unavailable: ") + prop.name);
        }
        row << value;
    }
}
header << ",equilibrium_mode";
row << ',' << in.mode.name;
verify_constraint(h.solution, in.mode.first, in.first);
verify_constraint(h.solution, in.mode.second, in.second);
int n=0,len=0;require(cea_mixture_get_num_species(h.products,&n),"product count");require(cea_species_name_len(&len),"species name length");if(n<=0||n>100000||len<=0||len>1000)throw Failure(5,"Invalid product size");std::vector<double> mass(n), mole(n);
require(cea_eqsolution_get_species_amounts(h.solution,n,mass.data(),true),"mass fractions");
require(cea_eqsolution_get_species_amounts(h.solution,n,mole.data(),false),"mole fractions");
std::ostringstream sp;
sp.imbue(std::locale::classic());
sp << "species,mass_fraction,mole_fraction\n" << std::setprecision(17);
double mass_sum = 0, mole_sum = 0;
for (int i = 0; i < n; ++i) {
    std::vector<char> name(len + 1, 0);
    require(cea_mixture_get_species_name_buf(&h.products,i,name.data(),int(name.size())), "species name");
    for (double value : {mass[i], mole[i]}) {
        if (!std::isfinite(value) || value < -1e-12 || value > 1 + 1e-12) {
            throw Failure(5,"Invalid species fraction");
        }
    }
    mass_sum += mass[i];
    mole_sum += mole[i];
    sp << csv(name.data()) << ',' << mass[i] << ',' << mole[i] << '\n';
}
if (std::abs(mass_sum - 1) > 1e-6 || std::abs(mole_sum - 1) > 1e-6) {
    throw Failure(5,"Species fraction sum closure failed");
}
save("properties.csv","status,cea_version"+header.str()+"\nCONVERGED,3.3.4"+row.str()+"\n");save("species.csv",sp.str());save("case.out","ARRCEA_API_V1\nCONVERGED\nCEA 3.3.4\nSee properties.csv and species.csv. CEA convergence flag, state constraint closure and both species fraction sums verified. Not independent elemental closure.\n");return 0;}catch(const arr::CaseInputError& e){std::cerr<<e.what()<<'\n';return 2;}catch(const Failure& e){std::cerr<<e.what()<<'\n';return e.code;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 4;}}
