// SPDX-FileCopyrightText: 2026 Wyvern contributors
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include <string>
#include <string_view>

/// What Wyvern does when Arcadia starts it, and the conventions every Arcadia emulator shares:
/// -config_path, -logs_path, <name>.log with <name>.prev.log, last-session.json and --list-settings.
namespace Arcadia
{
	/// The folder given with -config_path. Wyvern keeps its settings and saves directly in it.
	void SetDataPath(std::string path);
	const std::string& GetDataPath();

	/// The folder given with -logs_path. Wyvern writes wyvern.log and last-session.json there.
	void SetLogsPath(std::string path);
	const std::string& GetLogsPath();

	/// True when Arcadia gave its data folder and named a game, so the game menu shows
	/// "ARCADIA / WYVERN" and "Return to library".
	void SetStartedByArcadia(bool started);
	bool IsStartedByArcadia();

	/// The log file's name, and moves the previous log to wyvern.prev.log (once per run).
	std::string PrepareLogFile(const std::string& logs_folder);

	/// Records the session in last-session.json: "running" when a game starts, then
	/// "exited" or "failed" with a short reason.
	void BeginSession(std::string_view game);
	void EndSession(std::string_view state, std::string_view detail = {});

	/// Prints the settings catalogue (resources/settings-catalogue.json) to standard output.
	bool PrintSettingsCatalogue(const std::string& resources_folder);
} // namespace Arcadia
