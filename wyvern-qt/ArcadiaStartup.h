// SPDX-FileCopyrightText: 2026 Wyvern contributors
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include <charconv>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>

class QWindow;

namespace ArcadiaStartup
{
	// The clocks for both clips and the soundtrack share the same origin.
	constexpr int FramesPerSecond = 30;
	constexpr int PowerOnSeconds = 4;
	constexpr int ConsoleSeconds = 5;

	struct Sequence
	{
		bool power_on;
		bool console;

		static Sequence select(bool delegated, bool has_power_on, bool has_console)
		{
			// A missing delegated movie disables the sequence for this launch.
			if (delegated && !has_power_on)
				return {false, false};
			return {delegated, has_console};
		}

		std::uint64_t lengthMs() const
		{
			return ((power_on ? PowerOnSeconds : 0) + (console ? ConsoleSeconds : 0)) * 1000;
		}

		static std::uint64_t frameAt(std::uint64_t elapsed)
		{
			return elapsed * FramesPerSecond / 1000;
		}
	};

	struct Controls
	{
		bool armed = false;
		std::uint64_t neutral_since = 0;

		bool poll(std::uint64_t now, bool foreground, bool skip, bool held)
		{
			if (held)
				neutral_since = 0;
			else if (!neutral_since)
				neutral_since = now;

			// A held button from the launcher or another application cannot skip.
			const bool pressed = armed && foreground && skip;
			armed = !skip && foreground;
			return pressed;
		}

		bool released(std::uint64_t now) const
		{
			return neutral_since && now - neutral_since >= 50;
		}
	};

	struct Launch
	{
		std::wstring power_on;
		std::uintptr_t cover = 0;
		bool delegated = false;

		bool parse(std::wstring path, std::string_view handle)
		{
			if (delegated || path.empty() || handle.empty())
				return false;
			const char* end = handle.data() + handle.size();
			const auto parsed = std::from_chars(handle.data(), end, cover);
			if (parsed.ec != std::errc{} || parsed.ptr != end)
				return false;
			power_on = std::move(path);
			delegated = true;
			return true;
		}
	};

#ifdef _WIN32
	// Prepare only for a game. The first game surface consumes the request.
	// Except for IsPlaying(), the frontend calls these on the UI thread.
	void Prepare(Launch launch, const std::string& logs);
	bool Start(QWindow* surface, int volume);
	bool IsPlaying();
	void WhenFinished(std::function<void()> resume);
	void Cancel();
#endif
} // namespace ArcadiaStartup
