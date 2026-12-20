// SPDX-FileCopyrightText: 2026 Wyvern contributors
// SPDX-License-Identifier: GPL-3.0+

// The Arcadia game menu: the card every Arcadia emulator shows when the player presses Guide or Escape in a game.
// Layout, colours and tiles follow Arcadia's docs/game-menu-and-settings.md. Settings and Controllers open
// Wyvern's own full-screen settings, which hold every setting.
// Needs proper testing with a controller, a keyboard and a mouse, at 100% and 150% display scale.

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
			LoadState,
			ManageSaves,
		};

		enum GameMenuTile : int
		{
			TileResume,
			TileSaveState,
			TileLoadState,
			TileControllers,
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

		// Arcadia's card colours.
		constexpr ImU32 PAPER = IM_COL32(249, 246, 241, 255);
		constexpr ImU32 INK = IM_COL32(24, 24, 25, 255);
		constexpr ImU32 ACCENT = IM_COL32(15, 35, 173, 255);
		constexpr ImU32 TILE_BORDER = IM_COL32(179, 174, 165, 255);
		constexpr ImU32 TILE_HOVER = IM_COL32(226, 231, 252, 255);
		constexpr ImU32 CAPTION = IM_COL32(102, 102, 102, 255);
		constexpr ImU32 DISABLED_TEXT = IM_COL32(24, 24, 25, 90);
		constexpr ImU32 WHITE = IM_COL32(255, 255, 255, 255);
		constexpr ImU32 DIM = IM_COL32(0, 0, 0, 90);

		GameMenuPage s_page = GameMenuPage::Tiles;
		int s_focus = TileResume;
		int s_last_column = 0;
		int s_list_focus = 0;
		int s_delete_armed = -1;
		bool s_back_requested = false;
		std::vector<SlotRow> s_slots;
	} // namespace

	static bool TileEnabled(int tile);
	static void ActivateTile(int tile);
	static void MoveFocus(int dx, int dy);
	static void RefreshSlots(bool existing_only);
	static void GameMenuBack();
	static bool DrawTile(ImDrawList* dl, const ImRect& rect, const char* icon, std::string_view label, bool focused,
		bool enabled, bool footer, float font_size);
} // namespace FullscreenUI

void FullscreenUI::ResetGameMenu()
{
	s_page = GameMenuPage::Tiles;
	s_focus = TileResume;
	s_last_column = 0;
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

// Rows of the grid: row 0 is Resume (full width), rows 1-4 have two columns, row 5 is the footer.
static int TileRow(int tile)
{
	if (tile == 0)
		return 0;
	if (tile == 9)
		return 5;
	return 1 + (tile - 1) / 2;
}

static int TileAt(int row, int column)
{
	if (row <= 0)
		return 0;
	if (row >= 5)
		return 9;
	return 1 + (row - 1) * 2 + column;
}

void FullscreenUI::MoveFocus(int dx, int dy)
{
	const int row = TileRow(s_focus);
	if (dx != 0)
	{
		// Left and right only move within a two-column row.
		if (row == 0 || row == 5)
			return;
		const int column = (s_focus - 1) % 2;
		const int other = TileAt(row, 1 - column);
		if ((dx > 0) == (column == 0) && TileEnabled(other))
		{
			s_focus = other;
			s_last_column = 1 - column;
		}
		return;
	}

	// Up and down keep the column, and skip past greyed-out tiles in the same direction.
	for (int next_row = row + dy; next_row >= 0 && next_row <= 5; next_row += dy)
	{
		const int candidate = TileAt(next_row, s_last_column);
		if (TileEnabled(candidate))
		{
			s_focus = candidate;
			return;
		}
		const int other = TileAt(next_row, 1 - s_last_column);
		if (next_row != 0 && next_row != 5 && TileEnabled(other))
		{
			s_focus = other;
			return;
		}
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
		s_page = GameMenuPage::Tiles;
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

		case TileControllers:
			SwitchToSettings();
			s_settings_page = SettingsPage::Controller;
			QueueResetFocus(FocusResetType::WindowChanged);
			break;

		case TileSettings:
			SwitchToSettings();
			QueueResetFocus(FocusResetType::WindowChanged);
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

	ImU32 color = footer ? ACCENT : INK;
	if (focused)
		color = WHITE;
	else if (!enabled)
		color = DISABLED_TEXT;

	// Icon, two spaces, then the label.
	const std::string text = fmt::format("{}  {}", icon, label);
	ImFont* font = ImGuiFullscreen::g_large_font.first;
	const ImVec2 size = font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, text.c_str(), text.c_str() + text.size());
	const float x = footer || rect.GetWidth() > size.x * 2.5f ? rect.Min.x + (rect.GetWidth() - size.x) * 0.5f :
																 rect.Min.x + font_size * 0.6f;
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
	// Reserve space for all six rows (including Return to library) and the
	// rule. Ten save slots also fit in this height. Shrink uniformly on small windows.
	constexpr float tile_units = 1.85f * (34.0f + 4.0f);
	constexpr float height_units = 2 * 20.0f + (16.0f + 26.0f) * 1.3f + 7.5f * 8.0f + 6 * tile_units;
	const float scale = std::min({std::max(1.0f, ImGuiManager::GetGlobalScale()),
		std::max(1.0f, display.y - 17.0f) / height_units, std::max(1.0f, display.x - 16.0f) / 720.0f});

	const float card_width = 720.0f * scale;
	const float padding = 20.0f * scale;
	const float gap = 8.0f * scale;
	const float title_size = 26.0f * scale;
	const float caption_size = 16.0f * scale;
	const float tile_size = 34.0f * scale;
	const float tile_height = tile_units * scale;
	const float list_size = 24.0f * scale;
	const float list_height = 1.6f * list_size;

	ImFont* font = ImGuiFullscreen::g_large_font.first;
	const bool swap = io.ConfigNavSwapGamepadButtons;

	auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, true); };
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

	const int list_rows = (s_page == GameMenuPage::Tiles) ? 0 : static_cast<int>(std::max<size_t>(s_slots.size(), 1));
	const float body_height = (s_page == GameMenuPage::Tiles) ?
								  (5.0f * tile_height + 4.0f * gap + 2.0f * gap + 1.0f + tile_height) :
								  (list_rows * list_height + gap + list_size * 1.4f);
	const float header_height = caption_size * 1.3f + title_size * 1.3f;
	const float card_height = padding * 2.0f + header_height + gap * 1.5f + body_height;
	const ImVec2 card_min(std::floor((display.x - card_width) * 0.5f), std::floor(std::max(8.0f, (display.y - card_height) * 0.5f)));
	const ImVec2 card_max(card_min.x + card_width, card_min.y + card_height);
	dl->AddRectFilled(card_min, card_max, PAPER, 6.0f * scale);

	// Caption and title, with the close button at the right of the title.
	const char* caption = Arcadia::IsStartedByArcadia() ? "ARCADIA / WYVERN" : "WYVERN";
	float y = card_min.y + padding;
	dl->AddText(font, caption_size, ImVec2(card_min.x + padding, y), CAPTION, caption);
	y += caption_size * 1.3f;

	std::string title = FSUI_STR("Game menu");
	if (s_page == GameMenuPage::LoadState)
		title = FSUI_STR("Load state");
	else if (s_page == GameMenuPage::ManageSaves)
		title = FSUI_STR("Manage saves");
	dl->AddText(font, title_size, ImVec2(card_min.x + padding, y), INK, title.c_str());

	const ImRect close_rect(ImVec2(card_max.x - padding - title_size * 1.2f, y), ImVec2(card_max.x - padding, y + title_size * 1.2f));
	const bool close_hovered = ImGui::IsMouseHoveringRect(close_rect.Min, close_rect.Max);
	if (close_hovered)
		dl->AddRectFilled(close_rect.Min, close_rect.Max, TILE_HOVER, 4.0f * scale);
	const ImVec2 x_size = font->CalcTextSizeA(title_size, FLT_MAX, 0.0f, ICON_FA_XMARK);
	dl->AddText(font, title_size, ImVec2(close_rect.Min.x + (close_rect.GetWidth() - x_size.x) * 0.5f,
									  close_rect.Min.y + (close_rect.GetHeight() - x_size.y) * 0.5f),
		INK, ICON_FA_XMARK);
	y += title_size * 1.3f + gap * 1.5f;

	if (cancel || (clicked && close_hovered))
	{
		GameMenuBack();
		ImGui::End();
		return;
	}

	const float left_x = card_min.x + padding;
	const float inner_width = card_width - padding * 2.0f;

	if (s_page == GameMenuPage::Tiles)
	{
		struct TileInfo
		{
			const char* icon;
			std::string label;
		};
		const std::array<TileInfo, TileCount> tiles = {{
			{ICON_FA_CIRCLE_PLAY, FSUI_STR("Resume game")},
			{ICON_FA_DOWNLOAD, FSUI_STR("Save state")},
			{ICON_FA_CLOCK_ROTATE_LEFT, FSUI_STR("Load state")},
			{ICON_FA_GAMEPAD, FSUI_STR("Controllers")},
			{ICON_FA_GEARS, FSUI_STR("Settings")},
			{ICON_FA_COMPACT_DISC, FSUI_STR("Change disc")},
			{ICON_FA_CAMERA, FSUI_STR("Screenshot")},
			{ICON_FA_ARROWS_ROTATE, FSUI_STR("Restart game")},
			{ICON_FA_FLOPPY_DISK, FSUI_STR("Manage saves")},
			{ICON_FA_ARROW_LEFT, Arcadia::IsStartedByArcadia() ? FSUI_STR("Return to library") : FSUI_STR("Quit Wyvern")},
		}};

		if (!TileEnabled(s_focus))
			s_focus = TileResume;
		if (up)
			MoveFocus(0, -1);
		else if (down)
			MoveFocus(0, 1);
		else if (left)
			MoveFocus(-1, 0);
		else if (right)
			MoveFocus(1, 0);

		const float half = (inner_width - gap) * 0.5f;
		int activate = -1;
		for (int tile = 0; tile < TileCount; tile++)
		{
			const int row = TileRow(tile);
			ImRect rect;
			if (row == 0)
			{
				rect = ImRect(ImVec2(left_x, y), ImVec2(left_x + inner_width, y + tile_height));
			}
			else if (row == 5)
			{
				// A rule, then the footer tile.
				const float rule_y = y + 4.0f * (tile_height + gap) + tile_height + gap;
				dl->AddLine(ImVec2(left_x, rule_y), ImVec2(left_x + inner_width, rule_y), TILE_BORDER, 1.0f);
				rect = ImRect(ImVec2(left_x, rule_y + gap), ImVec2(left_x + inner_width, rule_y + gap + tile_height));
			}
			else
			{
				const int column = (tile - 1) % 2;
				const float top = y + row * (tile_height + gap);
				const float x0 = left_x + column * (half + gap);
				rect = ImRect(ImVec2(x0, top), ImVec2(x0 + half, top + tile_height));
			}

			const bool enabled = TileEnabled(tile);
			const bool hovered = DrawTile(dl, rect, tiles[tile].icon, tiles[tile].label, s_focus == tile, enabled, row == 5, tile_size);
			if (hovered && mouse_moved)
				s_focus = tile;
			if (hovered && clicked)
				activate = tile;
		}

		if (accept)
			activate = s_focus;
		if (activate >= 0)
		{
			if (TileRow(activate) >= 1 && TileRow(activate) <= 4)
				s_last_column = (activate - 1) % 2;
			ActivateTile(activate);
		}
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

	ImGui::End();
}
