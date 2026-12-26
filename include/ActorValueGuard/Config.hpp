// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>

namespace ActorValueGuard
{
	struct Config
	{
		// [General]
		bool          enabled = true;
		std::uint32_t logLevel = 2;  // 0=trace, 1=debug, 2=info, 3=warn, 4=err
		bool          logRepairedCalls = true;
		bool          logUnresolvedCalls = true;
		std::uint32_t maxUniqueLogEntries = 512;

		// [Repair]
		bool fixWhitespaceAndSeparators = true;
		bool fixVariableZeroPadding = true;
		bool fixKnownAliases = true;
		bool fixSingleCharTypos = true;

		// [CustomAliases] (lowercase input -> target ActorValue name)
		std::unordered_map<std::string, std::string> customAliases;
	};

	[[nodiscard]] Config      ParseConfigText(std::string_view iniText);
	[[nodiscard]] Config      LoadConfigFile(const std::filesystem::path& path);
	[[nodiscard]] std::string TrimCopy(std::string_view sv);
	[[nodiscard]] std::string ToLowerCopy(std::string_view sv);
	[[nodiscard]] std::string StripSeparatorsLower(std::string_view sv);
}
