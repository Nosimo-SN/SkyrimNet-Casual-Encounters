#include "Arousal.h"

#include "Settings.h"

namespace SNCasual
{
    namespace
    {
        std::unordered_map<RE::FormID, Arousal::Entry> g_entries;
        RE::TESFaction* g_arousalFaction{ nullptr };
        bool g_warnedMissingMod{ false };

        float NowHours()
        {
            auto* cal = RE::Calendar::GetSingleton();
            return cal ? cal->GetHoursPassed() : 0.0f;
        }

        // A stable starting value per actor, 0..50, so a fresh save is not all zeros.
        float SeedFor(RE::FormID a_id)
        {
            std::uint32_t h = a_id * 2654435761u;
            return static_cast<float>(h % 51u);
        }
    }

    Arousal::Entry& Arousal::Touch(RE::FormID a_id)
    {
        auto it = g_entries.find(a_id);
        if (it == g_entries.end()) {
            it = g_entries.emplace(a_id, Entry{ SeedFor(a_id), NowHours() }).first;
        }
        return it->second;
    }

    float Arousal::GetBuiltIn(RE::Actor* a_actor)
    {
        const auto& cfg = Settings::Get().arousal;
        auto& e = Touch(a_actor->GetFormID());
        const float now = NowHours();
        const float elapsed = now - e.lastHours;
        if (elapsed > 0.0f) {
            e.value = std::clamp(e.value + elapsed * cfg.gainPerGameHour, 0.0f, 100.0f);
        }
        e.lastHours = now;
        return e.value;
    }

    bool Arousal::UsingArousalMod()
    {
        const auto source = static_cast<ArousalSource>(Settings::Get().general.arousalSource);
        switch (source) {
        case ArousalSource::kBuiltIn:
            return false;
        case ArousalSource::kArousalMod:
            if (!g_arousalFaction && !g_warnedMissingMod) {
                logger::warn("Arousal source is set to the arousal mod, but its faction was not found; using built-in arousal");
                g_warnedMissingMod = true;
            }
            return g_arousalFaction != nullptr;
        case ArousalSource::kAuto:
        default:
            return g_arousalFaction != nullptr;
        }
    }

    float Arousal::Get(RE::Actor* a_actor)
    {
        if (!a_actor) {
            return 0.0f;
        }
        if (UsingArousalMod()) {
            const auto rank = a_actor->GetFactionRank(g_arousalFaction, a_actor->IsPlayerRef());
            if (rank >= 0) {
                return std::clamp(static_cast<float>(rank), 0.0f, 100.0f);
            }
            // The arousal mod has not scanned this actor yet: fall back for now.
        }
        return GetBuiltIn(a_actor);
    }

    void Arousal::OnOwnSceneEnded(RE::Actor* a_actor)
    {
        if (!a_actor) {
            return;
        }
        // Arousal mods handle their own values after SexLab scenes; only the
        // built-in model is reset here.
        auto& e = Touch(a_actor->GetFormID());
        e.value = Settings::Get().arousal.afterScene;
        e.lastHours = NowHours();
    }

    void Arousal::OnWitnessedScene(RE::Actor* a_actor)
    {
        if (!a_actor) {
            return;
        }
        GetBuiltIn(a_actor);  // bring the value up to date first
        auto& e = Touch(a_actor->GetFormID());
        e.value = std::clamp(e.value + Settings::Get().arousal.witnessBoost, 0.0f, 100.0f);
    }

    void Arousal::SetArousalModFaction(RE::TESFaction* a_faction)
    {
        g_arousalFaction = a_faction;
        g_warnedMissingMod = false;
        logger::info("Arousal mod faction: {}", a_faction ? "found" : "not found");
    }

    bool Arousal::ArousalModFound()
    {
        return g_arousalFaction != nullptr;
    }

    void Arousal::Save(SKSE::SerializationInterface* a_intfc)
    {
        const auto count = static_cast<std::uint32_t>(g_entries.size());
        a_intfc->WriteRecordData(count);
        for (auto& [id, entry] : g_entries) {
            a_intfc->WriteRecordData(id);
            a_intfc->WriteRecordData(entry.value);
            a_intfc->WriteRecordData(entry.lastHours);
        }
    }

    void Arousal::Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t)
    {
        if (a_version != 1) {
            return;
        }
        g_entries.clear();
        std::uint32_t count = 0;
        if (!a_intfc->ReadRecordData(count)) {
            return;
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            RE::FormID oldId = 0;
            float value = 0.0f;
            float last = 0.0f;
            if (!a_intfc->ReadRecordData(oldId) || !a_intfc->ReadRecordData(value) || !a_intfc->ReadRecordData(last)) {
                break;
            }
            RE::FormID newId = 0;
            if (a_intfc->ResolveFormID(oldId, newId)) {
                g_entries[newId] = Entry{ value, last };
            }
        }
    }

    void Arousal::Revert()
    {
        g_entries.clear();
    }
}
