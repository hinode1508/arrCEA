// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <string>
#include <string_view>
#include <vector>
namespace studio {
using Row=std::vector<std::string>;
using Table=std::vector<Row>;
Table parse_delimited(std::string_view input, char delimiter);
Table parse_csv(std::string_view input);
std::string encode_csv(const Table& table);
void validate_rectangular(const Table& table);
}
