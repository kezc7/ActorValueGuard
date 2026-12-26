// SPDX-License-Identifier: GPL-3.0-or-later
#include "ActorValueGuard/Config.hpp"
#include "ActorValueGuard/Resolver.hpp"
#include "ActorValueGuard/ScriptAuditor.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

namespace
{
	void PrintUsage()
	{
		std::cout
			<< "ActorValueAudit v1.0.0 (GPL-3.0-or-later)\n"
			<< "Read-only offline auditor for broken Papyrus *ActorValue / *AV calls (.psc and .pex).\n"
			<< "Shares the exact ActorValueGuardCore resolver as ActorValueGuard.dll.\n\n"
			<< "Usage:\n"
			<< "  ActorValueAudit.exe [options]\n\n"
			<< "Options:\n"
			<< "  --scan <path>         Recursively scan a file or directory (strictly read-only)\n"
			<< "  --test-name <string>  Test how ActorValueGuard resolves an ActorValue string\n"
			<< "  --config <ini>        Load ActorValueGuard.ini rules and [CustomAliases]\n"
			<< "  --help                Show this help text\n";
	}

	std::string ReadBinaryFile(const std::filesystem::path& path)
	{
		std::ifstream in(path, std::ios::binary);
		if (!in) {
			return {};
		}
		return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
	}

	std::string SafePathUtf8(const std::filesystem::path& p)
	{
		const auto u8 = p.u8string();
		return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
	}

	void ScanSingleFile(
		const std::filesystem::path&              path,
		const ActorValueGuard::ActorValueResolver& resolver,
		std::vector<ActorValueGuard::AuditFinding>& allFindings,
		std::size_t&                              filesScanned)
	{
		const auto ext = ActorValueGuard::ToLowerCopy(path.extension().string());
		if (ext != ".psc" && ext != ".pex") {
			return;
		}
		const auto data = ReadBinaryFile(path);
		if (data.empty()) {
			return;
		}
		++filesScanned;

		const std::string label = SafePathUtf8(path);
		std::vector<ActorValueGuard::AuditFinding> fileFindings;
		if (ext == ".psc") {
			fileFindings = ActorValueGuard::AuditPscText(label, data, resolver);
		} else {
			const auto span = std::span<const std::uint8_t>(
				reinterpret_cast<const std::uint8_t*>(data.data()), data.size());
			fileFindings = ActorValueGuard::AuditPexBytes(label, span, resolver);
		}
		allFindings.insert(allFindings.end(), fileFindings.begin(), fileFindings.end());
	}
}

int main(int argc, char** argv)
{
	std::filesystem::path scanPath;
	std::filesystem::path configPath;
	std::string           testName;
	bool                  hasTestName = false;

	for (int i = 1; i < argc; ++i) {
		const std::string arg = argv[i];
		if (arg == "--help" || arg == "-h") {
			PrintUsage();
			return 0;
		} else if (arg == "--scan" && i + 1 < argc) {
			scanPath = argv[++i];
		} else if (arg == "--config" && i + 1 < argc) {
			configPath = argv[++i];
		} else if (arg == "--test-name" && i + 1 < argc) {
			testName = argv[++i];
			hasTestName = true;
		} else {
			std::cerr << "Unknown option: " << arg << "\n";
			PrintUsage();
			return 2;
		}
	}

	if (scanPath.empty() && !hasTestName) {
		PrintUsage();
		return 0;
	}

	const auto cfg = configPath.empty() ? ActorValueGuard::Config{} : ActorValueGuard::LoadConfigFile(configPath);
	const ActorValueGuard::ActorValueResolver resolver(cfg);

	if (hasTestName) {
		const auto res = resolver.Resolve(testName);
		std::cout << "Input     : \"" << testName << "\"\n"
		          << "Valid     : " << (res.valid ? "YES" : "NO") << "\n"
		          << "Repaired  : " << (res.repaired ? "YES" : "NO") << "\n"
		          << "Rule      : " << ActorValueGuard::MatchKindToString(res.kind) << "\n"
		          << "Canonical : " << (res.canonicalName.empty() ? "(none)" : res.canonicalName) << "\n";
		if (scanPath.empty()) {
			return 0;
		}
		std::cout << "\n";
	}

	if (!std::filesystem::exists(scanPath)) {
		std::cerr << "Path not found: " << SafePathUtf8(scanPath) << "\n";
		return 1;
	}

	std::size_t filesScanned = 0;
	std::vector<ActorValueGuard::AuditFinding> findings;

	std::error_code ec;
	if (std::filesystem::is_regular_file(scanPath, ec)) {
		ScanSingleFile(scanPath, resolver, findings, filesScanned);
	} else {
		for (const auto& entry : std::filesystem::recursive_directory_iterator(
				 scanPath, std::filesystem::directory_options::skip_permission_denied, ec)) {
			if (entry.is_regular_file(ec)) {
				ScanSingleFile(entry.path(), resolver, findings, filesScanned);
			}
		}
	}

	std::size_t repaired = 0;
	std::size_t unresolved = 0;
	std::cout << "=== ActorValueAudit Report ===\n"
	          << "Scanned       : " << SafePathUtf8(scanPath) << "\n"
	          << "Files Checked : " << filesScanned << "\n"
	          << "Findings      : " << findings.size() << "\n\n";

	for (const auto& f : findings) {
		if (f.resolution.repaired) {
			++repaired;
			std::cout << "[REPAIRED]   ";
		} else {
			++unresolved;
			std::cout << "[UNRESOLVED] ";
		}
		std::cout << f.sourcePath << " @" << f.lineOrOffset
		          << " | " << f.methodName << "(\"" << f.rawActorValue << "\")";
		if (f.resolution.repaired) {
			std::cout << " => \"" << f.resolution.canonicalName << "\" ("
			          << ActorValueGuard::MatchKindToString(f.resolution.kind) << ")";
		}
		std::cout << "\n";
	}

	std::cout << "\nSummary: " << repaired << " auto-repairable, " << unresolved << " unresolved.\n";
	return 0;
}
