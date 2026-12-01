// Test double ONLY. Never installed or used as a scientific solver.
#include <fstream>
#include <string>
#include <thread>
#include <chrono>
int main(int argc,char** argv){if(argc!=2||std::string(argv[1])!="case")return 3;std::ifstream f("case.inp");std::string s((std::istreambuf_iterator<char>(f)),{});if(s=="FAIL")return 7;if(s=="EMPTY")return 0;if(s=="TIMEOUT")std::this_thread::sleep_for(std::chrono::seconds(5));std::ofstream out("case.out");out<<"TEST DOUBLE - NOT CEA RESULTS\n";return 0;}
