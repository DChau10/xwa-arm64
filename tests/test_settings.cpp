/*
 * Copyright (C) 2026 Dylan Chau
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */

#include "doctest/doctest.h"

#include "ui/settings.h"

#include <filesystem>
#include <fstream>
#include <string>

namespace {

std::string tempConfigPath(const char *name)
{
    return (std::filesystem::temp_directory_path() / name).string();
}

} // namespace

TEST_CASE("Settings save/load round-trips every persisted field")
{
    const std::string path = tempConfigPath("xwa-test-settings-roundtrip.json");
    std::filesystem::remove(path);
    std::filesystem::remove(path + ".tmp");

    Settings settings;
    settings.enableShareButton = true;
    settings.provider = CaptureProvider::SteamOnly;
    settings.tapAction = TapAction::CustomKey;
    settings.holdAction = HoldAction::ToggleRecording;
    settings.hold2Action = HoldAction::Disabled;
    settings.hapticMode = HapticMode::Simple;
    settings.holdDurationMs = 777;
    settings.hold2DurationMs = 3333;
    settings.customTap = { 0x41, true, false, true, false };
    settings.customHold = { 0x42, false, true, false, true };
    settings.customHold2 = { 0x43, true, true, true, true };

    REQUIRE(settings.save(path));

    const Settings loaded = Settings::load(path);

    CHECK(loaded.enableShareButton);
    CHECK(loaded.provider == CaptureProvider::SteamOnly);
    CHECK(loaded.tapAction == TapAction::CustomKey);
    CHECK(loaded.holdAction == HoldAction::ToggleRecording);
    CHECK(loaded.hold2Action == HoldAction::Disabled);
    CHECK(loaded.hapticMode == HapticMode::Simple);
    CHECK(loaded.holdDurationMs == 777);
    CHECK(loaded.hold2DurationMs == 3333);

    CHECK(loaded.customTap.vkCode == 0x41);
    CHECK(loaded.customTap.win);
    CHECK_FALSE(loaded.customTap.ctrl);
    CHECK(loaded.customTap.alt);
    CHECK_FALSE(loaded.customTap.shift);

    CHECK(loaded.customHold.vkCode == 0x42);
    CHECK_FALSE(loaded.customHold.win);
    CHECK(loaded.customHold.ctrl);
    CHECK_FALSE(loaded.customHold.alt);
    CHECK(loaded.customHold.shift);

    CHECK(loaded.customHold2.vkCode == 0x43);
    CHECK(loaded.customHold2.win);
    CHECK(loaded.customHold2.ctrl);
    CHECK(loaded.customHold2.alt);
    CHECK(loaded.customHold2.shift);

    std::filesystem::remove(path);
    std::filesystem::remove(path + ".tmp");
}

TEST_CASE("Settings load creates a default file when the config is missing")
{
    const std::string path = tempConfigPath("xwa-test-settings-missing.json");
    std::filesystem::remove(path);
    std::filesystem::remove(path + ".tmp");

    const Settings loaded = Settings::load(path);

    CHECK_FALSE(loaded.enableShareButton);
    CHECK(loaded.provider == CaptureProvider::Auto);
    CHECK(std::filesystem::exists(path));

    std::filesystem::remove(path);
    std::filesystem::remove(path + ".tmp");
}

TEST_CASE("Settings load tolerates malformed values instead of throwing")
{
    const std::string path = tempConfigPath("xwa-test-settings-malformed.json");
    std::filesystem::remove(path);

    {
        std::ofstream file(path);
        file << "{\n"
             << "  \"enableShareButton\": \"1\",\n"
             << "  \"provider\": \"garbage\",\n"
             << "  \"holdDurationMs\": \"\",\n"
             << "  \"customTapVk\": \"not-a-number\",\n"
             << "}\n";
    }

    const Settings loaded = Settings::load(path);

    // safeStoi must fall back to the field defaults instead of throwing.
    // ("not-a-number" has no digits, so std::stoi throws and the default
    // survives; values with a leading digit would partially parse instead.)
    CHECK(loaded.enableShareButton);
    CHECK(loaded.provider == CaptureProvider::Auto);
    CHECK(loaded.holdDurationMs == 1250);
    CHECK(loaded.customTap.vkCode == 0x7B); // VK_F12 default

    std::filesystem::remove(path);
}

TEST_CASE("formatKeyBinding renders modifiers and known key names")
{
    CHECK(formatKeyBinding({ 0x7B, false, false, false, false }) == "F12");
    CHECK(formatKeyBinding({ 0x7A, false, true, false, false }) == "Ctrl + F11");
    CHECK(formatKeyBinding({ 0x2C, true, false, true, false }) == "Win + Alt + Print Screen");
    CHECK(formatKeyBinding({ 0x41, true, true, true, true }) == "Win + Ctrl + Alt + Shift + A");
    CHECK(formatKeyBinding({ 0x00, false, false, false, false }) == "None");
    CHECK(formatKeyBinding({ 0x10, false, false, false, false }) == "0x10");
}

TEST_CASE("findSelectableKeyIndex locates keys and misses gracefully")
{
    CHECK(findSelectableKeyIndex(0x7B) >= 0);                 // F12
    CHECK(findSelectableKeyIndex(0x2C) >= 0);                 // Print Screen
    CHECK(findSelectableKeyIndex(0x99) == -1);                // not selectable
}
