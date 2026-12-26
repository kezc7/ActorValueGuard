// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ActorValueGuard/Config.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ActorValueGuard
{
	enum class MatchKind
	{
		ExactValid,
		CustomAlias,
		WhitespaceNormalized,
		VariablePadding,
		BuiltinAlias,
		SingleCharTypo,
		Unresolved
	};

	struct ResolveResult
	{
		bool        valid = false;
		bool        repaired = false;
		MatchKind   kind = MatchKind::Unresolved;
		std::string canonicalName;
	};

	[[nodiscard]] const char*                     MatchKindToString(MatchKind kind) noexcept;
	[[nodiscard]] const std::vector<std::string>& CanonicalActorValues();
	[[nodiscard]] bool                            IsTargetActorValueMethod(std::string_view fnName);

	class ActorValueResolver
	{
	public:
		explicit ActorValueResolver(
			const Config&                   cfg = Config{},
			const std::vector<std::string>& validNames = CanonicalActorValues());

		void AddValidName(std::string_view name);

		[[nodiscard]] ResolveResult Resolve(std::string_view input) const;
		[[nodiscard]] std::size_t   ValidNameCount() const noexcept { return canonicalList_.size(); }

	private:
		[[nodiscard]] std::string LookupCanonical(std::string_view lowerOrRaw) const;

		Config                                       config_;
		std::vector<std::string>                     canonicalList_;
		std::unordered_map<std::string, std::string> exactLowerToCanonical_;
		std::unordered_map<std::string, std::string> strippedToCanonical_;
		std::unordered_map<std::string, std::string> customLowerToCanonical_;
		std::unordered_map<std::string, std::string> customStrippedToCanonical_;
	};

	class DiagnosticTracker
	{
	public:
		explicit DiagnosticTracker(std::size_t maxUniqueEntries = 512);

		void SetMaxEntries(std::size_t maxUniqueEntries);
		void RecordIntercepted() noexcept { totalIntercepted_.fetch_add(1, std::memory_order_relaxed); }

		bool RecordRepairedAndShouldLog(
			std::string_view caller,
			std::string_view method,
			std::string_view rawInput);

		bool RecordUnresolvedAndShouldLog(
			std::string_view caller,
			std::string_view method,
			std::string_view rawInput);

		[[nodiscard]] std::uint64_t TotalIntercepted() const noexcept { return totalIntercepted_.load(std::memory_order_relaxed); }
		[[nodiscard]] std::uint64_t TotalRepaired() const noexcept { return totalRepaired_.load(std::memory_order_relaxed); }
		[[nodiscard]] std::uint64_t TotalUnresolved() const noexcept { return totalUnresolved_.load(std::memory_order_relaxed); }
		[[nodiscard]] std::size_t   UniqueLoggedCount() const;

	private:
		bool TryInsertKey(std::string_view tag, std::string_view caller, std::string_view method, std::string_view rawInput);

		mutable std::mutex              mutex_;
		std::size_t                     maxUniqueEntries_;
		std::unordered_set<std::string> seenKeys_;
		std::atomic<std::uint64_t>      totalIntercepted_{ 0 };
		std::atomic<std::uint64_t>      totalRepaired_{ 0 };
		std::atomic<std::uint64_t>      totalUnresolved_{ 0 };
	};
}
