// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ActorValueGuard/Resolver.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ActorValueGuard
{
	struct AuditFinding
	{
		std::string   sourcePath;
		std::uint32_t lineOrOffset = 0;
		std::string   methodName;
		std::string   rawActorValue;
		ResolveResult resolution;
	};

	[[nodiscard]] std::vector<AuditFinding> AuditPscText(
		std::string_view          sourceName,
		std::string_view          text,
		const ActorValueResolver& resolver);

	[[nodiscard]] std::vector<AuditFinding> AuditPexBytes(
		std::string_view                  sourceName,
		std::span<const std::uint8_t>     bytes,
		const ActorValueResolver&         resolver);
}
