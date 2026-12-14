#include "Persistence.h"

#include "Arousal.h"
#include "Core.h"
#include "Profiles.h"
#include "Relationships.h"
#include "Rules.h"
#include "Settings.h"

namespace SNCasual::Persistence
{
    namespace
    {
        constexpr std::uint32_t kUniqueID = 'SNCE';  // unchanged since the rename to SNCasual, so existing saves keep their data
        constexpr std::uint32_t kSettings = 'SETT';
        constexpr std::uint32_t kArousal = 'AROU';
        constexpr std::uint32_t kCooldowns = 'COOL';
        constexpr std::uint32_t kBonds = 'BOND';
        constexpr std::uint32_t kWalks = 'WALK';  // approaches in flight at save time
        constexpr std::uint32_t kRejections = 'REJC';  // AI-driven desperation and barred pairs
        constexpr std::uint32_t kExclusions = 'EXCL';  // actors other mods excluded (SNCasual_Native.SetExcluded)
        constexpr std::uint32_t kVersion = 1;

        void OnSave(SKSE::SerializationInterface* a_intfc)
        {
            if (a_intfc->OpenRecord(kSettings, kVersion)) {
                const auto text = Settings::ToJson().dump();
                a_intfc->WriteRecordData(static_cast<std::uint32_t>(text.size()));
                a_intfc->WriteRecordData(text.data(), static_cast<std::uint32_t>(text.size()));
            }
            if (a_intfc->OpenRecord(kArousal, kVersion)) {
                Arousal::Save(a_intfc);
            }
            if (a_intfc->OpenRecord(kCooldowns, kVersion)) {
                Core::Get().Save(a_intfc);
            }
            if (a_intfc->OpenRecord(kBonds, kVersion)) {
                Relationships::Save(a_intfc);
            }
            if (a_intfc->OpenRecord(kWalks, kVersion)) {
                Core::Get().SaveWalks(a_intfc);
            }
            if (a_intfc->OpenRecord(kRejections, kVersion)) {
                Core::Get().SaveRejections(a_intfc);
            }
            if (a_intfc->OpenRecord(kExclusions, kVersion)) {
                Rules::Save(a_intfc);
            }
        }

        void LoadSettings(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version)
        {
            if (a_version != kVersion) {
                return;
            }
            std::uint32_t size = 0;
            if (!a_intfc->ReadRecordData(size) || size > 1u << 20) {
                return;
            }
            std::string text(size, '\0');
            if (a_intfc->ReadRecordData(text.data(), size) != size) {
                return;
            }
            const auto data = json::parse(text, nullptr, false);
            std::string error;
            if (data.is_discarded() || !Settings::ApplyJson(data, error)) {
                logger::warn("Saved settings could not be read ({}); using defaults", error);
            } else {
                logger::info("Applied the settings stored in this save (allowPlayer={})", Settings::Get().participants.allowPlayer);
            }
        }

        void OnLoad(SKSE::SerializationInterface* a_intfc)
        {
            std::uint32_t type = 0;
            std::uint32_t version = 0;
            std::uint32_t length = 0;
            while (a_intfc->GetNextRecordInfo(type, version, length)) {
                switch (type) {
                case kSettings:
                    LoadSettings(a_intfc, version);
                    break;
                case kArousal:
                    Arousal::Load(a_intfc, version, length);
                    break;
                case kCooldowns:
                    Core::Get().Load(a_intfc, version, length);
                    break;
                case kBonds:
                    Relationships::Load(a_intfc, version, length);
                    break;
                case kWalks:
                    Core::Get().LoadWalks(a_intfc, version);
                    break;
                case kExclusions:
                    Rules::Load(a_intfc, version);
                    break;
                case kRejections:
                    Core::Get().LoadRejections(a_intfc, version);
                    break;
                default:
                    logger::warn("Unknown co-save record {:08X}", type);
                    break;
                }
            }
        }

        // Runs before every load and on New Game: start from defaults (or the
        // Default profile); a loaded save then overwrites them with its own.
        void OnRevert(SKSE::SerializationInterface*)
        {
            Settings::ResetToDefaults();
            Profiles::ApplyDefaultIfPresent();
            logger::info("Settings reset for load/new game (allowPlayer={}); a save's own settings replace these", Settings::Get().participants.allowPlayer);
            Arousal::Revert();
            Core::Get().Revert();
            Relationships::Revert();
            Rules::Revert();
        }
    }

    void Register()
    {
        auto* serde = SKSE::GetSerializationInterface();
        serde->SetUniqueID(kUniqueID);
        serde->SetSaveCallback(OnSave);
        serde->SetLoadCallback(OnLoad);
        serde->SetRevertCallback(OnRevert);
    }
}
