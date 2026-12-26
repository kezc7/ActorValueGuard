// SPDX-License-Identifier: GPL-3.0-or-later
#include <catch2/catch_test_macros.hpp>

#include "ActorValueGuard/Config.hpp"
#include "ActorValueGuard/Resolver.hpp"
#include "ActorValueGuard/ScriptAuditor.hpp"

#include <cstdint>
#include <vector>

namespace
{
	void PushBE16(std::vector<std::uint8_t>& out, std::uint16_t v)
	{
		out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
		out.push_back(static_cast<std::uint8_t>(v & 0xFF));
	}

	void PushBE32(std::vector<std::uint8_t>& out, std::uint32_t v)
	{
		out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFF));
		out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFF));
		out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
		out.push_back(static_cast<std::uint8_t>(v & 0xFF));
	}

	void PushPexString(std::vector<std::uint8_t>& out, const std::string& s)
	{
		PushBE16(out, static_cast<std::uint16_t>(s.size()));
		out.insert(out.end(), s.begin(), s.end());
	}
}

TEST_CASE("ParseConfigText parses General, Repair, and CustomAliases sections", "[config]")
{
	const char* ini = R"(
; ActorValueGuard test config
[General]
bEnabled = true
uLogLevel = 7
bLogRepairedCalls = false
bLogUnresolvedCalls = yes
uMaxUniqueLogEntries = 5

[Repair]
bFixWhitespaceAndSeparators = false
bFixVariableZeroPadding = 1
bFixKnownAliases = on
bFixSingleCharTypos = off

[CustomAliases]
MyHealthStat = Health
"Weird Speed" = SpeedMult ; comment
)";

	const auto cfg = ActorValueGuard::ParseConfigText(ini);
	REQUIRE(cfg.enabled);
	REQUIRE(cfg.logLevel == 4u);
	REQUIRE_FALSE(cfg.logRepairedCalls);
	REQUIRE(cfg.logUnresolvedCalls);
	REQUIRE(cfg.maxUniqueLogEntries == 16u);
	REQUIRE_FALSE(cfg.fixWhitespaceAndSeparators);
	REQUIRE(cfg.fixVariableZeroPadding);
	REQUIRE(cfg.fixKnownAliases);
	REQUIRE_FALSE(cfg.fixSingleCharTypos);
	REQUIRE(cfg.customAliases.at("myhealthstat") == "Health");
	REQUIRE(cfg.customAliases.at("weird speed") == "SpeedMult");
}

TEST_CASE("DiagnosticTracker deduplicates and enforces max unique entry cap", "[tracker]")
{
	ActorValueGuard::DiagnosticTracker tracker(2);
	REQUIRE(tracker.RecordRepairedAndShouldLog("ScriptA", "SetActorValue", "Agression"));
	REQUIRE_FALSE(tracker.RecordRepairedAndShouldLog("ScriptA", "SetActorValue", "Agression"));
	REQUIRE(tracker.RecordUnresolvedAndShouldLog("ScriptB", "GetActorValue", "FooBar"));
	REQUIRE_FALSE(tracker.RecordRepairedAndShouldLog("ScriptC", "ModActorValue", "Variable7"));

	REQUIRE(tracker.TotalRepaired() == 3);
	REQUIRE(tracker.TotalUnresolved() == 1);
	REQUIRE(tracker.UniqueLoggedCount() == 2);
}

TEST_CASE("AuditPscText catches broken ActorValue calls and ignores comments/valid calls", "[auditor]")
{
	const char* src = R"(
; Player.ForceAV("Agression", 2)  -- commented out
akSpeaker.ForceActorValue("Agression", 3)
PlayerRef.GetActorValue("Health")
KaidanRef.ForceActorValue("CombatHealthRegenMultMod", 0)
PlayerRef.ModAv("EquippedStaffCharge", 50)
)";

	const ActorValueGuard::ActorValueResolver resolver;
	const auto                                findings = ActorValueGuard::AuditPscText("test.psc", src, resolver);
	REQUIRE(findings.size() == 3);
	REQUIRE(findings[0].rawActorValue == "Agression");
	REQUIRE(findings[0].resolution.canonicalName == "Aggression");
	REQUIRE(findings[1].rawActorValue == "CombatHealthRegenMultMod");
	REQUIRE(findings[1].resolution.canonicalName == "CombatHealthRegenMult");
	REQUIRE(findings[2].rawActorValue == "EquippedStaffCharge");
	REQUIRE(findings[2].resolution.canonicalName == "RightItemCharge");
}

TEST_CASE("AuditPexBytes detects CALLMETHOD with broken literal ActorValue string", "[auditor]")
{
	std::vector<std::uint8_t> pex = { 0xFA, 0x57, 0xC0, 0xDE, 3, 2, 0, 1 };
	// compile time (8 bytes)
	for (int i = 0; i < 8; ++i) {
		pex.push_back(0);
	}
	PushPexString(pex, "test.psc");
	PushPexString(pex, "user");
	PushPexString(pex, "machine");

	// string table: 0="setAV", 1="Variable7"
	PushBE16(pex, 2);
	PushPexString(pex, "setAV");
	PushPexString(pex, "Variable7");

	// synthetic CALLMETHOD 0x17: method(type=1, idx=0), self(type=1, idx=0), ret(type=0), nargs(type=3, 2), arg0(type=2, idx=1)
	pex.push_back(0x17);
	pex.push_back(0x01);
	PushBE16(pex, 0);
	pex.push_back(0x01);
	PushBE16(pex, 0);
	pex.push_back(0x00);
	pex.push_back(0x03);
	PushBE32(pex, 2);
	pex.push_back(0x02);
	PushBE16(pex, 1);
	// trailing padding so bounds check passes comfortably
	for (int i = 0; i < 8; ++i) {
		pex.push_back(0);
	}

	const ActorValueGuard::ActorValueResolver resolver;
	const auto                                findings = ActorValueGuard::AuditPexBytes("test.pex", pex, resolver);
	REQUIRE(findings.size() == 1);
	REQUIRE(findings[0].methodName == "setAV");
	REQUIRE(findings[0].rawActorValue == "Variable7");
	REQUIRE(findings[0].resolution.canonicalName == "Variable07");
}
