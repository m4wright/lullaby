#pragma once

#include <optional>

struct SleepTimerState {
	bool active = false;
	int durationSeconds = 300;
	std::optional<int> remainingSeconds;
};
