// SPDX-License-Identifier: GPL-2.0-only
#include "batch.hpp"
#include "csv.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <unordered_set>
#include <thread>
#include <cctype>
#include <cstdlib>
#include <cerrno>
#include <cwchar>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/wait.h>
#include <sys/types.h>
#include <unistd.h>
#include <signal.h>
#include <fcntl.h>
#endif
namespace arr {
using namespace std::chrono;
std::string read(const fs::path& p){auto n=fs::file_size(p);if(n>32*1024*1024)throw std::runtime_error("File too large: 32 MiB limit");std::ifstream f(p,std::ios::binary);std::string s(static_cast<size_t>(n),'\0');if(!f||(n&&!f.read(s.data(),static_cast<std::streamsize>(n))))throw std::runtime_error("Cannot read file");return s;}
void write(const fs::path& p,const std::string& s){std::ofstream f(p,std::ios::binary|std::ios::trunc);f.write(s.data(),static_cast<std::streamsize>(s.size()));f.close();if(!f)throw std::runtime_error("Cannot write file");}
static double num(const std::string& s){std::istringstream in(s);in.imbue(std::locale::classic());double d;char c;if(!(in>>d)||in>>c||!std::isfinite(d))throw std::runtime_error("Invalid finite number: "+s);return d;}
static std::string fmt(double d){std::ostringstream s;s.imbue(std::locale::classic());s<<std::setprecision(15)<<d;return s.str();}
static double positive_input(const std::string& field, const std::string& input) {
    try {
        const double value = num(input);
        if (value > 0) return value;
    } catch (const std::runtime_error&) {
    }
    throw std::runtime_error(field + " must be a positive number");
}

static void add_schedule(std::ostream& deck, const std::string& keyword,
                         const std::string& label, std::string input, double minimum) {
    std::replace(input.begin(), input.end(), ',', ' ');
    std::istringstream values(input);
    std::string token;
    std::size_t count = 0;
    deck << "  " << keyword << '=';
    while (values >> token) {
        const double value = positive_input(label, token);
        if (value < minimum) throw std::runtime_error(label + " must be at least 1");
        if (count++ % 4 == 0) deck << "\n    ";
        deck << fmt(value) << ' ';
    }
    if (!count) throw std::runtime_error("Enter at least one " + label + " point");
    deck << '\n';
}

static void add_rocket_blend(std::ostream& deck, const char* keyword, const std::string& label,
                             const std::vector<RocketIngredient>& ingredients, double temperature) {
    if (ingredients.empty()) throw std::runtime_error("Enter at least one " + label + " ingredient");

    std::vector<double> weights;
    std::unordered_set<std::string> species;
    double total = 0;
    for (const auto& ingredient : ingredients) {
        const auto& name = ingredient.species;
        if (name.empty() || name.size() > 32 ||
            name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
                                   "0123456789()+-_*./") != std::string::npos) {
            throw std::runtime_error("Enter a CEA database name for each " + label + " ingredient");
        }
        if (!species.insert(name).second) {
            throw std::runtime_error("Duplicate " + label + " ingredient: " + name);
        }
        const double weight = positive_input("Weight for " + name, ingredient.weight_grams);
        weights.push_back(weight);
        total += weight;
    }
    if (!std::isfinite(total)) throw std::runtime_error("Total " + label + " weight is too large");

    for (std::size_t i = 0; i < ingredients.size(); ++i) {
        deck << "  " << keyword << '=' << ingredients[i].species << " wt%="
             << fmt(weights[i] / total * 100) << " t,k=" << fmt(temperature) << '\n';
    }
}

Case make_rocket_sweep(const RocketSweep& input) {
    const auto pressure = positive_input("Chamber pressure", input.chamber_pressure_bar);
    const auto fuel_temperature = positive_input("Fuel temperature", input.fuel_temperature_K);
    const auto oxidizer_temperature = positive_input("Oxidizer temperature", input.oxidizer_temperature_K);
    std::ostringstream deck;
    deck << "problem rocket equilibrium case=rocket_sweep\n"
         << "  p,bar=" << fmt(pressure) << '\n';
    add_schedule(deck, "o/f", "O/F", input.of_points, 0);
    add_schedule(deck, "supar", "Expansion ratio", input.expansion_points, 1);
    deck << "reactants\n";
    add_rocket_blend(deck, "fuel", "fuel", input.fuel, fuel_temperature);
    add_rocket_blend(deck, "oxid", "oxidizer", input.oxidizer, oxidizer_temperature);
    deck << "output siunits\nend\n";
    return {"rocket_sweep", deck.str(), "", ""};
}

static bool ident(const std::string& s){return !s.empty()&&s.size()<=64&&std::all_of(s.begin(),s.end(),[](unsigned char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-';});}
static std::string fold(std::string s){for(auto& c:s)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));return s;}
static std::vector<double> values(const std::string& start, const std::string& stop,
                                  const std::string& increment) {
    const double lo = num(start), hi = num(stop), step = num(increment);
    if (step <= 0 || hi < lo) {
        throw std::runtime_error("Sweep requires stop >= start and step > 0");
    }
    const long double intervals = (static_cast<long double>(hi) - lo) / step;
    const long double last_index = std::floor(intervals + 1e-10L);
    if (!std::isfinite(last_index) || last_index >= 10000) {
        throw std::runtime_error("Maximum 10000 sweep cases");
    }
    const auto count = static_cast<size_t>(last_index) + 1;
    std::vector<double> result;
    result.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        const double value = static_cast<double>(static_cast<long double>(lo) +
                                                 i * static_cast<long double>(step));
        if (i && value <= result.back()) {
            throw std::runtime_error("Step too small for numeric precision");
        }
        result.push_back(value);
    }
    return result;
}
std::string sweep_manifest(const std::string& id,const std::string& file,const std::string& parameter,const std::string& start,const std::string& stop,const std::string& step){if(!ident(id)||!ident(parameter))throw std::runtime_error("Invalid ID or parameter label");values(start,stop,step);return studio::encode_csv({{"case_id","deck_file","parameter","start","stop","step"},{id,file,parameter,start,stop,step}});}
std::vector<Case> parse_manifest(const std::string& text,const fs::path& base){char sep=',';auto line=text.substr(0,text.find_first_of("\r\n"));if(line.find('\t')!=std::string::npos)sep='\t';else if(line.find(';')!=std::string::npos&&line.find(',')==std::string::npos)sep=';';auto t=studio::parse_delimited(text,sep);studio::validate_rectangular(t);auto col=[&](const std::string& n){auto it=std::find(t[0].begin(),t[0].end(),n);return it==t[0].end()?-1:static_cast<int>(it-t[0].begin());};int id=col("case_id"),file=col("deck_file"),param=col("parameter"),a=col("start"),b=col("stop"),c=col("step");if(id<0||file<0)throw std::runtime_error("Required headers: case_id,deck_file");for(auto& h:t[0])if(h!="case_id"&&h!="deck_file"&&h!="parameter"&&h!="start"&&h!="stop"&&h!="step")throw std::runtime_error("Unknown column: "+h);std::vector<Case> out;std::unordered_set<std::string> ids;size_t expanded_bytes=0;for(size_t i=1;i<t.size();++i){auto& r=t[i];if(!ident(r[id])||r[file].empty())throw std::runtime_error("Invalid case ID or missing deck at row "+std::to_string(i+1));auto deck=read(base/fs::u8path(r[file]));if(deck.empty()||deck.find('\0')!=std::string::npos)throw std::runtime_error("Empty or binary input deck");auto get=[&](int j){return j<0?std::string():r[j];};bool sweep=!get(param).empty()||!get(a).empty()||!get(b).empty()||!get(c).empty();auto add=[&](Case x){if(!ident(x.id)||!ids.insert(fold(x.id)).second)throw std::runtime_error("Invalid or duplicate expanded case ID: "+x.id);if(out.size()>=10000)throw std::runtime_error("Maximum 10000 cases per batch");if(x.deck.size()>128u*1024u*1024u-expanded_bytes)throw std::runtime_error("Expanded deck data exceeds 128 MiB");expanded_bytes+=x.deck.size();out.push_back(std::move(x));};if(!sweep){if(deck.find("{{VALUE}}")!=std::string::npos)throw std::runtime_error("Unexpanded template: "+r[id]);add({r[id],deck,"",""});}else{if(!ident(get(param))||get(a).empty()||get(b).empty()||get(c).empty())throw std::runtime_error("Incomplete sweep at row "+std::to_string(i+1));if(deck.find("{{VALUE}}") == std::string::npos)throw std::runtime_error("Template needs {{VALUE}}");auto v=values(get(a),get(b),get(c));for(size_t j=0;j<v.size();++j){std::string d=deck,n=fmt(v[j]);size_t pos=0;while((pos=d.find("{{VALUE}}",pos))!=std::string::npos){d.replace(pos,9,n);pos+=n.size();}add({r[id]+"_"+std::to_string(j+1),d,get(param),n});}}}if(out.empty())throw std::runtime_error("No cases");return out;}
std::string preview(const std::vector<Case>& cases) {
    std::ostringstream out;
    out << cases.size() << " expanded cases\n\n";
    for (size_t i = 0; i < std::min<size_t>(cases.size(), 10); ++i) {
        const auto& item = cases[i];
        out << item.id << "  [";
        if (const auto* mode = item.mode()) out << "structured " << mode->name;
        else out << "native CEA";
        out << "]";
        if (!item.parameter.empty()) out << "  " << item.parameter << "=" << item.value;
        out << '\n';
    }
    if (!cases.empty()) out << "\nFirst input deck:\n" << cases.front().deck;
    return out.str();
}
struct Result{std::string state,detail;int code=-1;};
static Result launch(const Config& cfg,const fs::path& dir,std::atomic_bool& cancel){auto start=steady_clock::now();
#ifdef _WIN32
 SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};HANDLE log=CreateFileW((dir/L"process.log").c_str(),GENERIC_WRITE,FILE_SHARE_READ,&sa,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);if(log==INVALID_HANDLE_VALUE)return {"PROCESS_ERROR","Cannot open log"};HANDLE nul=CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);if(nul==INVALID_HANDLE_VALUE){CloseHandle(log);return {"PROCESS_ERROR","Cannot open NUL"};}STARTUPINFOW si{};si.cb=sizeof(si);si.dwFlags=STARTF_USESTDHANDLES;si.hStdOutput=si.hStdError=log;si.hStdInput=nul;PROCESS_INFORMATION pi{};std::wstring cmd=L"\""+cfg.solver.wstring()+L"\" case";std::vector<wchar_t> env;LPWCH old=GetEnvironmentStringsW();if(!old){CloseHandle(log);CloseHandle(nul);return {"PROCESS_ERROR","Cannot read environment"};}for(auto p=old;*p;p+=wcslen(p)+1){std::wstring v=p;if(!cfg.data.empty()&&v.size()>=13&&_wcsnicmp(v.c_str(),L"CEA_DATA_DIR=",13)==0)continue;env.insert(env.end(),v.begin(),v.end());env.push_back(0);}FreeEnvironmentStringsW(old);if(!cfg.data.empty()){auto v=L"CEA_DATA_DIR="+cfg.data.wstring();env.insert(env.end(),v.begin(),v.end());env.push_back(0);}env.push_back(0);BOOL ok=CreateProcessW(cfg.solver.c_str(),cmd.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW|CREATE_UNICODE_ENVIRONMENT,env.data(),dir.c_str(),&si,&pi);CloseHandle(log);CloseHandle(nul);if(!ok)return {"PROCESS_ERROR","CreateProcess failed: "+std::to_string(GetLastError())};CloseHandle(pi.hThread);while(true){auto w=WaitForSingleObject(pi.hProcess,50);if(w==WAIT_OBJECT_0)break;if(w==WAIT_FAILED){TerminateProcess(pi.hProcess,1);WaitForSingleObject(pi.hProcess,INFINITE);CloseHandle(pi.hProcess);return {"PROCESS_ERROR","Wait failed"};}if(cancel||steady_clock::now()-start>=seconds(cfg.timeout)){TerminateProcess(pi.hProcess,1);WaitForSingleObject(pi.hProcess,INFINITE);CloseHandle(pi.hProcess);return {cancel?"CANCELLED":"TIMEOUT","Solver stopped"};}}DWORD code=0;GetExitCodeProcess(pi.hProcess,&code);CloseHandle(pi.hProcess);int ec=static_cast<int>(code);
#else
 auto pid=fork();if(pid<0)return {"PROCESS_ERROR","fork failed"};if(pid==0){if(chdir(dir.c_str()))_exit(126);int fd=open("process.log",O_WRONLY|O_CREAT|O_TRUNC,0600),nul=open("/dev/null",O_RDONLY);if(fd<0||nul<0)_exit(126);dup2(fd,1);dup2(fd,2);dup2(nul,0);close(fd);close(nul);if(!cfg.data.empty())setenv("CEA_DATA_DIR",cfg.data.c_str(),1);execl(cfg.solver.c_str(),cfg.solver.c_str(),"case",static_cast<char*>(nullptr));_exit(127);}int status=0;while(true){auto w=waitpid(pid,&status,WNOHANG);if(w==pid)break;if(w<0){if(errno==EINTR)continue;return {"PROCESS_ERROR","waitpid failed"};}if(cancel||steady_clock::now()-start>=seconds(cfg.timeout)){kill(pid,SIGKILL);while(waitpid(pid,&status,0)<0&&errno==EINTR){}return {cancel?"CANCELLED":"TIMEOUT","Solver stopped"};}std::this_thread::sleep_for(milliseconds(30));}int ec=WIFEXITED(status)?WEXITSTATUS(status):128+WTERMSIG(status);
#endif
 if(ec!=0){if(cfg.api&&ec==5)return {"NUMERICAL_REVIEW_REQUIRED","CEA convergence or closure check failed; see process.log",ec};if(cfg.api&&ec==2)return {"INVALID_INPUT","API input rejected; see process.log",ec};return {"PROCESS_ERROR","Solver returned nonzero exit code",ec};}if(!fs::is_regular_file(dir/"case.out")||fs::file_size(dir/"case.out")==0)return {"NO_OUTPUT","No nonempty case.out",ec};if(cfg.api){if(read(dir/"case.out").rfind("ARRCEA_API_V1\nCONVERGED\nCEA 3.3.4\n",0)!=0||!fs::is_regular_file(dir/"properties.csv")||!fs::is_regular_file(dir/"species.csv"))return {"PROCESS_ERROR","API completion marker or result files missing",ec};return {"API_CONVERGED","CEA convergence flag and basic checks passed",ec};}return {"OUTPUT_REVIEW_REQUIRED","Output created; convergence not verified",ec};}
static Result run_case(const Config& cfg, const fs::path& dir, const Case& item,
                       std::atomic_bool& cancel) {
    fs::create_directory(dir);
    write(dir / "case.inp", item.deck);
    try {
        const auto* mode = item.mode();
        if (cfg.api && !mode) {
            throw CaseInputError("Native CEA deck requires the native CLI backend");
        }
        if (!cfg.api && mode) {
            throw CaseInputError("Structured equilibrium deck requires the C API backend");
        }
        if (mode) {
            std::istringstream input(item.deck);
            parse_equilibrium_case(input);
        }
    } catch (const CaseInputError& error) {
        write(dir / "process.log", std::string(error.what()) + '\n');
        return {"INVALID_INPUT", error.what()};
    }
    return launch(cfg, dir, cancel);
}
int run(const Config& input,const std::vector<Case>& cases,std::atomic_bool& cancel,Progress cb){Config cfg=input;if(cfg.solver.empty()||cfg.output.empty())throw std::runtime_error("Executable and new output directory required");cfg.solver=fs::absolute(cfg.solver);cfg.output=fs::absolute(cfg.output);if(!cfg.data.empty())cfg.data=fs::absolute(cfg.data);if(!fs::is_regular_file(cfg.solver))throw std::runtime_error("CEA executable not found");if(!cfg.data.empty()&&!fs::is_directory(cfg.data))throw std::runtime_error("CEA data directory not found");if(cfg.api&&(cfg.data.empty()||!fs::is_regular_file(cfg.data/"thermo.lib")||!fs::is_regular_file(cfg.data/"trans.lib")))throw std::runtime_error("API mode requires data directory containing thermo.lib and trans.lib");if(cfg.timeout<1||cfg.timeout>86400)throw std::runtime_error("Timeout must be 1–86400 seconds");if(!fs::create_directory(cfg.output))throw std::runtime_error("Choose a new run directory (parent must exist)");studio::Table summary{{"case_id","parameter","value","status","exit_code","elapsed_ms","output_file","detail"}};write(cfg.output/"run_info.csv",studio::encode_csv({{"key","value"},{"solver_path",cfg.solver.u8string()},{"data_dir",cfg.data.u8string()},{"timeout_s",std::to_string(cfg.timeout)},{"app_version",ARRCEA_VERSION},{"backend",cfg.api?"CEA_3.3.4_C_API":"native_CEA_CLI"},{"convergence_verified",cfg.api?"per_case_CEA_flag_and_basic_checks":"no"}}));studio::Table properties, species{{"case_id","species","mass_fraction","mole_fraction"}};int errors=0;for(size_t i=0;i<cases.size();++i){auto& c=cases[i];auto dir=cfg.output/("job_"+std::to_string(i+1));auto t=steady_clock::now();Result r;std::string path;if(cancel){r={"CANCELLED","Not started"};}else{try{r=run_case(cfg,dir,c,cancel);if(fs::is_regular_file(dir/"case.out"))path=(dir.filename()/"case.out").generic_u8string();}catch(const std::exception& e){r={"PROCESS_ERROR",e.what()};}}if(r.state=="API_CONVERGED"){try{auto pt=studio::parse_delimited(read(dir/"properties.csv"),',');auto st=studio::parse_delimited(read(dir/"species.csv"),',');studio::validate_rectangular(pt);studio::validate_rectangular(st);const studio::Row original{"status","cea_version","temperature_K","pressure_bar","density_kg_m3","volume_m3_kg","enthalpy_kJ_kg","entropy_kJ_kgK","cp_equilibrium_kJ_kgK","cp_frozen_kJ_kgK","gamma_s"};
auto expected = original;
expected.insert(expected.end(), {"internal_energy_kJ_kg","gibbs_energy_kJ_kg","cv_equilibrium_kJ_kgK","cv_frozen_kJ_kgK",
                                 "molar_mass_kg_kmol","gas_molar_mass_kg_kmol"});
const auto transport_start = expected.size();
expected.insert(expected.end(), {"viscosity_millipoise","conductivity_equilibrium_mW_cmK",
                                 "conductivity_frozen_mW_cmK","prandtl_equilibrium","prandtl_frozen",
                                 "equilibrium_mode"});
const auto* mode = c.mode();
const bool original_tp = pt[0] == original && mode && mode->mode == EquilibriumMode::tp;
if(pt.size()!=2||(!original_tp&&pt[0]!=expected)||pt[1][0]!="CONVERGED"||pt[1][1]!="3.3.4"||st.size()<2||(st[0]!=studio::Row{"species","mass_fraction"}&&st[0]!=studio::Row{"species","mass_fraction","mole_fraction"}))throw std::runtime_error("Unexpected API output schema");const auto numeric_end = pt[1].size() - (original_tp ? 0 : 1);
for (size_t j = 2; j < numeric_end; ++j) {
    if (j < transport_start || !pt[1][j].empty()) num(pt[1][j]);
}
if (!original_tp && (!mode || pt[1].back() != mode->name)) {
    throw std::runtime_error("Unexpected equilibrium mode in API output");
}
if (original_tp) {
    pt[0] = expected;
    pt[1].resize(expected.size());
    pt[1].back() = "TP";
}
for(size_t j=1;j<st.size();++j){if(st[j][0].empty())throw std::runtime_error("Empty species name");num(st[j][1]);if(st[j].size()==3)num(st[j][2]);}if(properties.empty()){auto h=pt[0];h.insert(h.begin(),{"case_id","parameter","value"});properties.push_back(h);}auto v=pt[1];v.insert(v.begin(),{c.id,c.parameter,c.value});properties.push_back(v);for(size_t j=1;j<st.size();++j)species.push_back({c.id,st[j][0],st[j][1],st[j].size()==3?st[j][2]:""});}catch(const std::exception& e){r={"PROCESS_ERROR",e.what(),r.code};}}if(r.state!="OUTPUT_REVIEW_REQUIRED"&&r.state!="API_CONVERGED")++errors;summary.push_back({c.id,c.parameter,c.value,r.state,r.code<0?"":std::to_string(r.code),std::to_string(duration_cast<milliseconds>(steady_clock::now()-t).count()),path,r.detail});write(cfg.output/"case_status.csv",studio::encode_csv(summary));if(cfg.api){if(!properties.empty())write(cfg.output/"results.csv",studio::encode_csv(properties));write(cfg.output/"species.csv",studio::encode_csv(species));}if(cb)cb(i+1,cases.size(),r.state);}return errors?2:0;}
}
