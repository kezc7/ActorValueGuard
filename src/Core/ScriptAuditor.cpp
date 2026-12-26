// SPDX-License-Identifier: GPL-3.0-or-later
#include "ActorValueGuard/ScriptAuditor.hpp"

#include <algorithm>
#include <regex>
#include <sstream>
#include <unordered_set>

namespace ActorValueGuard
{
	namespace
	{
		[[nodiscard]] std::uint16_t ReadBE16(std::span<const std::uint8_t> b, std::size_t& pos)
		{
			const std::uint16_t v =
				static_cast<std::uint16_t>((static_cast<std::uint16_t>(b[pos]) << 8) | b[pos + 1]);
			pos += 2;
			return v;
		}

		[[nodiscard]] std::uint32_t ReadBE32(std::span<const std::uint8_t> b, std::size_t pos)
		{
			return (static_cast<std::uint32_t>(b[pos]) << 24) |
			       (static_cast<std::uint32_t>(b[pos + 1]) << 16) |
			       (static_cast<std::uint32_t>(b[pos + 2]) << 8) |
			       static_cast<std::uint32_t>(b[pos + 3]);
		}

		[[nodiscard]] bool IsAuditableMethodName(std::string_view fn)
		{
			static const std::unordered_set<std::string> kNames = {
				"getactorvalue",
				"setactorvalue",
				"modactorvalue",
				"forceactorvalue",
				"damageactorvalue",
				"restoreactorvalue",
				"getbaseactorvalue",
				"getactorvaluemax",
				"getactorvaluepercentage",
				"getav",
				"setav",
				"modav",
				"forceav",
				"damageav",
				"restoreav",
				"getbaseav",
				"getavmax",
				"getavpercentage"
			};
			return kNames.contains(ToLowerCopy(fn));
		}
	}

	std::vector<AuditFinding> AuditPscText(
		std::string_view          sourceName,
		std::string_view          text,
		const ActorValueResolver& resolver)
	{
		static const std::regex kAvCallRegex(
			R"(\b((?:Get|Set|Mod|Force|Damage|Restore)(?:Base)?(?:ActorValue|AV)(?:Percentage|Max)?)\s*\(\s*\"([^\"]+)\")",
			std::regex::icase | std::regex::optimize);

		std::vector<AuditFinding> findings;
		std::istringstream        stream{ std::string{ text } };
		std::string               line;
		std::uint32_t             lineNo = 0;

		while (std::getline(stream, line)) {
			++lineNo;
			const auto commentPos = line.find(';');
			const auto code = (commentPos == std::string::npos) ? line : line.substr(0, commentPos);

			auto begin = std::sregex_iterator(code.begin(), code.end(), kAvCallRegex);
			auto end = std::sregex_iterator();
			for (auto it = begin; it != end; ++it) {
				const std::string method = (*it)[1].str();
				const std::string rawAv = (*it)[2].str();
				const auto        res = resolver.Resolve(rawAv);
				if (res.kind != MatchKind::ExactValid) {
					findings.push_back(AuditFinding{
						.sourcePath = std::string(sourceName),
						.lineOrOffset = lineNo,
						.methodName = method,
						.rawActorValue = rawAv,
						.resolution = res
					});
				}
			}
		}

		return findings;
	}

	std::vector<AuditFinding> AuditPexBytes(
		std::string_view              sourceName,
		std::span<const std::uint8_t> bytes,
		const ActorValueResolver&     resolver)
	{
		std::vector<AuditFinding> findings;
		if (bytes.size() < 24) {
			return findings;
		}
		// PEX big-endian magic: 0xFA57C0DE
		if (bytes[0] != 0xFA || bytes[1] != 0x57 || bytes[2] != 0xC0 || bytes[3] != 0xDE) {
			return findings;
		}

		std::size_t pos = 16;  // skip magic(4) + major(1) + minor(1) + gameId(2) + compileTime(8)
		for (int i = 0; i < 3; ++i) {
			if (pos + 2 > bytes.size()) {
				return findings;
			}
			const auto len = ReadBE16(bytes, pos);
			if (pos + len > bytes.size()) {
				return findings;
			}
			pos += len;
		}

		if (pos + 2 > bytes.size()) {
			return findings;
		}
		const auto strCount = ReadBE16(bytes, pos);
		std::vector<std::string> strings;
		strings.reserve(strCount);
		std::unordered_set<std::uint16_t> methodIndices;

		for (std::uint16_t i = 0; i < strCount; ++i) {
			if (pos + 2 > bytes.size()) {
				return findings;
			}
			const auto len = ReadBE16(bytes, pos);
			if (pos + len > bytes.size()) {
				return findings;
			}
			std::string s(reinterpret_cast<const char*>(bytes.data() + pos), len);
			pos += len;
			if (IsAuditableMethodName(s)) {
				methodIndices.insert(i);
			}
			strings.push_back(std::move(s));
		}

		if (methodIndices.empty()) {
			return findings;
		}

		// Scan bytecode for CALLMETHOD (0x17) instructions with literal string arg0.
		const std::size_t n = bytes.size();
		for (std::size_t i = pos; i + 14 < n; ++i) {
			if (bytes[i] != 0x17 || bytes[i + 1] != 0x01) {
				continue;
			}
			const std::uint16_t midx = static_cast<std::uint16_t>((static_cast<std::uint16_t>(bytes[i + 2]) << 8) | bytes[i + 3]);
			if (!methodIndices.contains(midx)) {
				continue;
			}

			std::size_t off = i + 4;
			// self (0=null, 1=ident)
			if (off >= n || (bytes[off] != 0 && bytes[off] != 1)) {
				continue;
			}
			off += 1 + (bytes[off] == 1 ? 2 : 0);
			// return var (0=null, 1=ident)
			if (off >= n || (bytes[off] != 0 && bytes[off] != 1)) {
				continue;
			}
			off += 1 + (bytes[off] == 1 ? 2 : 0);
			// varargs count (type 3 = uint32)
			if (off + 5 >= n || bytes[off] != 3) {
				continue;
			}
			const std::uint32_t nargs = ReadBE32(bytes, off + 1);
			off += 5;
			if (nargs < 1 || nargs > 3 || off + 3 > n || bytes[off] != 2) {
				continue;
			}
			const std::uint16_t sidx = static_cast<std::uint16_t>((static_cast<std::uint16_t>(bytes[off + 1]) << 8) | bytes[off + 2]);
			if (sidx >= strings.size()) {
				continue;
			}

			const std::string& rawAv = strings[sidx];
			const auto         res = resolver.Resolve(rawAv);
			if (res.kind != MatchKind::ExactValid) {
				findings.push_back(AuditFinding{
					.sourcePath = std::string(sourceName),
					.lineOrOffset = static_cast<std::uint32_t>(i),
					.methodName = strings[midx],
					.rawActorValue = rawAv,
					.resolution = res
				});
			}
		}

		return findings;
	}
}
