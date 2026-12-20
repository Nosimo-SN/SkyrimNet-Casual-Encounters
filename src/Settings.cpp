#include "Settings.h"

namespace SNCasual
{
    namespace
    {
        SettingsData g_settings{};

        template <class T>
        void ClampValue(T& a_value, T a_min, T a_max)
        {
            a_value = std::clamp(a_value, a_min, a_max);
        }

        void TrimList(std::vector<std::string>& a_list)
        {
            std::vector<std::string> out;
            for (auto& s : a_list) {
                auto first = s.find_first_not_of(" \t\r\n");
                if (first == std::string::npos) {
                    continue;
                }
                auto last = s.find_last_not_of(" \t\r\n");
                auto trimmed = s.substr(first, last - first + 1);
                if (trimmed.size() > 128) {
                    trimmed.resize(128);
                }
                if (std::find(out.begin(), out.end(), trimmed) == out.end()) {
                    out.push_back(std::move(trimmed));
                }
                if (out.size() >= 64) {
                    break;
                }
            }
            a_list = std::move(out);
        }
    }

    SettingsData& Settings::Get()
    {
        return g_settings;
    }

    void Settings::ResetToDefaults()
    {
        g_settings = SettingsData{};
        OnChanged();
    }

    void Settings::Clamp(SettingsData& s)
    {
        auto& g = s.general;
        if (g.mode != 0 && g.mode != 1) {
            g.mode = 0;  // the old "Narrated" placeholder (2) ran as Classic
        }
        ClampValue(g.arousalSource, 0, 2);
        ClampValue(g.framework, 0, 2);
        ClampValue(g.pollingInterval, 5.0f, 300.0f);
        ClampValue(g.cooldownMinutes, 0.0f, 600.0f);
        ClampValue(g.maxActiveScenes, 1, 10);
        ClampValue(g.maxSoloScenes, 0, 10);
        ClampValue(g.timeWindowStart, 0.0f, 24.0f);
        ClampValue(g.timeWindowEnd, 0.0f, 24.0f);
        ClampValue(g.sceneStartDelay, 0.0f, 600.0f);
        ClampValue(g.arrivalDelaySeconds, 0.0f, 600.0f);
        ClampValue(g.sceneTimeoutMinutes, 1.0f, 60.0f);
        if (g.hotkeyOpenSettings > 0xFF) g.hotkeyOpenSettings = 0;
        if (g.hotkeyToggleMod > 0xFF) g.hotkeyToggleMod = 0;
        if (g.hotkeyOpenSettings != 0 && g.hotkeyOpenSettings == g.hotkeyToggleMod) {
            g.hotkeyToggleMod = 0;  // one action per key
        }

        auto& a = s.arousal;
        ClampValue(a.minNpcArousal, 0.0f, 100.0f);
        ClampValue(a.minPlayerArousal, 0.0f, 100.0f);
        ClampValue(a.baseChance, 0.0f, 100.0f);
        ClampValue(a.drivenCrazyChance, 0.0f, 100.0f);
        ClampValue(a.soloCheckInterval, 10.0f, 600.0f);
        ClampValue(a.desperationMultiplier, 0.0f, 10.0f);
        ClampValue(a.desperationMax, 1.0f, 51.0f);
        ClampValue(a.gainPerGameHour, 0.0f, 50.0f);
        ClampValue(a.witnessBoost, 0.0f, 100.0f);
        ClampValue(a.afterScene, 0.0f, 100.0f);

        auto& p = s.participants;
        ClampValue(p.maxParticipants, 2, 5);
        ClampValue(p.groupChance, 0.0f, 100.0f);
        ClampValue(p.minRelationshipRank, -4, 4);
        ClampValue(p.relationshipChanceBonus, 0.0f, 25.0f);
        TrimList(p.skippedQuests);

        auto& r = s.relationships;
        ClampValue(r.gainChance, 10, 100);
        ClampValue(r.npcBondMax, 1, 4);

        auto& f = s.filters;
        TrimList(f.excludedRaces);
        TrimList(f.excludedFactions);
        TrimList(f.locationBlacklist);
        ClampValue(f.creatureArousal, 0.0f, 100.0f);

        auto& l = s.location;
        ClampValue(l.scanRadius, 256.0f, 8192.0f);
        ClampValue(l.bedRadius, 0.0f, 4096.0f);
        ClampValue(l.maxBystanders, 0, 20);
        ClampValue(l.privateRadius, 500.0f, 8000.0f);
        ClampValue(l.privateFollowerRadius, 300.0f, 1900.0f);
        ClampValue(l.privateWalkTimeout, 15.0f, 180.0f);
        ClampValue(l.calmRadius, 0.0f, 2048.0f);
        ClampValue(l.calmDuration, 0.0f, 600.0f);

        auto& ai = s.ai;
        ClampValue(ai.maxLlmCallsPerMinute, 1, 30);
        ClampValue(ai.maxApproaches, 1, 5);
        ClampValue(ai.quietBystanders, 0, 2);
        if (ai.privateArrivalText == "{initiator} and {partner} have slipped away from everyone else and are finally alone together.") {
            ai.privateArrivalText = AISettings{}.privateArrivalText;  // saved before the text said they may begin
        }
        ClampValue(ai.approachTimeout, 10.0f, 180.0f);
        ClampValue(ai.arrivalDistance, 100.0f, 600.0f);
        ClampValue(ai.watchSeconds, 15.0f, 300.0f);
        ClampValue(ai.flirtyWatchSeconds, 60.0f, 600.0f);
        ClampValue(ai.retryHoldSeconds, 10.0f, 300.0f);
        ClampValue(ai.declineCooldownMinutes, 0.0f, 720.0f);
        ClampValue(ai.desperationMax, 1, 10);
        ClampValue(ai.chancePerLevel, 0.0f, 50.0f);
        ClampValue(ai.pairBarHours, 0.0f, 48.0f);
        ClampValue(ai.desperationDecayHours, 0.1f, 24.0f);
        for (auto* text : { &ai.classicText, &ai.soloText, &ai.soloRejectedText, &ai.awarenessText, &ai.promptText, &ai.groupAwarenessText, &ai.groupPromptText, &ai.nudgeText, &ai.flirtyAwarenessText, &ai.flirtyOpenText, &ai.flirtyEarlyText, &ai.flirtyLateText }) {
            if (text->size() > 500) {
                text->resize(500);
            }
        }

        ClampValue(s.effects.notifications, 0, 2);
        ClampValue(s.effects.toastSeconds, 2.0f, 15.0f);
        ClampValue(s.effects.popupX, 0.0f, 100.0f);
        ClampValue(s.effects.popupY, 0.0f, 100.0f);
        ClampValue(s.debug.logLevel, 0, 6);
        s.schema = 1;
    }

    bool Settings::ApplyJson(const json& a_json, std::string& a_error)
    {
        if (!a_json.is_object()) {
            a_error = "settings must be a JSON object";
            return false;
        }
        try {
            // Start from the current values so a partial object only changes what it names.
            json merged = ToJson();
            merged.merge_patch(a_json);
            SettingsData parsed = merged.get<SettingsData>();
            Clamp(parsed);
            g_settings = std::move(parsed);
        } catch (const std::exception& e) {
            a_error = e.what();
            return false;
        }
        OnChanged();
        return true;
    }

    json Settings::ToJson()
    {
        return json(g_settings);
    }

    void Settings::OnChanged()
    {
        auto level = static_cast<spdlog::level::level_enum>(g_settings.debug.logLevel);
        spdlog::set_level(level);
        spdlog::flush_on(level);
    }
}
