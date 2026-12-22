// SPDX-FileCopyrightText: 2026 Wyvern contributors
// SPDX-License-Identifier: GPL-3.0+

// Wyvern game menu and controller navigation to native settings.

#include "Achievements.h"
#include "Arcadia.h"
#include "GS/Renderers/Common/GSTexture.h"
#include "GameDatabase.h"
#include "GameList.h"
#include "GS.h"
#include "Host.h"
#include "INISettingsInterface.h"
#include "ImGui/FullscreenUI.h"
#include "ImGui/FullscreenUI_Internal.h"
#include "ImGui/ImGuiFullscreen.h"
#include "ImGui/ImGuiManager.h"
#include "ImGui/ImGuiOverlays.h"
#include "VMManager.h"

#include "common/Error.h"
#include "common/FileSystem.h"

#include "IconsFontAwesome.h"
#include "fmt/format.h"
#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <array>
#include <ctime>
#include <utility>

namespace FullscreenUI
{
	namespace
	{
		enum class GameMenuPage
		{
			Tiles,
			Settings,
			LoadState,
			ManageSaves,
		};

		enum GameMenuTile : int
		{
			TileResume,
			TileSaveState,
			TileLoadState,
			TileSettings,
			TileChangeDisc,
			TileScreenshot,
			TileRestart,
			TileManageSaves,
			TileReturn,
			TileCount,
		};

		struct SlotRow
		{
			s32 slot;
			std::string path;
			std::string date;
			bool exists;
		};

		constexpr ImU32 PAPER = IM_COL32(13, 17, 34, 252);
		constexpr ImU32 INK = IM_COL32(231, 239, 255, 255);
		constexpr ImU32 ACCENT = IM_COL32(58, 65, 144, 255);
		constexpr ImU32 TILE_BORDER = IM_COL32(58, 69, 104, 255);
		constexpr ImU32 TILE_HOVER = IM_COL32(34, 43, 76, 255);
		constexpr ImU32 CAPTION = IM_COL32(124, 209, 255, 255);
		constexpr ImU32 DISABLED_TEXT = IM_COL32(141, 151, 179, 255);
		constexpr ImU32 WHITE = IM_COL32(255, 255, 255, 255);
		constexpr ImU32 DIM = IM_COL32(3, 5, 19, 175);

		GameMenuPage s_page = GameMenuPage::Tiles;
		int s_focus = TileResume;
		int s_tab = 0;
		std::array<int, 5> s_rows{};
		int s_list_focus = 0;
		int s_delete_armed = -1;
		bool s_back_requested = false;
		std::vector<SlotRow> s_slots;
	} // namespace

	static bool TileEnabled(int tile);
	static void ActivateTile(int tile);
	static void RefreshSlots(bool existing_only);
	static void GameMenuBack();
	static bool DrawTile(ImDrawList* dl, const ImRect& rect, const char* icon, std::string_view label, bool focused,
		bool enabled, bool footer, float font_size);
} // namespace FullscreenUI

void FullscreenUI::ResetGameMenu()
{
	s_page = GameMenuPage::Tiles;
	s_focus = TileResume;
	s_list_focus = 0;
	s_delete_armed = -1;
	s_back_requested = false;
	s_slots.clear();
}

void FullscreenUI::RequestGameMenuBack()
{
	s_back_requested = true;
}

bool FullscreenUI::TileEnabled(int tile)
{
	const bool has_game = (s_current_disc_crc != 0);
	switch (tile)
	{
		case TileSaveState:
			return has_game;
		case TileLoadState:
			return has_game && !Achievements::IsHardcoreModeActive();
		case TileManageSaves:
			return !s_current_disc_serial.empty();
		default:
			return true;
	}
}

void FullscreenUI::RefreshSlots(bool existing_only)
{
	s_slots.clear();
	for (s32 slot = 1; slot <= VMManager::NUM_SAVE_STATE_SLOTS; slot++)
	{
		SlotRow row;
		row.slot = slot;
		row.path = VMManager::GetSaveStateFileName(s_current_disc_serial.c_str(), s_current_disc_crc, slot);
		FILESYSTEM_STAT_DATA sd;
		row.exists = !row.path.empty() && FileSystem::StatFile(row.path.c_str(), &sd);
		if (row.exists)
		{
			char buf[64];
			std::tm local = {};
			const std::time_t when = sd.ModificationTime;
#ifdef _MSC_VER
			localtime_s(&local, &when);
#else
			localtime_r(&when, &local);
#endif
			std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &local);
			row.date = buf;
		}
		if (row.exists || !existing_only)
			s_slots.push_back(std::move(row));
	}
	s_list_focus = std::clamp(s_list_focus, 0, std::max(0, static_cast<int>(s_slots.size()) - 1));
}

void FullscreenUI::GameMenuBack()
{
	if (s_page != GameMenuPage::Tiles)
	{
		s_page = s_page == GameMenuPage::ManageSaves ? GameMenuPage::Settings : GameMenuPage::Tiles;
		s_delete_armed = -1;
		return;
	}
	ClosePauseMenu();
}

void FullscreenUI::ActivateTile(int tile)
{
	if (!TileEnabled(tile))
		return;

	switch (tile)
	{
		case TileResume:
			ClosePauseMenu();
			break;

		case TileSaveState:
			// Saves to the current slot; Wyvern shows its own notice when the save finishes.
			ClosePauseMenu();
			SaveStateSelectorUI::SaveCurrentSlot();
			break;

		case TileLoadState:
			s_page = GameMenuPage::LoadState;
			s_list_focus = 0;
			RefreshSlots(false);
			break;

		case TileSettings:
			s_page = GameMenuPage::Settings;
			break;

		case TileChangeDisc:
			s_current_main_window = MainWindowType::None;
			RequestChangeDisc();
			break;

		case TileScreenshot:
			GSQueueSnapshot(std::string());
			ClosePauseMenu();
			break;

		case TileRestart:
			RequestReset();
			break;

		case TileManageSaves:
			s_page = GameMenuPage::ManageSaves;
			s_list_focus = 0;
			s_delete_armed = -1;
			RefreshSlots(true);
			break;

		case TileReturn:
			// Started by Arcadia (or with -batch), closing the game exits Wyvern, and Arcadia, which waits for that
			// exit, shows its library again. On its own, the footer quits Wyvern.
			if (Arcadia::IsStartedByArcadia() || Host::InBatchMode())
				RequestShutdown(false);
			else
				Host::RequestExitApplication(false);
			break;

		default:
			break;
	}
}

bool FullscreenUI::DrawTile(ImDrawList* dl, const ImRect& rect, const char* icon, std::string_view label, bool focused,
	bool enabled, bool footer, float font_size)
{
	const bool hovered = enabled && ImGui::IsMouseHoveringRect(rect.Min, rect.Max);
	const float rounding = 4.0f * (font_size / 34.0f);

	if (!footer)
	{
		if (focused)
			dl->AddRectFilled(rect.Min, rect.Max, ACCENT, rounding);
		else if (hovered)
			dl->AddRectFilled(rect.Min, rect.Max, TILE_HOVER, rounding);
		if (!focused)
			dl->AddRect(rect.Min, rect.Max, TILE_BORDER, rounding, 1.0f);
	}
	else if (focused)
	{
		dl->AddRectFilled(rect.Min, rect.Max, ACCENT, rounding);
	}
	else if (hovered)
	{
		dl->AddRectFilled(rect.Min, rect.Max, TILE_HOVER, rounding);
	}

	ImU32 color = footer ? CAPTION : INK;
	if (focused)
		color = WHITE;
	else if (!enabled)
		color = DISABLED_TEXT;

	// Icon, two spaces, then the label.
	const std::string text = fmt::format("{}  {}", icon, label);
	ImFont* font = ImGuiFullscreen::g_large_font.first;
	const ImVec2 size = font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, text.c_str(), text.c_str() + text.size());
	if (focused)
		dl->AddRect(rect.Min, rect.Max, CAPTION, rounding);
	const float x = rect.Min.x + font_size * 0.8f;
	const ImVec2 pos(std::max(rect.Min.x + font_size * 0.3f, x), rect.Min.y + (rect.GetHeight() - size.y) * 0.5f);
	dl->PushClipRect(rect.Min, rect.Max, true);
	dl->AddText(font, font_size, pos, color, text.c_str(), text.c_str() + text.size());
	dl->PopClipRect();

	return hovered;
}

void FullscreenUI::DrawGameMenu()
{
	ImGuiIO& io = ImGui::GetIO();
	const ImVec2 display = io.DisplaySize;
	if (display.x <= 0 || display.y <= 0)
		return;
	const bool settings = s_page == GameMenuPage::Settings;
	const bool root = s_page == GameMenuPage::Tiles || settings;
	const bool wide = settings && display.x >= display.y * 1.45f && display.x >= 960;
	const float scale = std::min(display.y / 840.0f, display.x / (wide ? 1280.0f : settings ? 820.0f : 480.0f));
	const float card_width = (root ? 428.0f : 460.0f) * scale;
	const float padding = 20.0f * scale;
	const float gap = 8.0f * scale;
	const float title_size = 26.0f * scale;
	const float caption_size = 16.0f * scale;
	const float tile_size = 23.0f * scale;
	const float tile_height = 62.0f * scale;
	const float list_size = 24.0f * scale;
	const float list_height = 1.6f * list_size;

	ImFont* font = ImGuiFullscreen::g_large_font.first;
	const bool swap = io.ConfigNavSwapGamepadButtons;

	auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, false); };
	const bool up = pressed(ImGuiKey_GamepadDpadUp) || pressed(ImGuiKey_UpArrow);
	const bool down = pressed(ImGuiKey_GamepadDpadDown) || pressed(ImGuiKey_DownArrow);
	const bool left = pressed(ImGuiKey_GamepadDpadLeft) || pressed(ImGuiKey_LeftArrow);
	const bool right = pressed(ImGuiKey_GamepadDpadRight) || pressed(ImGuiKey_RightArrow);
	const bool accept = ImGui::IsKeyPressed(swap ? ImGuiKey_GamepadFaceRight : ImGuiKey_GamepadFaceDown, false) ||
						ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
	const bool key_cancel = ImGui::IsKeyPressed(swap ? ImGuiKey_GamepadFaceDown : ImGuiKey_GamepadFaceRight, false) ||
							ImGui::IsKeyPressed(ImGuiKey_Escape, false);
	// Guide (and Escape, when it reaches the hotkey too) asks to go back through RequestGameMenuBack().
	// Ignore that request when the same press was already handled here as a key.
	static double s_last_key_cancel = -1.0;
	if (key_cancel)
		s_last_key_cancel = ImGui::GetTime();
	const bool back_request = std::exchange(s_back_requested, false) && (ImGui::GetTime() - s_last_key_cancel) > 0.25;
	const bool cancel = key_cancel || back_request;
	const bool mouse_moved = (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f);
	const bool clicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left);

	// One window over the whole screen, so nothing else takes the input while the menu is open.
	ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
	ImGui::SetNextWindowSize(display);
	ImGui::Begin("##arcadia_game_menu", nullptr,
		ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
			ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing);
	ImGui::SetWindowFocus();
	ImDrawList* dl = ImGui::GetWindowDrawList();

	// The paused picture stays behind the card, dimmed.
	dl->AddRectFilled(ImVec2(0.0f, 0.0f), display, DIM);

	const float card_height = (root ? 748.0f : 610.0f) * scale;
	const float panel_width = 790.0f * scale;
	const float width = wide ? card_width + gap * 2 + panel_width : settings ? panel_width : card_width;
	const ImVec2 card_min((display.x - width) * .5f, (display.y - card_height) * .5f);
	const ImVec2 card_max(card_min.x + card_width, card_min.y + card_height);
	if (!settings || wide)
		dl->AddRectFilled(card_min, card_max, PAPER, 14.0f * scale);
	const char* caption = "ARCADIA / WYVERN";
	float y = card_min.y + padding;
	const float close_x = card_min.x + width - padding - title_size;
	const ImRect close_rect(ImVec2(close_x, y), ImVec2(close_x + title_size, y + title_size));
	const bool close_hovered = ImGui::IsMouseHoveringRect(close_rect.Min, close_rect.Max);
	if (!root)
	{
		dl->AddText(font, caption_size, ImVec2(card_min.x + padding, y), CAPTION, caption);
		y += caption_size * 1.5f;
		dl->AddText(font, title_size, ImVec2(card_min.x + padding, y), INK,
			s_page == GameMenuPage::LoadState ? FSUI_CSTR("Load state") : FSUI_CSTR("Manage saves"));
		y += title_size * 1.5f;
	}
	if (clicked && close_hovered)
	{
		ClosePauseMenu();
		ImGui::End();
		return;
	}
	if (cancel)
	{
		GameMenuBack();
		ImGui::End();
		return;
	}

	const float left_x = card_min.x + padding;
	const float inner_width = card_width - padding * 2.0f;

	if (root)
	{
		struct Action { int id; const char* icon; const char* label; };
		const Action actions[] = {
			{TileResume, ICON_FA_CIRCLE_PLAY, FSUI_CSTR("Resume game")},
			{TileSaveState, ICON_FA_DOWNLOAD, FSUI_CSTR("Save state")},
			{TileLoadState, ICON_FA_CLOCK_ROTATE_LEFT, FSUI_CSTR("Load state")},
			{TileSettings, ICON_FA_GEARS, FSUI_CSTR("Settings")},
			{TileReturn, ICON_FA_ARROW_LEFT, Arcadia::IsStartedByArcadia() ? FSUI_CSTR("Return to library") : FSUI_CSTR("Quit Wyvern")}
		};
		if (!settings && (up || down))
		{
			int index = 0;
			while (index < 4 && actions[index].id != s_focus)
				index++;
			for (int i = index + (down ? 1 : -1); i >= 0 && i < 5; i += down ? 1 : -1)
			{
				if (TileEnabled(actions[i].id))
				{
					s_focus = actions[i].id;
					break;
				}
			}
		}
		int activate = -1;
		if (!settings || wide)
		{
			auto artwork = [&](const char* name, float top, float height, float crop) {
				if (GSTexture* texture = GetCachedTexture(name))
					dl->AddImage(reinterpret_cast<ImTextureID>(texture->GetNativeHandle()),
						ImVec2(left_x, card_min.y + top * scale), ImVec2(left_x + inner_width, card_min.y + (top + height) * scale),
						ImVec2(crop, 0), ImVec2(1 - crop, 1));
			};
			artwork("icons/WyvernMenu.png", 12, 315, .154f);
			artwork("icons/WyvernCaption.png", 271, 91, 0);
			y = card_min.y + 374 * scale;
			for (const Action& action : actions)
			{
				const ImRect row(ImVec2(left_x, y), ImVec2(left_x + inner_width, y + tile_height));
				const bool hover = DrawTile(dl, row, action.icon, action.label, action.id == s_focus,
					TileEnabled(action.id), action.id == TileReturn, tile_size);
				if (hover && ((!settings && mouse_moved) || clicked))
					s_focus = action.id;
				if (hover && clicked)
					activate = action.id;
				y += tile_height + gap;
			}
			if (!settings && accept)
				activate = s_focus;
		}
		if (settings)
		{
			const float x = wide ? card_max.x + 2 * gap : card_min.x;
			dl->AddRectFilled(ImVec2(x, card_min.y), ImVec2(x + panel_width, card_max.y), PAPER, 14 * scale);
			dl->AddText(font, title_size, ImVec2(x + padding, card_min.y + padding), WHITE, FSUI_CSTR("Settings"));
			const char* tabs[] = {"General", "Video", "Audio", "Controllers", "PlayStation 2"};
			if (left || pressed(ImGuiKey_GamepadL1) || pressed(ImGuiKey_PageUp))
				s_tab = (s_tab + 4) % 5;
			else if (right || pressed(ImGuiKey_GamepadR1) || pressed(ImGuiKey_PageDown))
				s_tab = (s_tab + 1) % 5;
			const float tab_width = (panel_width - 2 * padding) / 5;
			for (int i = 0; i < 5; i++)
			{
				const ImVec2 start(x + padding + i * tab_width, card_min.y + 75 * scale);
				const ImVec2 end(start.x + tab_width, start.y + 36 * scale);
				if (clicked && ImGui::IsMouseHoveringRect(start, end))
					s_tab = i;
				dl->AddText(font, 19 * scale, start, i == s_tab ? CAPTION : INK, tabs[i]);
				if (i == s_tab)
					dl->AddLine(ImVec2(start.x, end.y), end, CAPTION, 3 * scale);
			}
			struct Destination { int tab; const char* label; SettingsPage page; int action = -1; };
			const Destination destinations[] = {
				{0, "Screenshot", SettingsPage::Count, TileScreenshot},
				{0, "Change disc", SettingsPage::Count, TileChangeDisc},
				{0, "Restart game", SettingsPage::Count, TileRestart},
				{0, "Manage saves", SettingsPage::Count, TileManageSaves},
				{0, "Memory cards", SettingsPage::MemoryCard},
				{0, "Interface", SettingsPage::Interface},
				{0, "Emulation", SettingsPage::Emulation},
				{1, "Graphics", SettingsPage::Graphics},
				{1, "On-screen display", SettingsPage::OSD},
				{2, "Audio settings", SettingsPage::Audio},
				{3, "Controllers and hotkeys", SettingsPage::Controller},
				{4, "Game properties, patches and cheats", SettingsPage::Summary},
				{4, "BIOS", SettingsPage::BIOS},
				{4, "Network and hard disk", SettingsPage::NetworkHDD},
				{4, "Folders", SettingsPage::Folders},
				{4, "Achievements", SettingsPage::Achievements},
				{4, "Advanced", SettingsPage::Advanced}
			};
			int count = 0;
			for (const auto& item : destinations)
				if (item.tab == s_tab)
					count++;
			int& focus = s_rows[s_tab];
			focus = std::clamp(focus + int(down) - int(up), 0, count - 1);
			int index = 0;
			for (const auto& item : destinations)
			{
				if (item.tab != s_tab)
					continue;
				const float top = card_min.y + 142 * scale + index * (tile_height + gap);
				const ImRect row(ImVec2(x + padding, top), ImVec2(x + panel_width - padding, top + tile_height));
				const bool enabled = item.action < 0 || TileEnabled(item.action);
				const bool hover = DrawTile(dl, row, ICON_FA_GEARS, item.label, focus == index, enabled, false, tile_size);
				if (hover && mouse_moved)
					focus = index;
				if (enabled && ((accept && focus == index) || (hover && clicked)))
				{
					focus = index;
					if (item.action >= 0)
						activate = item.action;
					else if (item.page == SettingsPage::Summary)
						SwitchToGameSettings();
					else
					{
						SwitchToSettings();
						s_settings_page = item.page;
						QueueResetFocus(FocusResetType::WindowChanged);
					}
					break;
				}
				index++;
			}
			dl->AddText(font, caption_size, ImVec2(x + padding, card_max.y - 48 * scale), CAPTION,
				"LB / RB   Switch tab       A   Select       B   Back");
		}
		if (activate >= 0)
			ActivateTile(activate);
	}
	else
	{
		const bool loading = (s_page == GameMenuPage::LoadState);
		if (!s_slots.empty())
		{
			if (up)
				s_list_focus = std::max(0, s_list_focus - 1);
			else if (down)
				s_list_focus = std::min(static_cast<int>(s_slots.size()) - 1, s_list_focus + 1);
			if (up || down)
				s_delete_armed = -1;
		}

		int chosen = -1;
		for (int i = 0; i < static_cast<int>(s_slots.size()); i++)
		{
			const SlotRow& row = s_slots[i];
			const ImRect rect(ImVec2(left_x, y + i * list_height), ImVec2(left_x + inner_width, y + (i + 1) * list_height - 2.0f * scale));
			const bool enabled = row.exists;
			const bool hovered = enabled && ImGui::IsMouseHoveringRect(rect.Min, rect.Max);
			if (hovered && mouse_moved)
				s_list_focus = i;
			const bool focused = (i == s_list_focus);
			if (focused)
				dl->AddRectFilled(rect.Min, rect.Max, ACCENT, 4.0f * scale);
			else if (hovered)
				dl->AddRectFilled(rect.Min, rect.Max, TILE_HOVER, 4.0f * scale);

			const ImU32 color = focused ? WHITE : (enabled ? INK : DISABLED_TEXT);
			std::string text;
			if (!loading && s_delete_armed == i)
				text = fmt::format(fmt::runtime(FSUI_STR("Slot {}: press A again to delete")), row.slot);
			else
				text = fmt::format("{}  {}", ICON_FA_FLOPPY_DISK,
					fmt::format(fmt::runtime(FSUI_STR("Slot {}")), row.slot) + "    " + (row.exists ? row.date : FSUI_STR("Empty")));
			const ImVec2 size = font->CalcTextSizeA(list_size, FLT_MAX, 0.0f, text.c_str());
			dl->AddText(font, list_size, ImVec2(rect.Min.x + list_size * 0.5f, rect.Min.y + (rect.GetHeight() - size.y) * 0.5f), color,
				text.c_str());
			if (hovered && clicked)
				chosen = i;
		}
		if (s_slots.empty())
			dl->AddText(font, list_size, ImVec2(left_x, y), INK, FSUI_CSTR("This game has no save states."));

		const float hint_y = y + list_rows * list_height + gap;
		dl->AddText(font, list_size * 0.75f, ImVec2(left_x, hint_y), CAPTION,
			loading ? FSUI_CSTR("A loads the slot. B goes back.") :
					  FSUI_CSTR("A twice deletes a state. Memory card saves are kept."));

		if (accept && !s_slots.empty())
			chosen = s_list_focus;
		if (chosen >= 0 && s_slots[chosen].exists)
		{
			const SlotRow& row = s_slots[chosen];
			if (loading)
			{
				const s32 slot = row.slot;
				ClosePauseMenu();
				Host::RunOnCPUThread([slot]() {
					Error error;
					if (!VMManager::LoadStateFromSlot(slot, false, &error))
						ReportStateLoadError(error.GetDescription(), slot, false);
				});
			}
			else if (s_delete_armed != chosen)
			{
				s_delete_armed = chosen;
			}
			else
			{
				FileSystem::DeleteFilePath(row.path.c_str());
				s_delete_armed = -1;
				RefreshSlots(true);
			}
		}
	}

	dl->AddText(font, title_size, close_rect.Min, close_hovered ? CAPTION : WHITE, ICON_FA_XMARK);
	ImGui::End();
}
