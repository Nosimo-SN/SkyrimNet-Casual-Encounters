#include "Relationships.h"

#include "Scanner.h"
#include "SexLabBridge.h"
#include "Settings.h"

namespace SNCasual::Relationships
{
    namespace
    {
        // Sorted actor pair (lower FormID in the high half) -> bond 1..4.
        std::unordered_map<std::uint64_t, std::int8_t> g_bonds;

        constexpr std::int32_t kVanillaWriteCap = 2;  // Confidant: never Ally or Lover

        std::uint64_t Key(RE::FormID a_a, RE::FormID a_b)
        {
            const auto lo = std::min(a_a, a_b);
            const auto hi = std::max(a_a, a_b);
            return (static_cast<std::uint64_t>(lo) << 32) | hi;
        }

        std::int32_t Bond(RE::Actor* a_a, RE::Actor* a_b)
        {
            const auto it = g_bonds.find(Key(a_a->GetFormID(), a_b->GetFormID()));
            return it == g_bonds.end() ? 0 : it->second;
        }

        // Unique base record and a placed (not spawned) reference. Generic NPCs share
        // one base record, so a vanilla rank set on one would apply to all of them.
        bool IsUniqueNpc(RE::Actor* a_actor)
        {
            const auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
            return base && base->IsUnique() && (a_actor->GetFormID() >> 24) != 0xFF;
        }

        bool Qualifies(RE::Actor* a_actor)
        {
            if (!a_actor || a_actor->IsPlayerRef() || SexLab::IsCreature(a_actor)) {
                return false;
            }
            return !Settings::Get().relationships.uniqueOnly || IsUniqueNpc(a_actor);
        }

        // SLEN's ModPlayerLove: harder the closer the pair already is.
        bool Roll(std::int32_t a_rank, std::int32_t a_chance, std::mt19937& a_rng)
        {
            const double falloff = 1.0 - 0.6 * (std::pow(static_cast<double>(a_rank) + 4.0, 0.8) - 4.0);
            const auto chance = static_cast<std::int32_t>(falloff * a_chance);
            std::uniform_int_distribution<std::int32_t> d100(0, 99);
            return d100(a_rng) < chance;
        }

        // Actor.SetRelationshipRank has no CommonLibSSE-NG wrapper; call the native
        // Papyrus method directly (no SNCasual script involved).
        void SetVanillaRank(RE::Actor* a_actor, RE::Actor* a_other, std::int32_t a_rank)
        {
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
            if (!policy) {
                return;
            }
            const auto handle = policy->GetHandleForObject(RE::Actor::FORMTYPE, a_actor);
            if (handle == policy->EmptyHandle()) {
                logger::warn("No script handle for {:08X}; relationship not changed", a_actor->GetFormID());
                return;
            }
            auto* args = RE::MakeFunctionArguments(std::move(a_other), std::move(a_rank));
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;
            if (!vm->DispatchMethodCall(handle, "Actor"sv, "SetRelationshipRank"sv, args, callback)) {
                logger::warn("SetRelationshipRank call failed for {:08X}", a_actor->GetFormID());
            }
        }

        const char* Name(RE::Actor* a_actor)
        {
            const char* name = a_actor ? a_actor->GetDisplayFullName() : nullptr;
            return name && *name ? name : "Someone";
        }

        void PlayerGains(RE::Actor* a_player, const std::vector<RE::Actor*>& a_npcs, std::mt19937& a_rng)
        {
            const auto& r = Settings::Get().relationships;
            if (a_npcs.empty()) {
                return;
            }
            if (r.useSlen && SlenLoaded()) {
                // Exactly ABMM's call; SLEN rolls, queues, sets the rank and shows its own message.
                std::vector<RE::Actor*> npcs = a_npcs;
                std::int32_t chance = r.gainChance;
                std::int32_t amount = 1;
                auto* args = RE::MakeFunctionArguments(std::move(npcs), std::move(chance), std::move(amount));
                RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;
                auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
                if (vm && vm->DispatchStaticCall("SLENUtility"sv, "QueueModPlayerLoveA"sv, args, callback)) {
                    logger::info("Sent {} partner(s) to SLEN for a relationship roll (chance {})", a_npcs.size(), r.gainChance);
                } else {
                    logger::warn("Could not call SLENUtility.QueueModPlayerLoveA");
                }
                return;
            }
            for (auto* npc : a_npcs) {
                if (!IsUniqueNpc(npc)) {
                    continue;  // a shared base record: the rank would spread to every copy
                }
                const auto rank = Scanner::RelationshipRank(npc, a_player);
                if (rank >= 4 || !Roll(rank, r.gainChance, a_rng)) {
                    continue;
                }
                SetVanillaRank(npc, a_player, rank + 1);
                logger::info("{} relationship with the player {} -> {}", Name(npc), rank, rank + 1);
                if (r.showNotifications) {
                    const auto text = std::format("{} {}", Name(npc), rank + 1 >= 4 ? "has fallen for you" : "likes you more");
                    RE::SendHUDMessage::ShowHUDMessage(text.c_str());
                }
            }
        }

        void NpcBonds(const std::vector<RE::Actor*>& a_npcs, std::mt19937& a_rng)
        {
            const auto& r = Settings::Get().relationships;
            for (std::size_t i = 0; i < a_npcs.size(); ++i) {
                for (std::size_t j = i + 1; j < a_npcs.size(); ++j) {
                    auto* a = a_npcs[i];
                    auto* b = a_npcs[j];
                    const auto vanilla = Scanner::RelationshipRank(a, b);
                    if (r.npcBondsWriteVanilla) {
                        const auto cap = std::min(r.npcBondMax, kVanillaWriteCap);
                        // Vanilla writes: unique NPCs only, and never from a hostile rank.
                        if (!IsUniqueNpc(a) || !IsUniqueNpc(b) || vanilla < 0 || vanilla >= cap) {
                            continue;
                        }
                        if (Roll(vanilla, r.gainChance, a_rng)) {
                            SetVanillaRank(a, b, vanilla + 1);
                            logger::info("{} and {}: vanilla rank {} -> {}", Name(a), Name(b), vanilla, vanilla + 1);
                        }
                        continue;
                    }
                    const auto effective = std::min(4, vanilla + Bond(a, b));
                    if (effective >= r.npcBondMax || !Roll(effective, r.gainChance, a_rng)) {
                        continue;
                    }
                    auto& bond = g_bonds[Key(a->GetFormID(), b->GetFormID())];
                    bond = static_cast<std::int8_t>(std::min(4, bond + 1));
                    logger::info("{} and {}: SNCasual bond {} (effective rank {} -> {})", Name(a), Name(b), bond, effective, effective + 1);
                }
            }
        }
    }

    std::int32_t EffectiveRank(RE::Actor* a_a, RE::Actor* a_b)
    {
        const auto vanilla = Scanner::RelationshipRank(a_a, a_b);
        if (!a_a || !a_b || g_bonds.empty()) {
            return vanilla;
        }
        return std::clamp(vanilla + Bond(a_a, a_b), -4, 4);
    }

    void OnSceneEnded(const std::vector<RE::Actor*>& a_actors, std::mt19937& a_rng)
    {
        const auto& r = Settings::Get().relationships;
        if (a_actors.size() < 2 || (!r.playerGainEnabled && !r.npcBondsEnabled)) {
            return;
        }
        RE::Actor* player = nullptr;
        std::vector<RE::Actor*> npcs;
        for (auto* a : a_actors) {
            if (a && a->IsPlayerRef()) {
                player = a;
            } else if (Qualifies(a)) {
                npcs.push_back(a);
            }
        }
        if (player) {
            if (r.playerGainEnabled) {
                PlayerGains(player, npcs, a_rng);
            }
        } else if (r.npcBondsEnabled && npcs.size() >= 2) {
            NpcBonds(npcs, a_rng);
        }
    }

    bool SlenLoaded()
    {
        auto* data = RE::TESDataHandler::GetSingleton();
        return data && data->LookupLoadedModByName("SexLab Eager NPCs.esp"sv) != nullptr;
    }

    std::size_t BondCount() { return g_bonds.size(); }

    void ClearBonds()
    {
        logger::info("Cleared {} SNCasual bond(s)", g_bonds.size());
        g_bonds.clear();
    }

    json BondsJson(std::size_t a_max)
    {
        std::vector<std::pair<std::uint64_t, std::int8_t>> list(g_bonds.begin(), g_bonds.end());
        std::sort(list.begin(), list.end(), [](const auto& x, const auto& y) { return x.second > y.second; });
        json out = json::array();
        for (const auto& [key, bond] : list) {
            if (out.size() >= a_max) {
                break;
            }
            auto* a = RE::TESForm::LookupByID<RE::Actor>(static_cast<RE::FormID>(key >> 32));
            auto* b = RE::TESForm::LookupByID<RE::Actor>(static_cast<RE::FormID>(key & 0xFFFFFFFF));
            out.push_back({ { "a", a ? Name(a) : "?" }, { "b", b ? Name(b) : "?" }, { "bond", bond },
                { "effective", a && b ? EffectiveRank(a, b) : bond } });
        }
        return out;
    }

    void Save(SKSE::SerializationInterface* a_intfc)
    {
        a_intfc->WriteRecordData(static_cast<std::uint32_t>(g_bonds.size()));
        for (const auto& [key, bond] : g_bonds) {
            a_intfc->WriteRecordData(static_cast<RE::FormID>(key >> 32));
            a_intfc->WriteRecordData(static_cast<RE::FormID>(key & 0xFFFFFFFF));
            a_intfc->WriteRecordData(bond);
        }
    }

    void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t)
    {
        g_bonds.clear();
        if (a_version != 1) {
            return;
        }
        std::uint32_t count = 0;
        if (!a_intfc->ReadRecordData(count)) {
            return;
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            RE::FormID oldA = 0;
            RE::FormID oldB = 0;
            std::int8_t bond = 0;
            if (!a_intfc->ReadRecordData(oldA) || !a_intfc->ReadRecordData(oldB) || !a_intfc->ReadRecordData(bond)) {
                break;
            }
            RE::FormID newA = 0;
            RE::FormID newB = 0;
            if (bond > 0 && a_intfc->ResolveFormID(oldA, newA) && a_intfc->ResolveFormID(oldB, newB)) {
                g_bonds[Key(newA, newB)] = static_cast<std::int8_t>(std::min<std::int32_t>(bond, 4));
            }
        }
    }

    void Revert()
    {
        g_bonds.clear();
    }
}
