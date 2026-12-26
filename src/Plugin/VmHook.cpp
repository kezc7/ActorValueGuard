// SPDX-License-Identifier: GPL-3.0-or-later
#include "Plugin/VmHook.hpp"

#include "ActorValueGuard/Resolver.hpp"

#include <cstring>

namespace ActorValueGuard::Plugin
{
	namespace
	{
		struct RuntimeState
		{
			Config                            config{};
			std::mutex                        resolverMutex{};
			std::unique_ptr<ActorValueResolver> resolver{};
			DiagnosticTracker                 tracker{};
			std::mutex                        wrappedMutex{};
			std::vector<const void*>          wrappedPtrs{};
			std::atomic<std::uint32_t>        hookedCount{ 0 };
			std::atomic<bool>                 hookInstalled{ false };
		};

		RuntimeState g_state{};

		[[nodiscard]] bool IsAlreadyWrapped(const RE::BSScript::IFunction* a_fn)
		{
			std::scoped_lock lock(g_state.wrappedMutex);
			return std::find(g_state.wrappedPtrs.begin(), g_state.wrappedPtrs.end(), a_fn) != g_state.wrappedPtrs.end();
		}

		void MarkWrapped(const RE::BSScript::IFunction* a_fn)
		{
			std::scoped_lock lock(g_state.wrappedMutex);
			g_state.wrappedPtrs.push_back(a_fn);
		}

		[[nodiscard]] std::string ExtractCallerLabel(const RE::BSScript::StackFrame* a_frame)
		{
			if (!a_frame || !a_frame->previousFrame) {
				return "<unknown>";
			}
			const auto* caller = a_frame->previousFrame;
			std::string scriptName = "<unknown>";
			std::string fnName = "<unknown>";

			if (caller->owningObjectType) {
				const char* raw = caller->owningObjectType->GetName();
				if (raw && raw[0] != '\0') {
					scriptName = raw;
				}
			}
			if (caller->owningFunction) {
				const auto& n = caller->owningFunction->GetName();
				if (!n.empty()) {
					fnName = n.c_str();
				}
			}
			return scriptName + "." + fnName;
		}

		class ActorValueProxyFunction final : public RE::BSScript::NF_util::NativeFunctionBase
		{
		public:
			explicit ActorValueProxyFunction(RE::BSScript::IFunction* a_inner) :
				RE::BSScript::NF_util::NativeFunctionBase(
					a_inner->GetName(),
					a_inner->GetObjectTypeName(),
					a_inner->GetIsStatic(),
					static_cast<std::uint16_t>(a_inner->GetParamCount())),
				inner_(a_inner)
			{
				_stateName = a_inner->GetStateName();
				_retType = a_inner->GetReturnType();
				_isCallableFromTasklet = a_inner->CanBeCalledFromTasklets();
				_userFlags = a_inner->GetUserFlags();
				_docString = a_inner->GetDocString();

				const std::uint32_t paramCount = std::min<std::uint32_t>(
					a_inner->GetParamCount(),
					_descTable.paramCount);
				for (std::uint32_t i = 0; i < paramCount; ++i) {
					RE::BSFixedString         paramName;
					RE::BSScript::TypeInfo    paramType;
					a_inner->GetParam(i, paramName, paramType);
					_descTable.entries[i].first = paramName;
					_descTable.entries[i].second = paramType;
				}
			}

			~ActorValueProxyFunction() override = default;

			void SetCallableFromTasklets(bool a_callable) override
			{
				NativeFunctionBase::SetCallableFromTasklets(a_callable);
				if (inner_) {
					inner_->SetCallableFromTasklets(a_callable);
				}
			}

			bool HasStub() const override
			{
				return static_cast<bool>(inner_);
			}

			bool MarshallAndDispatch(
				RE::BSScript::Variable&,
				RE::BSScript::Internal::VirtualMachine&,
				RE::VMStackID,
				RE::BSScript::Variable&,
				const RE::BSScript::StackFrame&) const override
			{
				// Always dispatched through Call(), which forwards directly to inner_->Call().
				return false;
			}

			CallResult Call(
				const RE::BSTSmartPointer<RE::BSScript::Stack>& a_stack,
				RE::BSScript::ErrorLogger*                      a_logger,
				RE::BSScript::Internal::VirtualMachine*         a_vm,
				bool                                            a_arg4) override
			{
				if (!inner_) {
					return CallResult::kFailedAbort;
				}

				// Fast path: if frame/arg0/AV list are absent or valid, zero allocs & zero locks.
				if (a_stack && a_stack->top) {
					auto* frame = a_stack->top;
					if (frame->size >= 1) {
						const auto page = frame->GetPageForFrame();
						auto&      arg0 = frame->GetStackFrameVariable(0, page);
						if (arg0.IsString()) {
							const std::string_view raw = arg0.GetString();
							auto*                  avList = RE::ActorValueList::GetSingleton();
							if (!raw.empty() && avList != nullptr) {
								if (avList->LookupActorValueByName(raw) == RE::ActorValue::kNone) {
									// Rare repair path: Skyrim's exact lookup failed!
									g_state.tracker.RecordIntercepted();
									ResolveResult res{};
									{
										std::scoped_lock lock(g_state.resolverMutex);
										if (g_state.resolver) {
											res = g_state.resolver->Resolve(raw);
										}
									}

									const std::string caller = ExtractCallerLabel(frame);
									const std::string method = GetName().c_str();

									if (res.repaired &&
									    avList->LookupActorValueByName(res.canonicalName) != RE::ActorValue::kNone) {
										arg0.SetString(res.canonicalName);
										if (g_state.config.logRepairedCalls &&
										    g_state.tracker.RecordRepairedAndShouldLog(caller, method, raw)) {
											logger::info(
												"[REPAIRED] {} -> Actor.{}(\"{}\") => \"{}\" ({})",
												caller,
												method,
												raw,
												res.canonicalName,
												MatchKindToString(res.kind));
										}
									} else if (g_state.config.logUnresolvedCalls &&
									           g_state.tracker.RecordUnresolvedAndShouldLog(caller, method, raw)) {
										logger::warn(
											"[UNRESOLVED] {} -> Actor.{}(\"{}\") (invalid ActorValue)",
											caller,
											method,
											raw);
									}
								}
							}
						}
					}
				}

				return inner_->Call(a_stack, a_logger, a_vm, a_arg4);
			}

		private:
			RE::BSTSmartPointer<RE::BSScript::IFunction> inner_;
		};

		[[nodiscard]] bool ShouldWrapFunction(RE::BSScript::IFunction* a_fn)
		{
			if (!a_fn || !a_fn->GetIsNative() || a_fn->GetIsStatic()) {
				return false;
			}
			const auto& objName = a_fn->GetObjectTypeName();
			if (objName.empty() || _stricmp(objName.c_str(), "Actor") != 0) {
				return false;
			}
			const auto& fnName = a_fn->GetName();
			if (fnName.empty() || !IsTargetActorValueMethod(fnName)) {
				return false;
			}
			if (a_fn->GetParamCount() < 1) {
				return false;
			}
			RE::BSFixedString      paramName;
			RE::BSScript::TypeInfo paramType;
			a_fn->GetParam(0, paramName, paramType);
			if (paramType.GetRawType() != RE::BSScript::TypeInfo::RawType::kString) {
				return false;
			}
			return !IsAlreadyWrapped(a_fn);
		}

		struct BindNativeMethodHook
		{
			static bool thunk(
				RE::BSScript::Internal::VirtualMachine* a_this,
				RE::BSScript::IFunction*                a_fn)
			{
				thread_local bool inHook = false;
				if (inHook || !a_fn) {
					return func(a_this, a_fn);
				}

				inHook = true;
				struct ResetGuard
				{
					bool& flag;
					~ResetGuard() { flag = false; }
				} guard{ inHook };

				if (ShouldWrapFunction(a_fn)) {
					RE::BSTSmartPointer<RE::BSScript::IFunction> proxy{
						new ActorValueProxyFunction(a_fn)
					};
					MarkWrapped(proxy.get());
					const bool bound = func(a_this, proxy.get());
					if (bound) {
						g_state.hookedCount.fetch_add(1, std::memory_order_relaxed);
					}
					return bound;
				}

				return func(a_this, a_fn);
			}

			static inline REL::Relocation<decltype(thunk)> func;
		};
	}

	void InstallVmHook(const Config& config)
	{
		if (g_state.hookInstalled.exchange(true)) {
			return;
		}
		g_state.config = config;
		g_state.tracker.SetMaxEntries(config.maxUniqueLogEntries);
		{
			std::scoped_lock lock(g_state.resolverMutex);
			g_state.resolver = std::make_unique<ActorValueResolver>(config);
		}

		// Slot 0x18 (BindNativeMethod) precedes the VR vtable split at 0x1B, so it matches SE/AE/VR.
		REL::Relocation<std::uintptr_t> vmVtbl{ RE::VTABLE_BSScript__Internal__VirtualMachine[0] };
		BindNativeMethodHook::func = vmVtbl.write_vfunc(0x18, BindNativeMethodHook::thunk);
		logger::info("Installed VirtualMachine::BindNativeMethod vtable hook (slot 0x18, SE/AE/VR safe).");
	}

	void OnDataLoaded()
	{
		std::size_t mergedCount = 0;
		if (auto* avList = RE::ActorValueList::GetSingleton()) {
			std::scoped_lock lock(g_state.resolverMutex);
			if (g_state.resolver) {
				const std::size_t before = g_state.resolver->ValidNameCount();
				for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(RE::ActorValue::kTotal); ++i) {
					auto* info = avList->GetActorValue(static_cast<RE::ActorValue>(i));
					if (info && info->enumName && info->enumName[0] != '\0') {
						g_state.resolver->AddValidName(info->enumName);
					}
				}
				mergedCount = g_state.resolver->ValidNameCount() - before;
			}
		}

		logger::info(
			"Data loaded: wrapped {} Actor.*ActorValue native methods (merged {} extra live ActorValue names).",
			g_state.hookedCount.load(std::memory_order_relaxed),
			mergedCount);
	}
}
