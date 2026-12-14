#include "Rules.h"

#include "Settings.h"

namespace SNCasual::Rules
{
    namespace
    {
        constexpr auto kExcludeKeyword = "SNCasual_Exclude"sv;
        constexpr auto kOldExcludeKeyword = "SNCE_Exclude"sv;  // the name before the rename, still honoured
        constexpr RE::FormID kSpouseAssociation = 0x0142CA;    // Skyrim.esm Spouse (ASTP)
        constexpr RE::FormID kPlayerMarriedFaction = 0x0C6472;  // Skyrim.esm PlayerMarriedFaction
        constexpr auto kSexualityFresh = 10min;  // re-read a stat after this long
        constexpr auto kRequestHold = 30s;       // do not ask again for an actor sooner than this

        std::unordered_set<RE::FormID> g_excluded;

        struct SexualityEntry
        {
            std::int32_t value{ -1 };
            std::chrono::steady_clock::time_point readAt{};
            std::chrono::steady_clock::time_point askedAt{};
        };
        std::unordered_map<RE::FormID, SexualityEntry> g_sexuality;

        RE::TESFaction* PlayerMarried()
        {
            static RE::TESFaction* faction = nullptr;
            if (!faction) {
                if (auto* dh = RE::TESDataHandler::GetSingleton()) {
                    faction = dh->LookupForm<RE::TESFaction>(kPlayerMarriedFaction, "Skyrim.esm"sv);
                }
            }
            return faction;
        }

        // Base NPCs a_npc is married to through vanilla Spouse relationships.
        void SpousesOf(RE::TESNPC* a_npc, std::vector<RE::TESNPC*>& a_out)
        {
            if (!a_npc || !a_npc->relationships) {
                return;
            }
            for (auto* rel : *a_npc->relationships) {
                if (!rel || !rel->assocType || rel->assocType->GetFormID() != kSpouseAssociation) {
                    continue;
                }
                auto* other = rel->npc1 == a_npc ? rel->npc2 : rel->npc1;
                if (other && other != a_npc) {
                    a_out.push_back(other);
                }
            }
        }

        RE::TESNPC* BaseOf(RE::Actor* a_actor)
        {
            return a_actor ? a_actor->GetActorBase() : nullptr;
        }

        // "Plugin.esp|0x123456" -> form, or nullptr.
        RE::TESForm* ResolveRef(std::string_view a_ref)
        {
            const auto bar = a_ref.find('|');
            if (bar == std::string_view::npos) {
                return nullptr;
            }
            RE::FormID localId = 0;
            try {
                localId = static_cast<RE::FormID>(std::stoul(std::string(a_ref.substr(bar + 1)), nullptr, 16));
            } catch (...) {
                return nullptr;
            }
            auto* data = RE::TESDataHandler::GetSingleton();
            return data ? data->LookupForm(localId, a_ref.substr(0, bar)) : nullptr;
        }

        std::string_view Trim(std::string_view a_text)
        {
            const auto first = a_text.find_first_not_of(" \t");
            if (first == std::string_view::npos) {
                return {};
            }
            const auto last = a_text.find_last_not_of(" \t");
            return a_text.substr(first, last - first + 1);
        }

        std::string RefOf(const RE::TESForm* a_form)
        {
            const auto* file = a_form ? a_form->GetFile(0) : nullptr;
            if (!file) {
                return {};
            }
            return fmt::format("{}|0x{:06X}", file->GetFilename(), a_form->GetLocalFormID());
        }
    }

    void SetExcluded(RE::Actor* a_actor, bool a_excluded)
    {
        if (!a_actor) {
            return;
        }
        const char* name = a_actor->GetDisplayFullName();
        if (a_excluded) {
            g_excluded.insert(a_actor->GetFormID());
        } else {
            g_excluded.erase(a_actor->GetFormID());
        }
        logger::info("{} {} by another mod (SNCasual_Native.SetExcluded)", name ? name : "?", a_excluded ? "excluded" : "no longer excluded");
    }

    bool IsExcluded(RE::Actor* a_actor)
    {
        return a_actor && (g_excluded.contains(a_actor->GetFormID()) || a_actor->HasKeywordString(kExcludeKeyword) ||
                              a_actor->HasKeywordString(kOldExcludeKeyword));
    }

    std::size_t ExcludedCount()
    {
        return g_excluded.size();
    }

    bool IsMarried(RE::Actor* a_actor)
    {
        if (!a_actor || a_actor->IsPlayerRef()) {
            return false;
        }
        if (auto* f = PlayerMarried(); f && a_actor->IsInFaction(f)) {
            return true;
        }
        std::vector<RE::TESNPC*> spouses;
        SpousesOf(BaseOf(a_actor), spouses);
        return !spouses.empty();
    }

    bool AreSpouses(RE::Actor* a_a, RE::Actor* a_b)
    {
        if (!a_a || !a_b) {
            return false;
        }
        if (a_a->IsPlayerRef() || a_b->IsPlayerRef()) {
            auto* npc = a_a->IsPlayerRef() ? a_b : a_a;
            auto* f = PlayerMarried();
            return f && npc->IsInFaction(f);
        }
        std::vector<RE::TESNPC*> spouses;
        SpousesOf(BaseOf(a_a), spouses);
        return std::ranges::find(spouses, BaseOf(a_b)) != spouses.end();
    }

    std::int32_t Sexuality(RE::FormID a_id)
    {
        const auto it = g_sexuality.find(a_id);
        if (it == g_sexuality.end() || it->second.value < 0) {
            return -1;
        }
        return it->second.value;
    }

    void SetSexuality(RE::Actor* a_actor, std::int32_t a_value)
    {
        if (!a_actor) {
            return;
        }
        auto& e = g_sexuality[a_actor->GetFormID()];
        e.value = std::clamp(a_value, 1, 100);
        e.readAt = std::chrono::steady_clock::now();
        logger::trace("Sexuality of {}: {}", a_actor->GetDisplayFullName(), e.value);
    }

    void RequestSexuality(const std::vector<RE::Actor*>& a_actors)
    {
        const auto now = std::chrono::steady_clock::now();
        std::vector<RE::Actor*> ask;
        for (auto* a : a_actors) {
            if (!a) {
                continue;
            }
            auto& e = g_sexuality[a->GetFormID()];
            const bool fresh = e.value >= 0 && now - e.readAt < kSexualityFresh;
            const bool asked = now - e.askedAt < kRequestHold;
            if (!fresh && !asked) {
                e.askedAt = now;
                ask.push_back(a);
            }
        }
        if (ask.empty()) {
            return;
        }
        if (g_sexuality.size() > 512) {  // keep the cache small: drop entries not read lately
            std::erase_if(g_sexuality, [&](const auto& kv) { return now - kv.second.readAt > kSexualityFresh && now - kv.second.askedAt > kRequestHold; });
        }
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        if (!vm) {
            return;
        }
        logger::debug("Asking SexLab for the sexuality of {} actor(s)", ask.size());
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;
        if (!vm->DispatchStaticCall("SNCasual_SexLab"sv, "ReportSexuality"sv, RE::MakeFunctionArguments(std::move(ask)), callback)) {
            logger::error("Could not call SNCasual_SexLab.ReportSexuality (is SNCasual_SexLab.pex up to date?)");
        }
    }

    bool OrientationAllows(SLGender a_self, std::int32_t a_sexuality, SLGender a_partnerGender)
    {
        if (a_sexuality < 0) {
            return false;  // unknown: wait for SexLab's answer
        }
        const bool selfMale = SexLab::IsMaleLike(a_self);
        const bool partnerMale = SexLab::IsMaleLike(a_partnerGender);
        // SexLab's own bands: 65 and up straight, 35 and below gay, bisexual between.
        if (a_sexuality >= 65) {
            return selfMale != partnerMale;
        }
        if (a_sexuality <= 35) {
            return selfMale == partnerMale;
        }
        return true;
    }

    std::string BlacklistedAt(RE::Actor* a_actor)
    {
        const auto& list = Settings::Get().filters.locationBlacklist;
        if (!a_actor || list.empty()) {
            return {};
        }
        auto* cell = a_actor->GetParentCell();
        for (const auto& raw : list) {
            const auto entry = Trim(std::string_view(raw).substr(0, raw.find(';')));
            if (entry.empty()) {
                continue;
            }
            if (entry.find('|') != std::string_view::npos) {
                auto* form = ResolveRef(entry);
                if (!form) {
                    continue;
                }
                if (cell && form == cell) {
                    return raw;
                }
                for (auto* loc = a_actor->GetCurrentLocation(); loc; loc = loc->parentLoc) {
                    if (loc == form) {
                        return raw;
                    }
                }
                continue;
            }
            // A keyword editor ID on the location or any location it sits in (an inn inside a city counts for both).
            int depth = 0;
            for (auto* loc = a_actor->GetCurrentLocation(); loc && depth < 8; loc = loc->parentLoc, ++depth) {
                if (loc->HasKeywordString(entry)) {
                    return raw;
                }
            }
        }
        return {};
    }

    std::string CurrentLocationEntry()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return {};
        }
        const RE::TESForm* form = player->GetCurrentLocation();
        const char* name = nullptr;
        if (auto* loc = player->GetCurrentLocation()) {
            name = loc->GetFullName();
        }
        if (!form) {
            auto* cell = player->GetParentCell();
            form = cell;
            name = cell ? cell->GetFullName() : nullptr;
        }
        auto ref = RefOf(form);
        if (ref.empty()) {
            return {};
        }
        if (name && *name) {
            ref += " ; ";
            ref += name;
        }
        return ref;
    }

    void Save(SKSE::SerializationInterface* a_intfc)
    {
        a_intfc->WriteRecordData(static_cast<std::uint32_t>(g_excluded.size()));
        for (auto id : g_excluded) {
            a_intfc->WriteRecordData(id);
        }
    }

    void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version)
    {
        g_excluded.clear();
        std::uint32_t count = 0;
        if (a_version != 1 || !a_intfc->ReadRecordData(count)) {
            return;
        }
        for (std::uint32_t i = 0; i < count && i < 4096; ++i) {
            RE::FormID id = 0;
            if (!a_intfc->ReadRecordData(id)) {
                return;
            }
            if (RE::FormID resolved = 0; a_intfc->ResolveFormID(id, resolved)) {
                g_excluded.insert(resolved);
            }
        }
    }

    void Revert()
    {
        g_excluded.clear();
        g_sexuality.clear();
    }
}
