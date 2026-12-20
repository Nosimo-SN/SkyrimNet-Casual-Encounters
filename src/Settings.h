#pragma once

// All of SNCasual's settings. One instance lives on the game thread (Settings::Get()).
// The Magelight page reads and writes them as JSON; the SKSE co-save stores the
// same JSON, so every save keeps its own settings, like an MCM.
//
// JSON keys are the member names below. Unknown keys are ignored and missing keys
// keep their defaults, so old saves and profiles survive new settings.

namespace SNCasual
{
    enum class Mode : std::int32_t
    {
        kClassic = 0,   // SNCasual starts the SexLab scene (and tells SkyrimNet when it is installed)
        kAIDriven = 1,  // the initiator walks over and speaks; SkyrimNet SexLab decides whether a scene starts
    };

    enum class ArousalSource : std::int32_t
    {
        kAuto = 0,      // the installed arousal mod if found, else built-in
        kBuiltIn = 1,   // SNCasual's own model
        kArousalMod = 2 // SexLab Aroused / OSL Aroused faction rank only
    };

    // When SkyrimNet's speaker selector is held on strict (AI-driven approaches).
    enum class QuietBystanders : std::int32_t
    {
        kOff = 0,
        kFlirty = 1,  // only while the flirty approach is on
        kAll = 2
    };

    enum class NotifyLevel : std::int32_t
    {
        kOff = 0,
        kErrors = 1,
        kAll = 2,
    };

    struct GeneralSettings
    {
        bool enabled{ true };
        std::int32_t mode{ static_cast<std::int32_t>(Mode::kAIDriven) };  // default; runs as Classic without SkyrimNet
        std::int32_t framework{ 0 };  // Classic scenes: 0 SexLab, 1 OStim, 2 Auto (OStim when loaded)  // AI-driven needs SkyrimNet; without it SNCasual runs Classic
        std::int32_t arousalSource{ static_cast<std::int32_t>(ArousalSource::kAuto) };
        float pollingInterval{ 20.0f };   // real seconds (ABMM default)
        float cooldownMinutes{ 15.0f };   // game minutes an actor rests after a scene
        std::int32_t maxActiveScenes{ 3 };  // SNCasual pair and group scenes at once, pending and running, approaches included (1..10)
        std::int32_t maxSoloScenes{ 1 };    // SNCasual solo scenes at once, counted apart from pairs (0..10; 0 = no solos)
        float arrivalDelaySeconds{ 60.0f };  // real seconds after the player enters a new place before anything starts (0 = off)
        bool pauseInCombat{ true };         // start nothing while the player or anyone nearby fights (sneaking never pauses)
        bool timeWindowEnabled{ false };    // only start encounters between these game hours
        float timeWindowStart{ 20.0f };     // 0..24; a window that ends before it starts wraps past midnight
        float timeWindowEnd{ 6.0f };
        float sceneStartDelay{ 45.0f };     // seconds between SNCasual scene starts; 0 = no delay
        float sceneTimeoutMinutes{ 10.0f }; // a scene still "running" after this stops counting toward the max
        std::uint32_t hotkeyOpenSettings{ 0 };  // DirectInput scan code, 0 = unset
        std::uint32_t hotkeyToggleMod{ 0 };     // DirectInput scan code, 0 = unset
    };

    struct ArousalSettings
    {
        float minNpcArousal{ 60.0f };
        float minPlayerArousal{ 70.0f };
        float baseChance{ 10.0f };        // % per eligible actor per poll
        bool drivenCrazy{ true };
        float drivenCrazyChance{ 25.0f }; // %
        float soloCheckInterval{ 60.0f }; // real seconds (ABMM default)
        float desperationMultiplier{ 1.5f };
        float desperationMax{ 10.0f };    // 51 = never solo unless driven crazy
        // Built-in model
        float gainPerGameHour{ 4.0f };
        float witnessBoost{ 15.0f };
        float afterScene{ 0.0f };
    };

    struct ParticipantSettings
    {
        std::int32_t maxParticipants{ 2 };  // 2..5
        float groupChance{ 20.0f };          // % per extra member beyond two
        bool allowPlayer{ false };  // the player joins only when asked to
        bool askPlayerFirst{ true };  // Classic: a Yes/No box before any scene that includes the player
        bool allowFollowers{ true };
        bool followersPlayerOnly{ false };  // followers pair only with the player (and other followers with the player)
        bool allowEnemies{ false };
        bool followersOnly{ false };
        bool includeElders{ false };
        std::int32_t minRelationshipRank{ 0 };  // -4..4
        float relationshipChanceBonus{ 5.0f };  // % added to the base chance per relationship rank above 0
        bool requireLineOfSight{ true };        // partners must see each other
        bool skipQuestBusy{ true };             // skip actors in a scene or on a story-quest AI package
        bool skipBards{ true };                 // inn and court bards (BardSingerFaction)
        bool skipSeverActionsDuty{ true };      // NPCs guarding someone or traveling for SeverActions
        bool includeSeverActionsLeisure{ true };  // walk NPCs off SeverActions' home/relax sandboxes (higher priority)
        bool skipDelegations{ true };           // Political Letters (PoliticalLetters.esp) diplomatic delegations
        std::vector<std::string> skippedQuests{};  // quest editor IDs or "Plugin.esp|0x123456": always skip their actors
    };

    // Relationship gains from finished SNCasual scenes. All off by default.
    struct RelationshipSettings
    {
        // Player scenes: +1 vanilla rank roll for each NPC partner (through SLEN when installed).
        bool playerGainEnabled{ false };
        bool useSlen{ true };  // hand player gains to SexLab Eager NPCs when it is loaded
        std::int32_t gainChance{ 55 };  // % before falloff, 10..100 (ABMM averages ~54)
        bool showNotifications{ true };
        // NPC-only scenes: +1 bond roll for each NPC pair.
        bool npcBondsEnabled{ false };
        bool npcBondsWriteVanilla{ false };  // off: SNCasual keeps bonds in its co-save
        std::int32_t npcBondMax{ 2 };        // 1..4; vanilla writes never pass 2 (Confidant)
        // Only unique, non-spawned NPCs gain (generic NPCs share one base record).
        bool uniqueOnly{ true };
    };

    struct FilterSettings
    {
        bool skipSameSex{ false };
        bool noMultipleMales{ false };
        bool femalesOnly{ false };
        bool futaOnly{ false };
        std::vector<std::string> excludedRaces{
            "GiantRace", "DLC2GhostFrostGiantRace", "DraugrRace", "DraugrMagicRace",
            "WerewolfBeastRace", "DLC2WerebearBeastRace"
        };
        std::vector<std::string> excludedFactions{};  // "Plugin.esp|0x123456"
        bool excludeEssential{ false };
        bool creaturesAllowed{ false };
        float creatureArousal{ 80.0f };
        bool noCreaturesWithMales{ true };
        bool respectMarriage{ true };         // married NPCs pair only with their spouse (vanilla marriages)
        bool respectOrientation{ false };     // SexLab's sexuality stat decides who may pair with whom
        bool orientationExperiment{ false };  // at high desperation an NPC may pair outside their orientation
        // Keyword editor IDs (LocTypeTemple) or "Plugin.esp|0x123456" locations or cells, with an optional "; name".
        std::vector<std::string> locationBlacklist{ "LocTypeTemple", "LocTypeJail" };
    };

    struct LocationSettings
    {
        float scanRadius{ 1024.0f };  // game units around the player (ABMM default)
        bool preferBeds{ true };
        float bedRadius{ 1000.0f };
        bool limitBystanders{ false };
        std::int32_t maxBystanders{ 3 };
        bool skipCities{ false };
        bool skipInns{ false };
        bool skipCastles{ false };  // palaces and Jarls' keeps (LocTypeCastle); temples are on the blacklist by default
        bool pauseNearChildren{ true };  // start nothing while a child is within the scan radius
        // Classic: walk the pair or group to a free bed or a quieter spot before the scene (needs SkyrimNet's walk package).
        bool privatePlaces{ false };
        float privateRadius{ 3000.0f };          // how far to look from the initiator
        float privateFollowerRadius{ 1500.0f };  // with a follower: the spot stays this close to the player (follower frameworks teleport past ~2000)
        float privateWalkTimeout{ 60.0f };       // real seconds; then the scene starts wherever they are
        // Phase 5 (stored now so profiles stay stable)
        bool calmBystanders{ true };
        float calmRadius{ 250.0f };
        float calmDuration{ 180.0f };
    };

    // The SkyrimNet layer. Text placeholders: {initiator}, {partner}, {names}.
    struct AISettings
    {
        bool classicEvents{ true };            // Classic: tell SkyrimNet about each scene SNCasual starts
        std::int32_t maxLlmCallsPerMinute{ 4 };  // AI-driven: prompts SNCasual sends (1..30)
        std::int32_t quietBystanders{ static_cast<std::int32_t>(QuietBystanders::kOff) };  // hold SkyrimNet's speaker selector on strict while they talk
        std::int32_t maxApproaches{ 1 };       // AI-driven: approaches in progress at once (walk + talk, until scene/no/timeout)
        float approachTimeout{ 45.0f };        // real seconds to reach the partner
        float arrivalDistance{ 200.0f };       // game units that count as "arrived"
        float watchSeconds{ 180.0f };          // real seconds to wait for a scene after the prompt; nudgeText goes out halfway
        float retryHoldSeconds{ 60.0f };
        std::string groupAwarenessText{ "{initiator} notices how aroused {partner} and {others} are, and is just as aroused." };
        std::string groupPromptText{ "{initiator} draws {partner} and {others} close, unable to hide their desire for both of them." };       // real seconds to wait for SkyrimNet to go quiet before a second prompt
        float declineCooldownMinutes{ 15.0f };  // game minutes the one who said no rests (both rest after other failures)
        // Rejection-driven desperation (AI-driven only; Classic keeps the timer-based kind).
        std::int32_t desperationMax{ 3 };       // rejections that send the initiator solo (1..10)
        float chancePerLevel{ 10.0f };          // % added to the initiator's chance per level
        float pairBarHours{ 2.0f };             // game hours a pair that said no stays apart
        bool desperateLessPicky{ true };        // one level short of max: minimum relationship rank - 1
        float desperationDecayHours{ 4.0f };    // game hours per level lost (4 h = ~12 real minutes at timescale 20)
        std::string soloText{ "{initiator} could not find anyone willing, and takes care of their own needs." };
        std::string soloRejectedText{ "{initiator}, turned down one too many times, takes care of their own needs." };
        std::string classicText{ "{names} give in to their desire for each other." };
        std::string awarenessText{ "{initiator} notices how aroused {partner} is, and is just as aroused." };
        std::string promptText{ "{initiator} walks up to {partner}, unable to hide their desire." };
        bool nudgeSpeaks{ false };   // true: the nudge is narration (the initiator speaks); false: a quiet event both learn
        std::string nudgeText{ "{partner} seems to be losing interest. If {initiator} wants this, now is the time to make a move." };  // halfway through the wait; empty = no nudge
        // Flirty approach (optional): a longer wait that opens with small talk and warms up in two pushes.
        // In a group, {partner} in these texts stands for the partner and the others.
        bool flirtyApproach{ false };
        float flirtyWatchSeconds{ 240.0f };    // replaces watchSeconds while flirty is on
        std::string flirtyAwarenessText{ "{initiator} is drawn to {partner} and would like to get to know them better." };
        std::string flirtyOpenText{ "{initiator} walks up to {partner} and strikes up a friendly conversation." };
        std::string flirtyEarlyText{ "{initiator} lets the conversation turn flirtatious: a compliment, a lingering look, a little teasing." };  // a quarter through the wait
        bool flirtyEarlySpeaks{ true };
        std::string flirtyLateText{ "{initiator} makes their interest in {partner} plain and propositions them." };  // three quarters through
        bool flirtyLateSpeaks{ true };
        // A SkyrimNet action (GoSomewherePrivate) the pair may pick mid-conversation: they walk to a quieter spot,
        // and on arrival the one who picked it speaks with privateArrivalText as the cue.
        bool privateAction{ true };
        std::string privateLeaveText{ "{initiator} is leading {partner} away to somewhere private. They are still walking and not alone yet; anything intimate waits until they get there." };  // context when they set off; empty sends nothing
        std::string privateArrivalText{ "{initiator} and {partner} have reached a quiet spot away from everyone else. They have stopped walking and are finally alone together: whatever they wanted privacy for can begin now, if they both still want it." };
    };

    struct EffectSettings
    {
        bool sexlabVoiceForSolo{ true };
        std::int32_t notifications{ static_cast<std::int32_t>(NotifyLevel::kErrors) };
        bool sceneToasts{ true };     // Magelight popup when SNCasual starts a scene
        float toastSeconds{ 5.0f };
        float popupX{ 50.0f };  // popup card's top-centre, % of screen width
        float popupY{ 14.0f };  // and % of screen height (default: top centre, below the compass)
    };

    struct DebugSettings
    {
        std::int32_t logLevel{ 2 };  // spdlog level: 0 trace, 1 debug, 2 info, 3 warn, 4 error, 6 off
    };

    struct SettingsData
    {
        std::int32_t schema{ 1 };
        GeneralSettings general{};
        ArousalSettings arousal{};
        ParticipantSettings participants{};
        RelationshipSettings relationships{};
        FilterSettings filters{};
        LocationSettings location{};
        AISettings ai{};
        EffectSettings effects{};
        DebugSettings debug{};
    };

    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(GeneralSettings, enabled, mode, framework, arousalSource, pollingInterval, cooldownMinutes, maxActiveScenes, maxSoloScenes, arrivalDelaySeconds, pauseInCombat, timeWindowEnabled, timeWindowStart, timeWindowEnd, sceneStartDelay, sceneTimeoutMinutes, hotkeyOpenSettings, hotkeyToggleMod)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(ArousalSettings, minNpcArousal, minPlayerArousal, baseChance, drivenCrazy, drivenCrazyChance, soloCheckInterval, desperationMultiplier, desperationMax, gainPerGameHour, witnessBoost, afterScene)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(ParticipantSettings, maxParticipants, groupChance, allowPlayer, askPlayerFirst, allowFollowers, followersPlayerOnly, allowEnemies, followersOnly, includeElders, minRelationshipRank, relationshipChanceBonus, requireLineOfSight, skipQuestBusy, skipBards, skipSeverActionsDuty, includeSeverActionsLeisure, skipDelegations, skippedQuests)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(RelationshipSettings, playerGainEnabled, useSlen, gainChance, showNotifications, npcBondsEnabled, npcBondsWriteVanilla, npcBondMax, uniqueOnly)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(FilterSettings, skipSameSex, noMultipleMales, femalesOnly, futaOnly, excludedRaces, excludedFactions, excludeEssential, creaturesAllowed, creatureArousal, noCreaturesWithMales, respectMarriage, respectOrientation, orientationExperiment, locationBlacklist)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(LocationSettings, scanRadius, preferBeds, bedRadius, limitBystanders, maxBystanders, skipCities, skipInns, skipCastles, pauseNearChildren, privatePlaces, privateRadius, privateFollowerRadius, privateWalkTimeout, calmBystanders, calmRadius, calmDuration)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(AISettings, classicEvents, maxLlmCallsPerMinute, maxApproaches, quietBystanders, approachTimeout, arrivalDistance, watchSeconds, retryHoldSeconds, groupAwarenessText, groupPromptText, nudgeSpeaks, nudgeText, flirtyApproach, flirtyWatchSeconds, flirtyAwarenessText, flirtyOpenText, flirtyEarlyText, flirtyEarlySpeaks, flirtyLateText, flirtyLateSpeaks, privateAction, privateLeaveText, privateArrivalText, declineCooldownMinutes, desperationMax, chancePerLevel, pairBarHours, desperateLessPicky, desperationDecayHours, classicText, soloText, soloRejectedText, awarenessText, promptText)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(EffectSettings, sexlabVoiceForSolo, notifications, sceneToasts, toastSeconds, popupX, popupY)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(DebugSettings, logLevel)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(SettingsData, schema, general, arousal, participants, relationships, filters, location, ai, effects, debug)

    class Settings
    {
    public:
        // Game thread only.
        static SettingsData& Get();

        static void ResetToDefaults();

        // Parses, clamps and replaces the live settings. Returns false (and leaves
        // the live settings untouched) if the text is not a JSON object.
        static bool ApplyJson(const json& a_json, std::string& a_error);

        static json ToJson();

        // Clamp every value into its documented range.
        static void Clamp(SettingsData& a_data);

        // Push side effects (log level) after a change.
        static void OnChanged();
    };
}
