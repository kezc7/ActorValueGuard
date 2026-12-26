// SPDX-License-Identifier: GPL-3.0-or-later
#include <catch2/catch_test_macros.hpp>

#include "ActorValueGuard/Resolver.hpp"

TEST_CASE("All 164 canonical Skyrim ActorValues pass through untouched", "[resolver]")
{
	const ActorValueGuard::ActorValueResolver resolver;
	const auto&                               all = ActorValueGuard::CanonicalActorValues();
	REQUIRE(all.size() == 164);

	for (const auto& av : all) {
		const auto res = resolver.Resolve(av);
		REQUIRE(res.valid);
		REQUIRE_FALSE(res.repaired);
		REQUIRE(res.kind == ActorValueGuard::MatchKind::ExactValid);
		REQUIRE(res.canonicalName == av);

		// Case-insensitive exact match should still be untouched
		const auto lower = ActorValueGuard::ToLowerCopy(av);
		const auto resLow = resolver.Resolve(lower);
		REQUIRE(resLow.valid);
		REQUIRE_FALSE(resLow.repaired);
		REQUIRE(resLow.kind == ActorValueGuard::MatchKind::ExactValid);
	}
}

TEST_CASE("All 7 empirically verified real-world Skyrim and mod bugs resolve cleanly", "[resolver]")
{
	const ActorValueGuard::ActorValueResolver resolver;

	// 1. Vanilla Skyrim TG08B Mercer Frey (Skyrim - Misc.bsa)
	{
		const auto r = resolver.Resolve("Variable7");
		REQUIRE(r.valid);
		REQUIRE(r.repaired);
		REQUIRE(r.kind == ActorValueGuard::MatchKind::VariablePadding);
		REQUIRE(r.canonicalName == "Variable07");
	}
	// 2 & 3. VIGILANT (x2) & Gore - A Companion Mod (x4)
	{
		const auto r = resolver.Resolve("Agression");
		REQUIRE(r.valid);
		REQUIRE(r.repaired);
		REQUIRE(r.canonicalName == "Aggression");
	}
	// 4a & 5. Immersive Kaidan AIO & Khajiit Will Follow
	{
		const auto r1 = resolver.Resolve("Waiting For Player");
		REQUIRE(r1.valid);
		REQUIRE(r1.repaired);
		REQUIRE(r1.kind == ActorValueGuard::MatchKind::WhitespaceNormalized);
		REQUIRE(r1.canonicalName == "WaitingForPlayer");

		const auto r2 = resolver.Resolve("Waiting for Player");
		REQUIRE(r2.valid);
		REQUIRE(r2.repaired);
		REQUIRE(r2.canonicalName == "WaitingForPlayer");
	}
	// 4b. Immersive Kaidan AIO (x4)
	{
		const auto r = resolver.Resolve("CombatHealthRegenMultMod");
		REQUIRE(r.valid);
		REQUIRE(r.repaired);
		REQUIRE(r.kind == ActorValueGuard::MatchKind::BuiltinAlias);
		REQUIRE(r.canonicalName == "CombatHealthRegenMult");
	}
	// 6. Follower Dialogue Expansion - Fura Bloodmouth
	{
		const auto r = resolver.Resolve("IsWaiting");
		REQUIRE(r.valid);
		REQUIRE(r.repaired);
		REQUIRE(r.kind == ActorValueGuard::MatchKind::BuiltinAlias);
		REQUIRE(r.canonicalName == "WaitingForPlayer");
	}
	// 7. Legacy of the Dragonborn (dbm_ancienttonguesabilityscript.psc)
	{
		const auto r = resolver.Resolve("EquippedStaffCharge");
		REQUIRE(r.valid);
		REQUIRE(r.repaired);
		REQUIRE(r.kind == ActorValueGuard::MatchKind::BuiltinAlias);
		REQUIRE(r.canonicalName == "RightItemCharge");
	}
}

TEST_CASE("Common aliases and unique single-char typos resolve safely", "[resolver]")
{
	const ActorValueGuard::ActorValueResolver resolver;

	REQUIRE(resolver.Resolve("Speech").canonicalName == "Speechcraft");
	REQUIRE(resolver.Resolve("Archery").canonicalName == "Marksman");
	REQUIRE(resolver.Resolve("ShockResist").canonicalName == "ElectricResist");
	REQUIRE(resolver.Resolve("Magica").canonicalName == "Magicka");

	const auto t1 = resolver.Resolve("Stamnia");
	REQUIRE(t1.repaired);
	REQUIRE(t1.kind == ActorValueGuard::MatchKind::SingleCharTypo);
	REQUIRE(t1.canonicalName == "Stamina");

	const auto t2 = resolver.Resolve("Desrtuction");
	REQUIRE(t2.repaired);
	REQUIRE(t2.kind == ActorValueGuard::MatchKind::SingleCharTypo);
	REQUIRE(t2.canonicalName == "Destruction");

	const auto t3 = resolver.Resolve("Lockpikcing");
	REQUIRE(t3.repaired);
	REQUIRE(t3.kind == ActorValueGuard::MatchKind::SingleCharTypo);
	REQUIRE(t3.canonicalName == "Lockpicking");
}

TEST_CASE("Negative and ambiguous inputs stay unresolved", "[resolver]")
{
	const ActorValueGuard::ActorValueResolver resolver;

	REQUIRE_FALSE(resolver.Resolve("").valid);
	REQUIRE_FALSE(resolver.Resolve("5").valid);
	REQUIRE_FALSE(resolver.Resolve("StatBonus").valid);
	REQUIRE_FALSE(resolver.Resolve("CustomModStat").valid);
	REQUIRE_FALSE(resolver.Resolve("abc").valid);
	// Ambiguous: distance 1 to Variable01..Variable09!
	REQUIRE_FALSE(resolver.Resolve("Variable00").valid);
}

TEST_CASE("Config feature toggles and CustomAliases work as expected", "[resolver]")
{
	ActorValueGuard::Config cfg{};
	cfg.fixWhitespaceAndSeparators = false;
	cfg.fixVariableZeroPadding = false;
	cfg.fixKnownAliases = false;
	cfg.fixSingleCharTypos = false;
	cfg.customAliases["mycustomspeed"] = "SpeedMult";

	const ActorValueGuard::ActorValueResolver resolver(cfg);
	REQUIRE_FALSE(resolver.Resolve("Waiting For Player").valid);
	REQUIRE_FALSE(resolver.Resolve("Variable7").valid);
	REQUIRE_FALSE(resolver.Resolve("IsWaiting").valid);
	REQUIRE_FALSE(resolver.Resolve("Stamnia").valid);

	const auto custom = resolver.Resolve("MyCustomSpeed");
	REQUIRE(custom.valid);
	REQUIRE(custom.repaired);
	REQUIRE(custom.kind == ActorValueGuard::MatchKind::CustomAlias);
	REQUIRE(custom.canonicalName == "SpeedMult");
}
