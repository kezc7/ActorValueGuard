// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ActorValueGuard/Config.hpp"

namespace ActorValueGuard::Plugin
{
	void InstallVmHook(const Config& config);
	void OnDataLoaded();
}
