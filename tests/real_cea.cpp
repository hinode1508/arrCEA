#include "batch.hpp"
#include "csv.hpp"
#include <cmath>
#include <algorithm>
#include <sstream>
#include <iostream>
#include <stdexcept>
void check(bool b,const char* message){if(!b)throw std::runtime_error(message);}
void near(double a,double b,double tolerance,const char* message){check(std::isfinite(a)&&std::abs(a-b)<=tolerance,message);}
void check_case_routing(arr::Config cfg, const arr::fs::path& root) {
    const arr::Case tp{"typed",
        "ARRCEA_TP_V1\r\ntemperature_C 26.85\r\npressure_kPa 100\r\nspecies \"Ar\" 2\r\n",
        "", ""};
    const arr::Case native{"native",
        "problem case=Inert-Single tp p(bar)=1 t(k)=300\nreactants\n name=Ar moles=1\n"
        "output siunits\nend\n", "", ""};
    const auto preview = arr::preview({tp, native});
    check(preview.find("typed  [structured TP]") != std::string::npos, "TP preview");
    check(preview.find("native  [native CEA]") != std::string::npos, "native preview");

    std::atomic_bool cancel{false};
    cfg.output = root / "format_mismatch";
    const auto& wrong = cfg.api ? native : tp;
    const auto& right = cfg.api ? tp : native;
    check(arr::run(cfg, {wrong, right}, cancel) == 2, "wrong input format fails batch");
    const auto status = studio::parse_delimited(arr::read(cfg.output / "case_status.csv"), ',');
    check(status.size() == 3 && status[1][3] == "INVALID_INPUT", "mismatch reported");
    check(status[2][3] == (cfg.api ? "API_CONVERGED" : "OUTPUT_REVIEW_REQUIRED"),
          "next compatible case still runs");
    const auto job = cfg.output / "job_1";
    check(arr::read(job / "case.inp") == wrong.deck, "input retained byte for byte");
    check(arr::read(job / "process.log").find("requires") != std::string::npos,
          "mismatch diagnostic retained");
    check(!arr::fs::exists(job / "case.out"), "mismatched deck produces no solver output");
    if (cfg.api) {
        const auto properties = studio::parse_csv(arr::read(cfg.output / "results.csv"));
        near(std::stod(properties[1][5]), 300, 1e-9, "Celsius converted to Kelvin");
        near(std::stod(properties[1][6]), 1, 1e-9, "kPa converted to bar");
    }

}
void check_equilibrium_modes(arr::Config cfg, const arr::fs::path& root,
                             const studio::Row& reference) {
    // Round-trip an independently checked single-Ar TP state through each
    // constrained solve using the enthalpy and entropy reference of CEA.
    const auto state = [&](const char* key, size_t column) {
        return std::string(key) + " " + reference.at(column) + "\n";
    };
    const auto t = state("temperature_K", 5), p = state("pressure_bar", 6);
    const auto v = state("volume_m3_kg", 8), h = state("enthalpy_kJ_kg", 9);
    const auto entropy = state("entropy_kJ_kgK", 10), u = state("internal_energy_kJ_kg", 14);
    std::vector<arr::Case> cases;
    for (const auto& entry : std::vector<std::pair<std::string, std::string>>{
             {"HP", h + p}, {"SP", entropy + p}, {"TV", t + v},
             {"UV", u + v}, {"SV", entropy + v}}) {
        cases.push_back({entry.first, "ARRCEA_" + entry.first + "_V1\n" +
                         entry.second + "species Ar 1\n", "", ""});
    }
    std::atomic_bool cancel{false};
    cfg.output = root / "all_equilibrium_modes";
    check(arr::run(cfg, cases, cancel) == 0, "all constrained equilibrium modes converge");
    const auto results = studio::parse_csv(arr::read(cfg.output / "results.csv"));
    check(results.size() == cases.size() + 1 && results[0].back() == "equilibrium_mode",
          "one result per mode");
    for (size_t i = 1; i < results.size(); ++i) {
        check(results[i].back() == cases[i - 1].id, "mode label");
        near(std::stod(results[i][5]), std::stod(reference[5]), 1e-4, "same recovered temperature");
        near(std::stod(results[i][6]), std::stod(reference[6]), 1e-6, "same recovered pressure");
        near(std::stod(results[i][7]), std::stod(reference[7]), 1e-5, "same recovered density");
    }
}

void check_equilibrium_options(arr::Config cfg, const arr::fs::path& root) {
    cfg.output = root / "equilibrium_options";
    const arr::Case mixture{"mole_basis",
        "ARRCEA_TP_V1\ntemperature_K 400\npressure_bar 1\nbasis mole\n"
        "species Ar 1\nspecies He 1\nonly Ar He\ntransport yes\ntrace 1e-8\n", "", ""};
    std::atomic_bool cancel{false};
    const arr::Case custom{"inline_argon",
        "ARRCEA_TP_V1\ntemperature_K 300\npressure_bar 1\nreactant LabAr 1 Ar 1\n", "", ""};
    const arr::Case ionized{"ionized_argon",
        "ARRCEA_TP_V1\ntemperature_K 8000\npressure_bar 1\nspecies Ar 1\nions yes\n", "", ""};
    const arr::Case condensed{"condensed_water",
        "ARRCEA_TP_V1\ntemperature_K 350\npressure_bar 1\nspecies H2O 1\nspecies Ar 1\n"
        "insert H2O(L)\n", "", ""};
    const arr::Case omitted{"omitted_liquid",
        "ARRCEA_TP_V1\ntemperature_K 700\npressure_bar 1\nspecies H2O 1\nomit H2O(L)\n", "", ""};
    check(arr::run(cfg, {mixture, custom, ionized, condensed, omitted}, cancel) == 0,
          "equilibrium options solve");
    const auto fraction = [&](int job, const std::string& name) {
        const auto rows = studio::parse_csv(arr::read(cfg.output /
            ("job_" + std::to_string(job)) / "species.csv"));
        for (size_t i = 1; i < rows.size(); ++i) {
            if (rows[i][0] == name) return std::stod(rows[i][1]);
        }
        return -1.0;
    };
    check(fraction(3, "Ar+") > 0, "ionized species present");
    check(fraction(4, "H2O(L)") > 0, "seeded condensed phase present");
    check(fraction(5, "H2O(L)") < 0, "omitted species absent");
    const auto species = studio::parse_csv(arr::read(cfg.output / "job_1" / "species.csv"));
    check(species.size() == 3, "selected products");
    const auto results = studio::parse_csv(arr::read(cfg.output / "results.csv"));
    for (size_t i = 1; i < species.size(); ++i) {
        near(std::stod(species[i][2]), 0.5, 1e-8, "equal mole fractions");
    }
    near(std::stod(results[2][7]), 1e5 * 0.039948 / (8.314462618 * 300), 1e-4,
         "inline argon agrees with database argon");
    for (const std::string name : {"viscosity_millipoise", "prandtl_equilibrium", "conductivity_frozen_mW_cmK"}) {
        const auto column = std::find(results[0].begin(), results[0].end(), name);
        check(column != results[0].end() && std::stod(results[1][column - results[0].begin()]) > 0,
              "positive transport property");
    }
}

void check_rocket_sweep(arr::Config cfg, const arr::fs::path& root) {
    cfg.output = root / "generated_rocket_sweep";
    arr::RocketSweep parameters{
        {{"Ar", "30"}, {"Ne", "10"}}, {{"He", "1"}, {"Kr", "3"}},
        "1", "1200", "1500", "0.7, 1.9", "2 4\n7"
    };
    const auto item = arr::make_rocket_sweep(parameters);
    for (const std::string expected : {"fuel=Ar wt%=75", "fuel=Ne wt%=25",
                                       "oxid=He wt%=25", "oxid=Kr wt%=75"}) {
        check(item.deck.find(expected) != std::string::npos, "normalize each blend independently");
    }
    std::atomic_bool cancel{false};
    check(arr::run(cfg, {item}, cancel) == 0, "generated sweep runs with native CEA");
    const auto output = arr::read(cfg.output / "job_1" / "case.out");
    std::istringstream lines(output);
    unsigned ratio_rows = 0, area_rows = 0;
    for (std::string line; std::getline(lines, line);) {
        if (line.find("O/F =") != std::string::npos) {
            check(line.find(ratio_rows == 0 ? "0.70000" : "1.90000") != std::string::npos,
                  "requested O/F point");
            ++ratio_rows;
        }
        if (line.find("Ae/At") != std::string::npos && line.find("7.0000") != std::string::npos) {
            check(line.find("2.0000") != std::string::npos && line.find("4.0000") != std::string::npos,
                  "requested area points");
            ++area_rows;
        }
    }
    check(ratio_rows == 2 && area_rows == 2, "each O/F point gets all expansion points");
    parameters.expansion_points = "0.8";
    bool invalid = false;
    try {
        arr::make_rocket_sweep(parameters);
    } catch (const std::runtime_error&) {
        invalid = true;
    }
    check(invalid, "invalid expansion ratio rejected before launch");
}

int main(int argc,char** argv){try{check(argc==5,"Expected worker, CLI, data, work directory");auto root=arr::fs::path(argv[4]);arr::fs::remove_all(root);arr::fs::create_directories(root);std::atomic_bool cancel{false};arr::Config cfg{argv[1],argv[3],root/"api",30,true};std::vector<arr::Case> cases;for(int t=300;t<=500;t+=50)cases.push_back({"argon_"+std::to_string(t),"ARRCEA_TP_V1\ntemperature_K "+std::to_string(t)+"\npressure_bar 1\nspecies Ar 1\n","temperature_K",std::to_string(t)});cases.push_back({"mixture","ARRCEA_TP_V1\ntemperature_K 300\npressure_bar 1\nspecies Ar 1\nspecies He 1\n","",""});check(arr::run(cfg,cases,cancel)==0,"API batch failed");auto tbl=studio::parse_delimited(arr::read(cfg.output/"results.csv"),',');check(tbl.size()==7,"six aggregate results expected");for(int i=1;i<=5;++i){double t=250+50*i;near(std::stod(tbl[i][5]),t,1e-9,"T closure");near(std::stod(tbl[i][6]),1,1e-9,"P closure");near(std::stod(tbl[i][7]),1e5*0.039948/(8.314462618*t),1e-4,"ideal gas density");near(std::stod(tbl[i][11]),2.5*8.314462618/39.948,1e-5,"monatomic ideal gas cp");near(std::stod(tbl[i][13]),5.0/3,1e-8,"monatomic gamma");}near(std::stod(tbl[6][13]),5.0/3,1e-8,"mixture gamma");const double molar_mass = 2 / (1 / 39.948 + 1 / 4.002602);
near(std::stod(tbl[6][7]), 1e5 * molar_mass / (1000 * 8.314462618 * 300), 1e-5,
     "Ar/He mixture density");
near(std::stod(tbl[6][11]), 2.5 * 8.314462618 / molar_mass, 1e-4, "Ar/He mixture heat capacity");
auto sp=studio::parse_delimited(arr::read(cfg.output/"job_6/species.csv"),',');check(sp.size()==3,"Ar/He products");check(sp[0] == studio::Row{"species","mass_fraction","mole_fraction"}, "species schema");
for (size_t j = 1; j < sp.size(); ++j) {
    near(std::stod(sp[j][1]), 0.5, 1e-8, "mixture mass fraction");
    const double expected = sp[j][0] == "Ar" ? 4.002602 / (39.948 + 4.002602) :
                                               39.948 / (39.948 + 4.002602);
    near(std::stod(sp[j][2]), expected, 1e-6, "mixture mole fraction");
}check_equilibrium_modes(cfg, root, tbl[3]);check_equilibrium_options(cfg, root);cfg.output=root/"invalid";check(arr::run(cfg,{{"negative","ARRCEA_TP_V1\ntemperature_K -1\npressure_bar 1\nspecies Ar 1\n","",""},{"unknown","ARRCEA_TP_V1\ntemperature_K 300\npressure_bar 1\nspecies NotARealSpecies 1\n","",""}},cancel)==2,"invalid cases should fail");auto status=arr::read(cfg.output/"case_status.csv");check(status.find("INVALID_INPUT")!=std::string::npos&&status.find("API_CONVERGED")==std::string::npos,"invalid case status");check(!arr::fs::exists(cfg.output/"results.csv"),"invalid results must not be aggregated");check_case_routing(cfg, cfg.output);cfg={argv[2],argv[3],root/"native",30,false};check(arr::run(cfg,{{"native","problem case=Inert-Single tp p(bar)=1 t(k)=300\nreactants\n name=Ar moles=1\noutput siunits\nend\n","",""}},cancel)==0,"native CEA failed");auto out=arr::read(cfg.output/"job_1/case.out");check(out.find("1.66667")!=std::string::npos&&out.find("0.52033")!=std::string::npos,"native CLI benchmark");check(arr::read(cfg.output/"case_status.csv").find("OUTPUT_REVIEW_REQUIRED")!=std::string::npos,"native CLI must remain review-required");check_case_routing(cfg, cfg.output);check_rocket_sweep(cfg, root);std::cout<<"Real CEA: 6 TP successes; 2 invalid cases rejected; 1 native CLI case. Analytic density, cp, gamma and composition checks passed.\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
