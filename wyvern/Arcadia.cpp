// SPDX-FileCopyrightText: 2026 Wyvern contributors
// SPDX-License-Identifier: GPL-3.0+

#include "Arcadia.h"
#include "BuildVersion.h"
#include "Config.h"

#include "common/Console.h"
#include "common/FileSystem.h"
#include "common/Path.h"

#include "fmt/format.h"

#include <cstdio>
#include <ctime>
#include <mutex>
#include <optional>

#ifdef _WIN32
#include "common/RedtapeWindows.h"
#else
#include <unistd.h>
#endif

namespace Arcadia
{
	static std::string s_data_path;
	static std::string s_logs_path;
	static bool s_started_by_arcadia = false;
	static bool s_log_rotated = false;

	static std::mutex s_session_mutex;
	static std::string s_session_started;
	static std::string s_session_game;

	static std::string NowUTC();
	static std::string JsonString(std::string_view value);
	static void WriteSession(std::string_view state, std::string_view detail, bool ended);
} // namespace Arcadia

void Arcadia::SetDataPath(std::string path)
{
	s_data_path = std::move(path);
}

const std::string& Arcadia::GetDataPath()
{
	return s_data_path;
}

void Arcadia::SetLogsPath(std::string path)
{
	s_logs_path = std::move(path);
}

const std::string& Arcadia::GetLogsPath()
{
	return s_logs_path;
}

void Arcadia::SetStartedByArcadia(bool started)
{
	s_started_by_arcadia = started;
}

bool Arcadia::IsStartedByArcadia()
{
	return s_started_by_arcadia;
}

std::string Arcadia::PrepareLogFile(const std::string& logs_folder)
{
	std::string path = Path::Combine(logs_folder, "wyvern.log");
	if (!s_log_rotated)
	{
		s_log_rotated = true;
		FileSystem::EnsureDirectoryExists(logs_folder.c_str(), true);
		if (FileSystem::FileExists(path.c_str()))
		{
			const std::string previous = Path::Combine(logs_folder, "wyvern.prev.log");
			FileSystem::DeleteFilePath(previous.c_str());
			FileSystem::RenamePath(path.c_str(), previous.c_str());
		}
	}
	return path;
}

std::string Arcadia::NowUTC()
{
	const std::time_t now = std::time(nullptr);
	std::tm utc = {};
#ifdef _WIN32
	gmtime_s(&utc, &now);
#else
	gmtime_r(&now, &utc);
#endif
	char buf[32];
	std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &utc);
	return buf;
}

std::string Arcadia::JsonString(std::string_view value)
{
	std::string out;
	out.reserve(value.size() + 2);
	out += '"';
	for (const char ch : value)
	{
		switch (ch)
		{
			case '"': out += "\\\""; break;
			case '\\': out += "\\\\"; break;
			case '\n': out += "\\n"; break;
			case '\r': out += "\\r"; break;
			case '\t': out += "\\t"; break;
			default:
				if (static_cast<unsigned char>(ch) < 0x20)
					out += fmt::format("\\u{:04x}", static_cast<unsigned>(static_cast<unsigned char>(ch)));
				else
					out += ch;
				break;
		}
	}
	out += '"';
	return out;
}

void Arcadia::WriteSession(std::string_view state, std::string_view detail, bool ended)
{
	const std::string& folder = s_logs_path.empty() ? EmuFolders::Logs : s_logs_path;
	if (folder.empty())
		return;

#ifdef _WIN32
	const unsigned long pid = GetCurrentProcessId();
#else
	const unsigned long pid = static_cast<unsigned long>(getpid());
#endif

	std::string_view version = BuildVersion::GitTag;
	if (version.starts_with('v'))
		version.remove_prefix(1);
	if (!BuildVersion::GitTaggedCommit)
		version = BuildVersion::GitRev;

	const std::string json = fmt::format(
		"{{\n"
		"  \"schema\": 1,\n"
		"  \"version\": {},\n"
		"  \"commit\": {},\n"
		"  \"pid\": {},\n"
		"  \"started\": {},\n"
		"  \"ended\": {},\n"
		"  \"state\": {},\n"
		"  \"detail\": {},\n"
		"  \"game\": {},\n"
		"  \"log\": {}\n"
		"}}\n",
		JsonString(version), JsonString(BuildVersion::GitHash), pid, JsonString(s_session_started),
		ended ? JsonString(NowUTC()) : std::string("null"), JsonString(state), JsonString(detail),
		JsonString(s_session_game), JsonString(Path::Combine(folder, "wyvern.log")));

	// Write a temporary file and rename it, so Arcadia never reads half a report.
	FileSystem::EnsureDirectoryExists(folder.c_str(), true);
	const std::string path = Path::Combine(folder, "last-session.json");
	const std::string temp = path + ".tmp";
	if (!FileSystem::WriteStringToFile(temp.c_str(), json) || !FileSystem::RenamePath(temp.c_str(), path.c_str()))
		Console.WarningFmt("Arcadia: could not write {}", path);
}

void Arcadia::BeginSession(std::string_view game)
{
	std::unique_lock lock(s_session_mutex);
	s_session_started = NowUTC();
	s_session_game = game;
	WriteSession("running", {}, false);
}

void Arcadia::EndSession(std::string_view state, std::string_view detail)
{
	std::unique_lock lock(s_session_mutex);
	if (s_session_started.empty())
		s_session_started = NowUTC();
	WriteSession(state, detail, true);
}

bool Arcadia::PrintSettingsCatalogue(const std::string& resources_folder)
{
	const std::string path = Path::Combine(resources_folder, "settings-catalogue.json");
	const std::optional<std::string> catalogue = FileSystem::ReadFileToString(path.c_str());
	if (!catalogue.has_value())
	{
		std::fprintf(stderr, "Wyvern's settings catalogue is missing: %s\n", path.c_str());
		return false;
	}
	std::fwrite(catalogue->data(), 1, catalogue->size(), stdout);
	std::fflush(stdout);
	return true;
}
