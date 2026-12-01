// SPDX-License-Identifier: GPL-2.0-only
#include "csv.hpp"
#include <stdexcept>
#include <unordered_set>
namespace studio {
Table parse_delimited(std::string_view s,char delimiter){
 if(delimiter!=','&&delimiter!='\t'&&delimiter!=';')throw std::runtime_error("Unsupported delimiter");
 if(s.substr(0,3)=="\xef\xbb\xbf") s.remove_prefix(3);
 Table t; Row r; std::string f; bool quoted=false, closed=false, pending=false;
 auto field=[&]{r.push_back(f); f.clear(); closed=false;};
 auto row=[&]{field(); t.push_back(r); r.clear(); pending=false;};
 for(size_t i=0;i<s.size();++i){ char c=s[i];
  if(quoted){if(c=='"'){if(i+1<s.size()&&s[i+1]=='"'){f+='"';++i;}else{quoted=false;closed=true;}}else f+=c;continue;}
  if(c==delimiter){field();pending=true;continue;}
  if(c=='\r'||c=='\n'){if(c=='\r'&&i+1<s.size()&&s[i+1]=='\n')++i;row();continue;}
  if(closed)throw std::runtime_error("Unexpected character after closing quote");
  if(c=='"'){if(!f.empty())throw std::runtime_error("Quote in unquoted field");quoted=true;pending=true;}else{f+=c;pending=true;}
 }
 if(quoted)throw std::runtime_error("Unclosed quoted field");
 if(pending||!r.empty()||closed)row();
 return t;
}
Table parse_csv(std::string_view s){return parse_delimited(s,',');}
void validate_rectangular(const Table& t){
 if(t.empty())throw std::runtime_error("Empty CSV");
 std::unordered_set<std::string> names;
 for(const auto& h:t.front())if(h.empty()||!names.insert(h).second)throw std::runtime_error("Empty or duplicate header");
 for(size_t i=1;i<t.size();++i)if(t[i].size()!=t.front().size())throw std::runtime_error("Column count mismatch at record "+std::to_string(i+1));
}
std::string encode_csv(const Table& t){std::string out;for(const auto& r:t){bool first=true;for(const auto& f:r){if(!first)out+=',';first=false;out+='"';for(char c:f){out+=c;if(c=='"')out+='"';}out+='"';}out+="\r\n";}return out;}
}
