#include "batch.hpp"
#include <iostream>
#include <stdexcept>
#include <thread>
#include <chrono>
void check(bool b,const char* s){if(!b)throw std::runtime_error(s);}
int main(int argc,char** argv){try{auto p=arr::fs::path(argv[2]);arr::fs::remove_all(p);arr::fs::create_directories(p);arr::write(p/"a.inp","problem tp t(k)={{VALUE}} p(bar)=1\nend\n");arr::write(p/"plain.inp","plain");auto cs=arr::parse_manifest("deck_file\tcase_id\tparameter\tstart\tstop\tstep\na.inp\tscan\tT\t300\t500\t50\nplain.inp\tone\t\t\t\t\n",p);check(cs.size()==6,"count");check(cs[4].value=="500"&&cs[0].deck.find("300")!=std::string::npos,"substitution");check(arr::parse_manifest(arr::sweep_manifest("test","a.inp","x","0.1","0.3","0.1"),p).size()==3,"fraction sweep");
const auto limit_sweep = arr::sweep_manifest("limit", "a.inp", "x", "0", "9999.5", "1");
const auto limit_cases = arr::parse_manifest(limit_sweep, p);
check(limit_cases.size() == 10000 && limit_cases.back().value == "9999",
      "10000-case sweep with a non-aligned stop");
bool exceeds_limit = false;
try {
    arr::sweep_manifest("limit", "a.inp", "x", "0", "10000", "1");
} catch (const std::runtime_error&) {
    exceeds_limit = true;
}
check(exceeds_limit, "reject a 10001-case sweep");
bool rejected=false;try{arr::parse_manifest("case_id,deck_file\nA,plain.inp\na,plain.inp\n",p);}catch(...){rejected=true;}check(rejected,"duplicate");rejected=false;try{arr::sweep_manifest("x","a.inp","x","1","2","0");}catch(...){rejected=true;}check(rejected,"zero step");std::atomic_bool cancel{false};arr::Config cfg{argv[1],{},p/"run",1};cs={{"ok","ok","",""},{"bad","FAIL","",""},{"missing","EMPTY","",""},{"slow","TIMEOUT","",""}};check(arr::run(cfg,cs,cancel)==2,"return code");auto s=arr::read(cfg.output/"case_status.csv");for(auto token:{"OUTPUT_REVIEW_REQUIRED","PROCESS_ERROR","NO_OUTPUT","TIMEOUT"})check(s.find(token)!=std::string::npos,token);check(arr::fs::is_regular_file(cfg.output/"job_1/case.out"),"raw output");cancel=true;cfg.output=p/"cancel";check(arr::run(cfg,cs,cancel)==2,"cancel exit");check(arr::read(cfg.output/"case_status.csv").find("CANCELLED")!=std::string::npos,"cancel");std::cout<<"Batch workflow tests passed; mock process only.\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
