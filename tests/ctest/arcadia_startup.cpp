// SPDX-FileCopyrightText: 2026 Wyvern contributors
// SPDX-License-Identifier: GPL-3.0+

#include "../../wyvern-qt/ArcadiaStartup.h"

#include <gtest/gtest.h>

using namespace ArcadiaStartup;

TEST(ArcadiaStartup, LaunchArguments)
{
	Launch launch;
	EXPECT_TRUE(!launch.parse(L"", "42"));
	EXPECT_TRUE(!launch.parse(L"movie", ""));
	EXPECT_TRUE(!launch.parse(L"movie", "-1"));
	EXPECT_TRUE(!launch.parse(L"movie", "1.iso"));
	EXPECT_TRUE(!launch.parse(L"movie", "18446744073709551616"));
	EXPECT_TRUE(launch.parse(L"Arcadia \u65e5\u672c/power on.mp4", "123456"));
	EXPECT_TRUE(launch.cover == 123456 && launch.power_on == L"Arcadia \u65e5\u672c/power on.mp4");
	EXPECT_TRUE(!launch.parse(L"duplicate", "0"));
	EXPECT_TRUE(Launch{}.parse(L"no cover", "0"));
}

TEST(ArcadiaStartup, TimingAndMissingClips)
{
	const auto both = Sequence::select(true, true, true);
	EXPECT_TRUE(both.power_on && both.console && both.lengthMs() == 9000);
	EXPECT_TRUE(Sequence::frameAt(3999) == 119);
	EXPECT_TRUE(Sequence::frameAt(4000) == 120);
	EXPECT_TRUE(Sequence::frameAt(8999) == 269);
	EXPECT_TRUE(Sequence::frameAt(both.lengthMs()) == 270);
	EXPECT_TRUE(Sequence::select(true, true, false).lengthMs() == 4000);
	EXPECT_TRUE(Sequence::select(true, false, true).lengthMs() == 0);
	EXPECT_TRUE(Sequence::select(false, false, true).lengthMs() == 5000);
	EXPECT_TRUE(Sequence::select(false, false, false).lengthMs() == 0);
}

TEST(ArcadiaStartup, HeldLaunchAndFreshSkip)
{
	// A launch press, including one held through the entire film, is not a skip.
	Controls buttons;
	EXPECT_TRUE(!buttons.poll(1, true, true, true));
	EXPECT_TRUE(!buttons.poll(9001, true, true, true));
	EXPECT_TRUE(!buttons.released(9001));
	EXPECT_TRUE(!buttons.poll(9010, true, false, false));
	EXPECT_TRUE(!buttons.released(9059));
	EXPECT_TRUE(buttons.released(9060));

	for (auto time : {1000, 5000})
	{
		Controls skip;
		EXPECT_TRUE(!skip.poll(5, true, true, true));
		EXPECT_TRUE(!skip.poll(850, true, false, false));
		EXPECT_TRUE(skip.poll(time, true, true, true));
		EXPECT_TRUE(!skip.poll(time + 50, true, true, true));
		EXPECT_TRUE(!skip.released(time + 50));
		EXPECT_TRUE(!skip.poll(time + 100, true, false, true));
		EXPECT_TRUE(!skip.released(time + 150));
		EXPECT_TRUE(!skip.poll(time + 160, true, false, false));
		EXPECT_TRUE(skip.released(time + 210));
	}

	Controls background;
	EXPECT_TRUE(!background.poll(1, true, false, false));
	EXPECT_TRUE(!background.poll(20, false, true, true));
	EXPECT_TRUE(!background.poll(30, true, true, true));
}
