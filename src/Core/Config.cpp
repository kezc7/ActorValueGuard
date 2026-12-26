// SPDX-License-Identifier: GPL-3.0-or-later
#include "ActorValueGuard/Config.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <fstream>
#include <sstream>

namespace ActorValueGuard
{
	namespace
	{
		[[nodiscard]] bool ParseBool(std::string_view value, bool fallback)
		{
			const auto low = ToLowerCopy(TrimCopy(value));
			if (low == "true" || low == "1" || low == "yes" || low == "on") {
				return true;
			}
			if (low == "false" || low == "0" || low == "no" || low == "off") {
				return false;
			}
			return fallback;
		}

		[[nodiscard]] std::uint32_t ParseUInt32(std::string_view value, std::uint32_t fallback)
		{
			const auto trimmed = TrimCopy(value);
			if (trimmed.empty()) {
				return fallback;
			}
			std::uint32_t parsed = 0;
			const auto [ptr, ec] = std::from_chars(trimmed.data(), trimmed.data() + trimmed.size(), parsed, 10);
			if (ec != std::errc{} || ptr != trimmed.data() + trimmed.size()) {
				return fallback;
			}
			return parsed;
		}

		void StripInlineComment(std::string& value)
		{
			for (std::size_t i = 0; i < value.size(); ++i) {
				if (value[i] == ';' || value[i] == '#') {
					if (i == 0 || std::isspace(static_cast<unsigned char>(value[i - 1]))) {
						value.resize(i);
						break;
					}
				}
			}
		}

		[[nodiscard]] std::string StripQuotes(std::string_view sv)
		{
			auto s = TrimCopy(sv);
			if (s.size() >= 2 && s.front() == '"' && s.back() == '"') {
				return s.substr(1, s.size() - 2);
			}
			return s;
		}
	}

	std::string TrimCopy(std::string_view sv)
	{
		std::size_t start = 0;
		while (start < sv.size() && std::isspace(static_cast<unsigned char>(sv[start]))) {
			++start;
		}
		std::size_t end = sv.size();
		while (end > start && std::isspace(static_cast<unsigned char>(sv[end - 1]))) {
			--end;
		}
		return std::string{ sv.substr(start, end - start) };
	}

	std::string ToLowerCopy(std::string_view sv)
	{
		std::string out{ sv };
		std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
			return static_cast<char>(std::tolower(c));
		});
		return out;
	}

	std::string StripSeparatorsLower(std::string_view sv)
	{
		std::string out;
		out.reserve(sv.size());
		for (const unsigned char c : sv) {
			if (c == ' ' || c == '\t' || c == '_' || c == '-') {
				continue;
			}
			out.push_back(static_cast<char>(std::tolower(c)));
		}
		return out;
	}

	Config ParseConfigText(std::string_view iniText)
	{
		Config             cfg{};
		std::string        section;
		std::istringstream stream{ std::string{ iniText } };
		std::string        line;

		while (std::getline(stream, line)) {
			if (!line.empty() && line.back() == '\r') {
				line.pop_back();
			}
			if (line.size() >= 3 &&
			    static_cast<unsigned char>(line[0]) == 0xEF &&
			    static_cast<unsigned char>(line[1]) == 0xBB &&
			    static_cast<unsigned char>(line[2]) == 0xBF) {
				line.erase(0, 3);
			}

			auto trimmed = TrimCopy(line);
			if (trimmed.empty() || trimmed[0] == ';' || trimmed[0] == '#') {
				continue;
			}
			if (trimmed.front() == '[' && trimmed.back() == ']') {
				section = ToLowerCopy(TrimCopy(trimmed.substr(1, trimmed.size() - 2)));
				continue;
			}

			const auto eq = trimmed.find('=');
			if (eq == std::string::npos) {
				continue;
			}

			const auto rawKey = StripQuotes(trimmed.substr(0, eq));
			const auto key = ToLowerCopy(rawKey);
			std::string val = trimmed.substr(eq + 1);
			StripInlineComment(val);
			val = StripQuotes(val);

			if (section == "general") {
				if (key == "benabled") {
					cfg.enabled = ParseBool(val, cfg.enabled);
				} else if (key == "uloglevel") {
					cfg.logLevel = std::clamp(ParseUInt32(val, cfg.logLevel), 0u, 4u);
				} else if (key == "blogrepairedcalls") {
					cfg.logRepairedCalls = ParseBool(val, cfg.logRepairedCalls);
				} else if (key == "blogunresolvedcalls") {
					cfg.logUnresolvedCalls = ParseBool(val, cfg.logUnresolvedCalls);
				} else if (key == "umaxuniquelogentries") {
					cfg.maxUniqueLogEntries = std::clamp(ParseUInt32(val, cfg.maxUniqueLogEntries), 16u, 8192u);
				}
			} else if (section == "repair") {
				if (key == "bfixwhitespaceandseparators") {
					cfg.fixWhitespaceAndSeparators = ParseBool(val, cfg.fixWhitespaceAndSeparators);
				} else if (key == "bfixvariablezeropadding") {
					cfg.fixVariableZeroPadding = ParseBool(val, cfg.fixVariableZeroPadding);
				} else if (key == "bfixknownaliases") {
					cfg.fixKnownAliases = ParseBool(val, cfg.fixKnownAliases);
				} else if (key == "bfixsinglechartypos") {
					cfg.fixSingleCharTypos = ParseBool(val, cfg.fixSingleCharTypos);
				}
			} else if (section == "customaliases") {
				if (!key.empty() && !val.empty()) {
					cfg.customAliases[key] = val;
				}
			}
		}

		return cfg;
	}

	Config LoadConfigFile(const std::filesystem::path& path)
	{
		std::ifstream file(path, std::ios::binary);
		if (!file) {
			return Config{};
		}
		std::ostringstream buffer;
		buffer << file.rdbuf();
		return ParseConfigText(buffer.str());
	}
}
