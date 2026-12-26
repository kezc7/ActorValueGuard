// SPDX-License-Identifier: GPL-3.0-or-later
#include "ActorValueGuard/Resolver.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <unordered_map>

namespace ActorValueGuard
{
	namespace
	{
		[[nodiscard]] const std::unordered_map<std::string, std::string>& BuiltinAliasMap()
		{
			static const std::unordered_map<std::string, std::string> kAliases = {
				// Empirically verified bugs in VIGILANT & Gore - A Companion Mod
				{ "agression", "Aggression" },
				{ "aggresion", "Aggression" },
				{ "agresion", "Aggression" },

				// Empirically verified bug in Immersive Kaidan AIO (Kaidan 2)
				{ "combathealthregenmultmod", "CombatHealthRegenMult" },
				{ "combathealthregen", "CombatHealthRegenMult" },

				// Empirically verified bug in FDE Fura Bloodmouth
				{ "iswaiting", "WaitingForPlayer" },

				// Empirically verified bug in Legacy of the Dragonborn (non-SKSE fallback)
				{ "equippedstaffcharge", "RightItemCharge" },

				// Common Creation Kit display-name & modder-mistake aliases
				{ "speech", "Speechcraft" },
				{ "speechmod", "SpeechcraftMod" },
				{ "speechpowermod", "SpeechcraftPowerMod" },
				{ "archery", "Marksman" },
				{ "archerymod", "MarksmanMod" },
				{ "archerypowermod", "MarksmanPowerMod" },
				{ "shockresist", "ElectricResist" },
				{ "shockresistance", "ElectricResist" },
				{ "electricresistance", "ElectricResist" },
				{ "lightningresist", "ElectricResist" },
				{ "fireresistance", "FireResist" },
				{ "frostresistance", "FrostResist" },
				{ "magicresistance", "MagicResist" },
				{ "poisonresistance", "PoisonResist" },
				{ "diseaseresistance", "DiseaseResist" },
				{ "damageresistance", "DamageResist" },
				{ "armorrating", "DamageResist" },
				{ "onehand", "OneHanded" },
				{ "twohand", "TwoHanded" },
				{ "heavyarmour", "HeavyArmor" },
				{ "lightarmour", "LightArmor" },
				{ "magica", "Magicka" },
				{ "mana", "Magicka" },
				{ "healthregen", "HealRate" },
				{ "magickaregen", "MagickaRate" },
				{ "staminaregen", "StaminaRate" },
				{ "healthregenmult", "HealRateMult" },
				{ "magickaregenmult", "MagickaRateMult" },
				{ "staminaregenmult", "StaminaRateMult" },
				{ "weaponspeed", "WeaponSpeedMult" },
				{ "leftweaponspeed", "LeftWeaponSpeedMult" },
				{ "shoutrecovery", "ShoutRecoveryMult" }
			};
			return kAliases;
		}

		[[nodiscard]] bool IsAllDigits(std::string_view sv) noexcept
		{
			return !sv.empty() && std::all_of(sv.begin(), sv.end(), [](unsigned char c) {
				return std::isdigit(c) != 0;
			});
		}

		[[nodiscard]] bool IsAsciiAlnum(std::string_view sv) noexcept
		{
			return !sv.empty() && std::all_of(sv.begin(), sv.end(), [](unsigned char c) {
				return std::isalnum(c) != 0;
			});
		}

		// True iff optimal string alignment (Damerau-Levenshtein) distance between a and b is exactly 1.
		[[nodiscard]] bool IsDamerauLevenshteinOne(std::string_view a, std::string_view b) noexcept
		{
			const std::size_t na = a.size();
			const std::size_t nb = b.size();
			if (a == b) {
				return false;
			}
			if (na > nb + 1 || nb > na + 1) {
				return false;
			}

			if (na == nb) {
				std::size_t firstDiff = std::string_view::npos;
				std::size_t diffCount = 0;
				for (std::size_t i = 0; i < na; ++i) {
					if (a[i] != b[i]) {
						if (diffCount == 0) {
							firstDiff = i;
						} else if (diffCount == 1) {
							// Adjacent transposition check
							if (i == firstDiff + 1 && a[firstDiff] == b[i] && a[i] == b[firstDiff]) {
								// valid swap so far
							} else {
								return false;
							}
						} else {
							return false;
						}
						++diffCount;
					}
				}
				return diffCount == 1 || diffCount == 2;
			}

			// Single insertion or deletion
			const std::string_view shorter = (na < nb) ? a : b;
			const std::string_view longer = (na < nb) ? b : a;
			std::size_t            i = 0;
			std::size_t            j = 0;
			bool                   skipped = false;
			while (i < shorter.size() && j < longer.size()) {
				if (shorter[i] == longer[j]) {
					++i;
					++j;
				} else if (!skipped) {
					skipped = true;
					++j;
				} else {
					return false;
				}
			}
			return true;
		}
	}

	const char* MatchKindToString(MatchKind kind) noexcept
	{
		switch (kind) {
		case MatchKind::ExactValid:
			return "exact";
		case MatchKind::CustomAlias:
			return "custom-alias";
		case MatchKind::WhitespaceNormalized:
			return "whitespace-normalized";
		case MatchKind::VariablePadding:
			return "variable-zero-pad";
		case MatchKind::BuiltinAlias:
			return "known-alias";
		case MatchKind::SingleCharTypo:
			return "typo-distance-1";
		case MatchKind::Unresolved:
			return "unresolved";
		}
		return "unresolved";
	}

	const std::vector<std::string>& CanonicalActorValues()
	{
		static const std::vector<std::string> kCanonical = {
			"Aggression",
			"Confidence",
			"Energy",
			"Morality",
			"Mood",
			"Assistance",
			"OneHanded",
			"TwoHanded",
			"Marksman",
			"Block",
			"Smithing",
			"HeavyArmor",
			"LightArmor",
			"Pickpocket",
			"Lockpicking",
			"Sneak",
			"Alchemy",
			"Speechcraft",
			"Alteration",
			"Conjuration",
			"Destruction",
			"Illusion",
			"Restoration",
			"Enchanting",
			"Health",
			"Magicka",
			"Stamina",
			"HealRate",
			"MagickaRate",
			"StaminaRate",
			"SpeedMult",
			"InventoryWeight",
			"CarryWeight",
			"CritChance",
			"MeleeDamage",
			"UnarmedDamage",
			"Mass",
			"VoicePoints",
			"VoiceRate",
			"DamageResist",
			"PoisonResist",
			"FireResist",
			"ElectricResist",
			"FrostResist",
			"MagicResist",
			"DiseaseResist",
			"PerceptionCondition",
			"EnduranceCondition",
			"LeftAttackCondition",
			"RightAttackCondition",
			"LeftMobilityCondition",
			"RightMobilityCondition",
			"BrainCondition",
			"Paralysis",
			"Invisibility",
			"NightEye",
			"DetectLifeRange",
			"WaterBreathing",
			"WaterWalking",
			"IgnoreCrippledLimbs",
			"Fame",
			"Infamy",
			"JumpingBonus",
			"WardPower",
			"RightItemCharge",
			"ArmorPerks",
			"ShieldPerks",
			"WardDeflection",
			"Variable01",
			"Variable02",
			"Variable03",
			"Variable04",
			"Variable05",
			"Variable06",
			"Variable07",
			"Variable08",
			"Variable09",
			"Variable10",
			"BowSpeedBonus",
			"FavorActive",
			"FavorsPerDay",
			"FavorsPerDayTimer",
			"LeftItemCharge",
			"AbsorbChance",
			"Blindness",
			"WeaponSpeedMult",
			"ShoutRecoveryMult",
			"BowStaggerBonus",
			"Telekinesis",
			"FavorPointsBonus",
			"LastBribedIntimidated",
			"LastFlattered",
			"MovementNoiseMult",
			"BypassVendorStolenCheck",
			"BypassVendorKeywordCheck",
			"WaitingForPlayer",
			"OneHandedMod",
			"TwoHandedMod",
			"MarksmanMod",
			"BlockMod",
			"SmithingMod",
			"HeavyArmorMod",
			"LightArmorMod",
			"PickpocketMod",
			"LockpickingMod",
			"SneakMod",
			"AlchemyMod",
			"SpeechcraftMod",
			"AlterationMod",
			"ConjurationMod",
			"DestructionMod",
			"IllusionMod",
			"RestorationMod",
			"EnchantingMod",
			"OneHandedSkillAdvance",
			"TwoHandedSkillAdvance",
			"MarksmanSkillAdvance",
			"BlockSkillAdvance",
			"SmithingSkillAdvance",
			"HeavyArmorSkillAdvance",
			"LightArmorSkillAdvance",
			"PickpocketSkillAdvance",
			"LockpickingSkillAdvance",
			"SneakSkillAdvance",
			"AlchemySkillAdvance",
			"SpeechcraftSkillAdvance",
			"AlterationSkillAdvance",
			"ConjurationSkillAdvance",
			"DestructionSkillAdvance",
			"IllusionSkillAdvance",
			"RestorationSkillAdvance",
			"EnchantingSkillAdvance",
			"LeftWeaponSpeedMult",
			"DragonSouls",
			"CombatHealthRegenMult",
			"OneHandedPowerMod",
			"TwoHandedPowerMod",
			"MarksmanPowerMod",
			"BlockPowerMod",
			"SmithingPowerMod",
			"HeavyArmorPowerMod",
			"LightArmorPowerMod",
			"PickpocketPowerMod",
			"LockpickingPowerMod",
			"SneakPowerMod",
			"AlchemyPowerMod",
			"SpeechcraftPowerMod",
			"AlterationPowerMod",
			"ConjurationPowerMod",
			"DestructionPowerMod",
			"IllusionPowerMod",
			"RestorationPowerMod",
			"EnchantingPowerMod",
			"DragonRend",
			"AttackDamageMult",
			"HealRateMult",
			"MagickaRateMult",
			"StaminaRateMult",
			"WerewolfPerks",
			"VampirePerks",
			"GrabActorOffset",
			"Grabbed",
			"DEPRECATED05",
			"ReflectDamage"
		};
		return kCanonical;
	}

	bool IsTargetActorValueMethod(std::string_view fnName)
	{
		static constexpr std::array<std::string_view, 9> kMethods = {
			"getactorvalue",
			"setactorvalue",
			"forceactorvalue",
			"modactorvalue",
			"damageactorvalue",
			"restoreactorvalue",
			"getbaseactorvalue",
			"getactorvaluepercentage",
			"getactorvaluemax"
		};
		const auto low = ToLowerCopy(fnName);
		return std::find(kMethods.begin(), kMethods.end(), low) != kMethods.end();
	}

	ActorValueResolver::ActorValueResolver(
		const Config&                   cfg,
		const std::vector<std::string>& validNames) :
		config_(cfg)
	{
		for (const auto& name : validNames) {
			AddValidName(name);
		}
		for (const auto& [aliasKey, target] : config_.customAliases) {
			const auto lowKey = ToLowerCopy(TrimCopy(aliasKey));
			const auto strippedKey = StripSeparatorsLower(aliasKey);
			if (!lowKey.empty()) {
				customLowerToCanonical_[lowKey] = target;
			}
			if (!strippedKey.empty()) {
				customStrippedToCanonical_[strippedKey] = target;
			}
		}
	}

	void ActorValueResolver::AddValidName(std::string_view name)
	{
		const auto trimmed = TrimCopy(name);
		if (trimmed.empty()) {
			return;
		}
		const auto low = ToLowerCopy(trimmed);
		if (exactLowerToCanonical_.contains(low)) {
			return;
		}
		canonicalList_.push_back(trimmed);
		exactLowerToCanonical_[low] = trimmed;
		strippedToCanonical_[StripSeparatorsLower(trimmed)] = trimmed;
	}

	std::string ActorValueResolver::LookupCanonical(std::string_view name) const
	{
		const auto low = ToLowerCopy(TrimCopy(name));
		const auto it = exactLowerToCanonical_.find(low);
		return (it != exactLowerToCanonical_.end()) ? it->second : std::string{};
	}

	ResolveResult ActorValueResolver::Resolve(std::string_view input) const
	{
		ResolveResult out{};
		if (input.empty()) {
			return out;
		}

		const std::string lowRaw = ToLowerCopy(input);

		// 1. Exact case-insensitive match against canonical ActorValues
		if (const auto it = exactLowerToCanonical_.find(lowRaw); it != exactLowerToCanonical_.end()) {
			out.valid = true;
			out.repaired = false;
			out.kind = MatchKind::ExactValid;
			out.canonicalName = it->second;
			return out;
		}

		const std::string stripped = StripSeparatorsLower(input);
		if (stripped.empty()) {
			return out;
		}

		// 2. User-configured [CustomAliases]
		if (const auto it = customLowerToCanonical_.find(lowRaw); it != customLowerToCanonical_.end()) {
			if (const auto canon = LookupCanonical(it->second); !canon.empty()) {
				return ResolveResult{ true, true, MatchKind::CustomAlias, canon };
			}
		}
		if (const auto it = customStrippedToCanonical_.find(stripped); it != customStrippedToCanonical_.end()) {
			if (const auto canon = LookupCanonical(it->second); !canon.empty()) {
				return ResolveResult{ true, true, MatchKind::CustomAlias, canon };
			}
		}

		// 3. Whitespace / underscore / hyphen normalization ("Waiting For Player" -> "WaitingForPlayer")
		if (config_.fixWhitespaceAndSeparators) {
			if (const auto it = strippedToCanonical_.find(stripped); it != strippedToCanonical_.end()) {
				return ResolveResult{ true, true, MatchKind::WhitespaceNormalized, it->second };
			}
		}

		// 4. Variable zero-padding ("Variable7" -> "Variable07", fixing vanilla Skyrim TG08B)
		if (config_.fixVariableZeroPadding &&
		    stripped.size() == 9 &&
		    stripped.starts_with("variable") &&
		    stripped[8] >= '1' && stripped[8] <= '9') {
			const std::string padded = std::string("Variable0") + stripped[8];
			if (const auto canon = LookupCanonical(padded); !canon.empty()) {
				return ResolveResult{ true, true, MatchKind::VariablePadding, canon };
			}
		}

		// 5. Curated verified builtin aliases
		if (config_.fixKnownAliases) {
			const auto& aliases = BuiltinAliasMap();
			if (const auto it = aliases.find(lowRaw); it != aliases.end()) {
				if (const auto canon = LookupCanonical(it->second); !canon.empty()) {
					return ResolveResult{ true, true, MatchKind::BuiltinAlias, canon };
				}
			}
			if (const auto it = aliases.find(stripped); it != aliases.end()) {
				if (const auto canon = LookupCanonical(it->second); !canon.empty()) {
					return ResolveResult{ true, true, MatchKind::BuiltinAlias, canon };
				}
			}
		}

		// 6. Conservative single-character Damerau-Levenshtein match (unique only, length >= 6)
		if (config_.fixSingleCharTypos &&
		    stripped.size() >= 6 &&
		    !IsAllDigits(stripped) &&
		    IsAsciiAlnum(stripped)) {
			std::string matchedCanon;
			std::size_t matchCount = 0;
			for (const auto& [candStripped, candCanon] : strippedToCanonical_) {
				if (IsDamerauLevenshteinOne(stripped, candStripped)) {
					matchedCanon = candCanon;
					++matchCount;
					if (matchCount > 1) {
						break;
					}
				}
			}
			if (matchCount == 1) {
				return ResolveResult{ true, true, MatchKind::SingleCharTypo, matchedCanon };
			}
		}

		return out;
	}

	DiagnosticTracker::DiagnosticTracker(std::size_t maxUniqueEntries) :
		maxUniqueEntries_(std::max<std::size_t>(1, maxUniqueEntries))
	{}

	void DiagnosticTracker::SetMaxEntries(std::size_t maxUniqueEntries)
	{
		std::scoped_lock lock(mutex_);
		maxUniqueEntries_ = std::max<std::size_t>(1, maxUniqueEntries);
		if (seenKeys_.size() > maxUniqueEntries_) {
			seenKeys_.clear();
		}
	}

	bool DiagnosticTracker::TryInsertKey(
		std::string_view tag,
		std::string_view caller,
		std::string_view method,
		std::string_view rawInput)
	{
		std::string key;
		key.reserve(tag.size() + caller.size() + method.size() + rawInput.size() + 3);
		key.append(tag);
		key.push_back('|');
		key.append(caller);
		key.push_back('|');
		key.append(method);
		key.push_back('|');
		key.append(rawInput);

		std::scoped_lock lock(mutex_);
		if (seenKeys_.contains(key)) {
			return false;
		}
		if (seenKeys_.size() >= maxUniqueEntries_) {
			return false;
		}
		seenKeys_.insert(std::move(key));
		return true;
	}

	bool DiagnosticTracker::RecordRepairedAndShouldLog(
		std::string_view caller,
		std::string_view method,
		std::string_view rawInput)
	{
		totalRepaired_.fetch_add(1, std::memory_order_relaxed);
		return TryInsertKey("R", caller, method, rawInput);
	}

	bool DiagnosticTracker::RecordUnresolvedAndShouldLog(
		std::string_view caller,
		std::string_view method,
		std::string_view rawInput)
	{
		totalUnresolved_.fetch_add(1, std::memory_order_relaxed);
		return TryInsertKey("U", caller, method, rawInput);
	}

	std::size_t DiagnosticTracker::UniqueLoggedCount() const
	{
		std::scoped_lock lock(mutex_);
		return seenKeys_.size();
	}
}
