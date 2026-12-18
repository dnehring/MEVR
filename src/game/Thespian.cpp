// SPDX-License-Identifier: MIT
#include "game/Thespian.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/voice/ScriptMatch.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/Thespian.hpp"
#include "core/vr/Voice.hpp"
#include "core/ik/Rigid.hpp"
#include "engine/SettingsFile.hpp"
#include "engine/GameAdapter.hpp"
#include "engine/Skeleton.hpp"
#include "engine/VoicePlace.hpp"
#include "game/ConversationWorld.hpp"
#if !defined(MEVR_GAME_LE1)
#include "game/SequelConversationWorld.hpp"
#endif
#include "game/Player.hpp"
#include "game/SquadContext.hpp"
#include "game/ViewAnchor.hpp"
#if defined(MEVR_GAME_LE3)
#include "game/GuiBackend.hpp"
#endif
#include "ue3/Handles.hpp"
#include "ue3/Memory.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <algorithm>
#include <cstdint>
#include <format>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace mevr::game::thespian {

namespace {

namespace sm = mevr::voice::script_match;
namespace vp = engine::voice_place;
namespace th = vr::thespian;
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
constexpr auto kDialogueReach = ue3::kEveryGame;
// A spoken reply's own line skipped as ME1's (lane BETA13, research/95 section 3): SkipNode once Shepard's line has started is
// the player's own skip on ME2 and ME3 too (the wheel handler's skip command, BioSFHandler_Conversation.HandleEvent case 1 on ME2,
// its SkipNode on ME3), which stops the line's Wwise event. There is no mute before it on the sequels (ME1's ISACT voice place
// isn't their audio): the line's first tick or two may be heard.
constexpr bool kSkipSpokenReply = true;
#else
constexpr auto kDialogueReach = ue3::Reach::Modules;
constexpr bool kSkipSpokenReply = true;
#endif

// EReplyCategory and EConvGUIStyles values the wheel handler's script tests (research/70 section 8 step 1).
constexpr int kCategoryInvestigate = 5;
constexpr int kStyleIllegal = 4;  // a reply the player can't take (a charm or intimidate without the skill): the game refuses it
constexpr int kMaxCards = 32;

// The live conversation's replies. Every Get* function takes a position in m_lstCurrentReplyIndices.
// TArray<int>: places in the current entry's ReplyListNew (seen in the game 2026-11-13: the hearing's wheel #10 lists 0, 1, 2
// where its replies are 12, 11, 12), whose nIndex is the reply's index in m_ReplyList.
#if defined(MEVR_GAME_LE3)
constexpr char kLiveClass[] = "SFXGame.BioConversationController";
ue3::FieldRef gCurrentReplies{kLiveClass, "m_aCurrentReplyIndices", kDialogueReach};
ue3::FieldRef gConversationData{kLiveClass, "m_pConvData", kDialogueReach};
ue3::FieldRef gSubtitle{kLiveClass, "m_sCurrentSubTitle", kDialogueReach};
#else
constexpr char kLiveClass[] = "SFXGame.BioConversation";
ue3::FieldRef gCurrentReplies{kLiveClass, "m_lstCurrentReplyIndices", kDialogueReach};
#endif
ue3::FieldRef gReplyList{"SFXGame.BioConversation", "m_ReplyList", kDialogueReach};
ue3::FieldRef gEntryList{"SFXGame.BioConversation", "m_EntryList", kDialogueReach};
ue3::FieldRef gEntryReplies{gEntryList, "ReplyListNew"};
ue3::FieldRef gEntryReplyIndex{gEntryReplies, "nIndex"};
ue3::FieldRef gReplyUnskippable{gReplyList, "bUnskippable"};
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
ue3::FieldRef gReplyTextRef{gReplyList, "srText"};
#endif
#if defined(MEVR_GAME_LE3)
ue3::FunctionRef gLocalizeReply{"SFXGame.SFXGUIMovie.GetUIString", kDialogueReach};
#elif defined(MEVR_GAME_LE2)
// ME2's GetReplyText answers an empty string (no script of ME2's calls it; the owner's prologue, 2026-11-26: every wheel stood
// down as "a menu, every reply a label only"). Shepard's line is the reply node's srText, as text through the game info's
// GetSimpleString (game/Le2Squad.hpp's route for names).
ue3::FunctionRef gSimpleString{"SFXGame.SFXGame.GetSimpleString", kDialogueReach};  // static (stringref StrRef, bool bParse) -> string
ue3::FieldRef gWorldGame{"Engine.WorldInfo", "Game", kDialogueReach};
#endif
ue3::FunctionRef gGetReplyText{"SFXGame.BioConversation.GetReplyText", kDialogueReach};                  // (int nIndex, bool bParse) -> string
#if defined(MEVR_GAME_LE3)
ue3::FunctionRef gGetReplyParaphrase{"SFXGame.BioConversationController.GetReplyParaphraseText", kDialogueReach};  // (int nIndex) -> string
#else
ue3::FunctionRef gGetReplyParaphrase{"SFXGame.BioConversation.GetReplyParaphraseText", kDialogueReach};  // (int nIndex) -> string
#endif
#if defined(MEVR_GAME_LE3)
ue3::FunctionRef gGetReplyCategory{"SFXGame.BioConversationController.GetReplyCategory", kDialogueReach};          // (int nIndex) -> int
#else
ue3::FunctionRef gGetReplyCategory{"SFXGame.BioConversation.GetReplyCategory", kDialogueReach};          // (int nIndex) -> int
#endif
#if defined(MEVR_GAME_LE3)
ue3::FunctionRef gGetReplyGuiStyle{"SFXGame.BioConversationController.GetReplyGUIStyle", kDialogueReach};          // (int nIndex) -> byte
#else
ue3::FunctionRef gGetReplyGuiStyle{"SFXGame.BioConversation.GetReplyGUIStyle", kDialogueReach};          // (int nIndex) -> byte
#endif
#if defined(MEVR_GAME_LE3)
ue3::FunctionRef gQueueReply{"SFXGame.BioConversationController.QueueReply", kDialogueReach};                      // (int nReply) -> bool: what a wheel pick ends in
#else
ue3::FunctionRef gQueueReply{"SFXGame.BioConversation.QueueReply", kDialogueReach};                      // (int nReply) -> bool: what a wheel pick ends in
#endif
#if defined(MEVR_GAME_LE3)
ue3::FunctionRef gSkipNode{"SFXGame.BioConversationController.SkipNode", kDialogueReach};                          // () -> bool: the player's skip of the current line
#else
ue3::FunctionRef gSkipNode{"SFXGame.BioConversation.SkipNode", kDialogueReach};                          // () -> bool: the player's skip of the current line
#endif
ue3::FunctionRef gEndCurrentConversation{"SFXGame.BioWorldInfo.EndCurrentConversation", kDialogueReach}; // what the handler calls when QueueReply fails
ue3::FunctionRef gGetEntryText{"SFXGame.BioConversation.GetEntryText", kDialogueReach};                  // (optional bool bParse) -> string: the other person's line
// The conversation's state, for the skip and the trace after a commit.
ue3::FieldRef gSpeaker{kLiveClass, "m_pSpeaker", kDialogueReach};
#if defined(MEVR_GAME_LE3)
ue3::FieldRef gConvPlayer{kLiveClass, "m_pPlayer", kDialogueReach};
#else
ue3::FieldRef gConvPlayer{kLiveClass, "m_pConversationPlayer", kDialogueReach};
#endif
ue3::FieldRef gCurrentEntry{kLiveClass, "m_nCurrentEntry", kDialogueReach};
ue3::FieldRef gSelectedReply{kLiveClass, "m_nSelectedReply", kDialogueReach};
ue3::FieldRef gDelayedReply{kLiveClass, "m_nDelayedReplyChoice", kDialogueReach};
#if defined(MEVR_GAME_LE3)
ue3::FieldRef gRemainingVo{kLiveClass, "m_fRemainingVOAudioLength", kDialogueReach};
#else
ue3::FieldRef gRemainingVo{kLiveClass, "m_fRemainingVOLength", kDialogueReach};
#endif
ue3::FieldRef gShowRepliesOffset{kLiveClass, "m_fShowRepliesOffset", kDialogueReach};
// The wheel's handler.
ue3::FieldRef gDisplayingWheel{"SFXGame.BioSFHandler_Conversation", "m_bDisplayingWheel", kDialogueReach};
ue3::FieldRef gInvestigateShown{"SFXGame.BioSFHandler_Conversation", "m_bDisplayInvestigateSubMenu", kDialogueReach};
ue3::FieldRef gActorWorldInfo{"Engine.Actor", "WorldInfo", kDialogueReach};
// The game's wheel hidden while the panel stands (2026-11-13, the owner: "hide the game's dialogue display"): the wheel is the
// conversation movie's Flash; the handler shows it with UpdateConversationOptions (its setConversationOptions) when replies
// are needed and hides it with the movie's HideWheel when they no longer are. m_bDisplayingWheel is never touched, so the
// handler goes on as if the wheel were up, takes the stick as ever and hides it itself after a pick.
ue3::FieldRef gHandlerPanel{"Engine.BioSFHandler", "oPanel", kDialogueReach};
ue3::FunctionRef gInvokeMethod{"Engine.BioSFPanel.InvokeMethod", kDialogueReach};                                    // (string sMethodName)
ue3::FunctionRef gUpdateOptions{"SFXGame.BioSFHandler_Conversation.UpdateConversationOptions", kDialogueReach};     // (BioConversation oConversation)
// `mevr thespian stick`: the wheel's own pick of a card's slot, for the plot comparison (research/70 step 2, (j)).
#if !defined(MEVR_GAME_LE2) && !defined(MEVR_GAME_LE3)
ue3::FieldRef gReplyLocations{"SFXGame.BioSFHandler_Conversation", "m_aReplyLocations", kDialogueReach};  // int[6]: the category at each wheel location
ue3::FieldRef gSlotsUsed{"SFXGame.BioSFHandler_Conversation", "m_bSlotsUsed", kDialogueReach};            // byte[6]
#else
ue3::FieldRef gSlotsUsed{"SFXGame.BioSFHandler_Conversation", "m_nSlotsUsed", kDialogueReach};
#endif
ue3::FunctionRef gSelectEntry{"SFXGame.BioSFHandler_Conversation.SelectConversationEntry", kDialogueReach};  // (byte nWheelLocation) -> bool

ue3::Object* LiveConversation() {
#if defined(MEVR_GAME_LE3)
    static ue3::FieldRef managerField{"SFXGame.BioWorldInfo", "m_pConversationManager", kDialogueReach};
    static ue3::FunctionRef getFull{"SFXGame.BioConversationManager.GetFullConversation", kDialogueReach};
    static ue3::FieldRef ended{kLiveClass, "m_bConversationEnded", kDialogueReach};
    static ue3::ClassRef liveClass{kLiveClass, kDialogueReach};
    auto* const controller = player::Controller();
    if (controller == nullptr || !engine::adapter::IsConversationMode(player::GameMode(controller).value_or(255))) return nullptr;
    auto* const world = gActorWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr);
    auto* const manager = world && ue3::runtime::IsAlive(world) ? managerField.Read<ue3::Object*>(world).value_or(nullptr) : nullptr;
    auto* const function = getFull.Get();
    if (!manager || !ue3::runtime::IsAlive(manager) || !function) return nullptr;
    ue3::Params params(ue3::runtime::Get(), function);
    if (!params.Valid() || !ue3::runtime::Call(manager, function, params)) return nullptr;
    auto* const conversation = params.Return<ue3::Object*>().value_or(nullptr);
    return conversation && ue3::runtime::IsAlive(conversation) && ue3::IsA(conversation, liveClass) &&
        !ended.ReadBool(conversation).value_or(true) ? conversation : nullptr;
#elif defined(MEVR_GAME_LE2)
    static ue3::FieldRef current{"SFXGame.BioWorldInfo", "m_oCurrentConversation", ue3::kEveryGame};
    auto* const controller = player::Controller();
    if (controller == nullptr || !engine::adapter::IsConversationMode(player::GameMode(controller).value_or(255))) return nullptr;
    auto* const world = gActorWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr);
    auto* const conversation = world != nullptr && ue3::runtime::IsAlive(world) ? current.Read<ue3::Object*>(world).value_or(nullptr) : nullptr;
    return conversation != nullptr && ue3::runtime::IsAlive(conversation) ? conversation : nullptr;
#else
    return conversation_world::LiveConversation();
#endif
}

ue3::Object* LiveWheelHandler() {
#if defined(MEVR_GAME_LE3)
    static ue3::FunctionRef getHandler{"SFXGame.SFXGUIInteraction.GetConversationHandler", kDialogueReach};
    static ue3::ClassRef handlerClass{"SFXGame.BioSFHandler_Conversation", kDialogueReach};
    auto* const controller = player::Controller();
    auto* const manager = gui_backend::Manager();
    auto* const function = getHandler.Get();
    if (!controller || !manager || !function || !LiveConversation()) return nullptr;
    ue3::Params params(ue3::runtime::Get(), function);
    if (!params.Valid() || !params.Set("oPlayerController", controller) || !ue3::runtime::Call(manager, function, params)) return nullptr;
    auto* const handler = params.Return<ue3::Object*>().value_or(nullptr);
    return handler && ue3::runtime::IsAlive(handler) && ue3::IsA(handler, handlerClass) ? handler : nullptr;
#elif defined(MEVR_GAME_LE2)
    static ue3::FieldRef managerField{"Engine.PlayerController", "m_oCachedScaleFormManager", ue3::kEveryGame};
    static ue3::FunctionRef getHandler{"SFXGame.MassEffectGuiManager.GetConversationHandler", ue3::kEveryGame};
    auto* const controller = player::Controller();
    if (controller == nullptr || LiveConversation() == nullptr) return nullptr;
    auto* const manager = managerField.Read<ue3::Object*>(controller).value_or(nullptr);
    auto* const function = getHandler.Get();
    if (manager == nullptr || !ue3::runtime::IsAlive(manager) || function == nullptr) return nullptr;
    ue3::Params params(ue3::runtime::Get(), function);
    if (!ue3::runtime::Call(manager, function, params)) return nullptr;
    auto* const handler = params.Return<ue3::Object*>().value_or(nullptr);
    return handler != nullptr && ue3::runtime::IsAlive(handler) ? handler : nullptr;
#else
    return conversation_world::LiveWheelHandler();
#endif
}

// LE3 owns runtime state on a controller and immutable node arrays on its data object.
ue3::Object* ConversationData(ue3::Object* conversation) {
#if defined(MEVR_GAME_LE3)
    static ue3::ClassRef dataClass{"SFXGame.BioConversation", kDialogueReach};
    auto* const data = gConversationData.Read<ue3::Object*>(conversation).value_or(nullptr);
    return data && ue3::runtime::IsAlive(data) && ue3::IsA(data, dataClass) ? data : nullptr;
#else
    return conversation;
#endif
}

std::uint64_t Signature(ue3::Object* conversation);
th::WheelIdentity Identity(ue3::Object* conversation, ue3::Object* handler) {
    auto* const controller = player::Controller();
    auto* const world = controller ? gActorWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr) : nullptr;
    auto* const data = ConversationData(conversation);
    if (!ue3::runtime::IsAlive(world) || !ue3::runtime::IsAlive(data) || !ue3::runtime::IsAlive(conversation) ||
        !ue3::runtime::IsAlive(handler)) return {};
    return {squad_context::Generation(), reinterpret_cast<std::uintptr_t>(world), reinterpret_cast<std::uintptr_t>(controller),
        reinterpret_cast<std::uintptr_t>(conversation), reinterpret_cast<std::uintptr_t>(data), reinterpret_cast<std::uintptr_t>(handler),
        gCurrentEntry.Read<std::int32_t>(conversation).value_or(-1), Signature(conversation)};
}

struct Card {
    int position = 0;   // in m_lstCurrentReplyIndices: what every reply function and QueueReply take
    int reply = -1;     // the reply's index in m_ReplyList (the entry's ReplyListNew[the element's value].nIndex)
    int category = 0;
    int style = 0;
    std::string label;
    std::string line;
    bool unskippable = false;
    bool offered = true; // on the active native wheel, including disabled persuasion
    bool candidate = true;   // may be picked: not unavailable, not shadowed by an earlier reply of its category
    char const* why = "";    // why not a candidate
};

struct Live {
    th::WheelIdentity identity;
    ue3::Object* conversation = nullptr;
    ue3::Object* handler = nullptr;
    bool wheelUp = false;
    std::vector<Card> cards;
};

// A commit under way: the reply was queued; its line is skipped when it starts, and Shepard's voice is silent meanwhile.
struct Pending {
    bool active = false;
    ue3::Object* conversation = nullptr;
    int position = -1;
    int reply = -1;
    bool unskippable = false;
    bool skipped = false;
    int skipTries = 0;
    bool playerSpoke = false;       // the conversation's speaker was the player since the commit
    bool muted = false;
    std::uint64_t atMs = 0;
    std::uint64_t sceneGeneration = 0;
    std::uintptr_t world = 0;
    std::string trace;              // the last state logged (a line per change)
    int traceLines = 0;
};

Pending gPending;
Link gLink;
bool OtherUiOwnsInput() {
#if defined(MEVR_GAME_LE3)
    // Commands can run before the first Thespian tick. An absent v42 host
    // capability is unknown ownership, never permission to dispatch invisibly.
    if (!gLink.otherUiOwnsInput) return true;
#endif
    return gLink.voice.menuOpen || (gLink.otherUiOwnsInput && gLink.otherUiOwnsInput());
}
// The refusal's text: which owner holds the input (ME3: the host's spoken-input lease, held only while the XR session has input
// focus and a conversation's panel context is eligible; FPC3's `mevr thespian pick` was refused for it, 2026-11-20).
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
std::string OwnsInputText() {
    char const* const why = gLink.otherUiWhy != nullptr ? gLink.otherUiWhy() : nullptr;
    return std::string("another menu owns input") + (why != nullptr ? std::string(" (") + why + ")" : std::string());
}
#endif
bool gWatch = false;
bool gWheelWasUp = false;
unsigned gWheels = 0;
unsigned gCommits = 0;
unsigned gSkips = 0;
unsigned gRefused = 0;
std::string gLast = "nothing yet";

// A place in the current entry's ReplyListNew (what m_lstCurrentReplyIndices and m_nSelectedReply hold) as the reply's index
// in m_ReplyList; -1 when the entry or the place isn't there.
std::int32_t ReplyNode(ue3::Object* conversation, std::int32_t place) {
    std::int32_t const entry = gCurrentEntry.Read<std::int32_t>(conversation).value_or(-1);
    auto const entries = gEntryList.ElementsOf(ConversationData(conversation), 4096);
    void* const node = entries && entry >= 0 ? entries->At(entry) : nullptr;
    auto const offered = node != nullptr ? gEntryReplies.ElementsOf(node, 64) : std::nullopt;
    void* const offer = offered ? offered->At(place) : nullptr;
    return offer != nullptr ? gEntryReplyIndex.Read<std::int32_t>(offer).value_or(-1) : -1;
}

std::string CallText(ue3::Object* conversation, ue3::FunctionRef& function, int position, bool withParse) {
    ue3::Function* const f = function.Get();
    if (f == nullptr) {
        return {};
    }
    ue3::Params parms(ue3::runtime::Get(), f);
    if (!parms.Valid() || !parms.Set("nIndex", static_cast<std::int32_t>(position)) ||
        (withParse && !parms.SetBool("bParse", true))) return {};
    if (!ue3::runtime::Call(conversation, f, parms)) {
        return {};
    }
    ue3::FString returned = parms.Return<ue3::FString>().value_or(ue3::FString{});
    std::string text = ue3::memory::Narrow(returned);
    ue3::memory::FreeString(returned);
    return text;
}

#if defined(MEVR_GAME_LE3)
// Static native localization on the live movie: 0xB68790 -> 0xBC3250 deep-copies the
// caller-owned FString. Native metadata and reply mapping audit: research/le3-dialogue-cinema.md.
std::string FullReplyText(ue3::Object* handler, void const* replyNode) {
    auto const ref = gReplyTextRef.Read<std::int32_t>(replyNode);
    auto* const f = gLocalizeReply.Get();
    if (!handler || !ue3::runtime::IsAlive(handler) || !ref || *ref <= 0 || !f) return {};
    ue3::Params params(ue3::runtime::Get(), f);
    if (!params.Valid() || !params.Set("sr", *ref) || !params.SetBool("bParse", true) ||
        !ue3::runtime::Call(handler, f, params)) return {};
    auto returned = params.Return<ue3::FString>().value_or(ue3::FString{});
    auto text = ue3::memory::Narrow(returned);
    ue3::memory::FreeString(returned);
    return text;
}
#elif defined(MEVR_GAME_LE2)
// The reply node's srText as text (the game info's GetSimpleString, parsed as the subtitles are); empty if any part is missing.
std::string FullReplyText(void const* replyNode) {
    auto const ref = replyNode != nullptr ? gReplyTextRef.Read<std::int32_t>(replyNode) : std::nullopt;
    if (!ref || *ref <= 0 || gSimpleString.Get() == nullptr) return {};
    ue3::Object* const controller = player::Controller();
    ue3::Object* const world = controller != nullptr ? gActorWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr) : nullptr;
    ue3::Object* const game = world != nullptr && ue3::runtime::IsAlive(world) ? gWorldGame.Read<ue3::Object*>(world).value_or(nullptr) : nullptr;
    if (game == nullptr || !ue3::runtime::IsAlive(game)) return {};
    auto& r = ue3::runtime::Get();
    ue3::Function* const f = r.FindFunction(r.ClassOf(game), "GetSimpleString");
    if (f == nullptr) return {};
    ue3::Params params(r, f);
    if (!params.Valid() || !params.Set("StrRef", *ref) || !params.SetBool("bParse", true) || !ue3::runtime::Call(game, f, params)) return {};
    auto returned = params.Return<ue3::FString>().value_or(ue3::FString{});
    auto text = ue3::memory::Narrow(returned);
    ue3::memory::FreeString(returned);
    return text;
}
#endif

template <class T>
std::optional<T> CallNumber(ue3::Object* conversation, ue3::FunctionRef& function, int position) {
    ue3::Function* const f = function.Get();
    if (f == nullptr) {
        return std::nullopt;
    }
    ue3::Params parms(ue3::runtime::Get(), f);
    if (!parms.Valid() || !parms.Set("nIndex", static_cast<std::int32_t>(position))) return std::nullopt;
    if (!ue3::runtime::Call(conversation, f, parms)) {
        return std::nullopt;
    }
    return parms.Return<T>();
}

// The live wheel as cards, or nullopt without a conversation. The reply functions (natives that read the conversation's
// lists) are only called while the wheel is shown, on a conversation with a current line, for positions the current
// list has, whose replies are all in the reply list: a call for a reply that isn't there read an empty list inside the
// script and ended the game once (research/59), and a call just after a conversation was ended from the console read a
// list the end had taken away and ended it twice (2026-11-13, `mevr convo end` with the mode on; research/70 section 10).
std::optional<Live> ReadLive() {
    Live live;
    live.conversation = LiveConversation();
    if (live.conversation == nullptr || !ue3::runtime::IsAlive(live.conversation)) {
        return std::nullopt;
    }
    live.handler = LiveWheelHandler();
    live.wheelUp = live.handler != nullptr && gDisplayingWheel.ReadBool(live.handler).value_or(false);
    auto const* const current = gCurrentReplies.In<ue3::TArray<std::int32_t>>(live.conversation);
    if (!live.wheelUp || current == nullptr || current->data == nullptr || current->count <= 0 || current->count > kMaxCards) {
        return live;
    }
    live.identity = Identity(live.conversation, live.handler);
    if (!live.identity.Valid()) { live.wheelUp = false; return live; }
    static int told = 0;
    std::int32_t const entry = gCurrentEntry.Read<std::int32_t>(live.conversation).value_or(-1);
    auto const replies = gReplyList.ElementsOf(ConversationData(live.conversation));
    auto const entries = gEntryList.ElementsOf(ConversationData(live.conversation), 4096);
    void* const entryNode = entries && entry >= 0 ? entries->At(entry) : nullptr;
    auto const offered = entryNode != nullptr ? gEntryReplies.ElementsOf(entryNode, 64) : std::nullopt;
    // Each current place's reply: the entry's ReplyListNew[place].nIndex, which m_ReplyList must hold.
    std::int32_t nodes[kMaxCards] = {};
    bool whole = replies.has_value() && offered.has_value();
    for (std::int32_t i = 0; whole && i < current->count; ++i) {
        void* const offer = offered->At(current->data[i]);
        nodes[i] = offer != nullptr ? gEntryReplyIndex.Read<std::int32_t>(offer).value_or(-1) : -1;
        whole = nodes[i] >= 0 && replies->At(nodes[i]) != nullptr;
    }
    if (!whole) {
        // A wheel on a conversation without its current line or with replies its list doesn't hold: it is changing under
        // us (being ended). Not read.
        if (told < 5) {
            ++told;
            log::Info("thespian: a wheel without its lists (current line {}, {} replies in the list): not read", entry, replies ? replies->count : -1);
        }
        live.wheelUp = false;
        return live;
    }
#if !defined(MEVR_GAME_LE2) && !defined(MEVR_GAME_LE3)
    bool categorySeen[16] = {};
#endif
    for (std::int32_t i = 0; i < current->count; ++i) {
        Card card;
        card.position = i;
        card.reply = nodes[i];
        auto const category = CallNumber<std::int32_t>(live.conversation, gGetReplyCategory, i);
        auto const style = CallNumber<std::uint8_t>(live.conversation, gGetReplyGuiStyle, i);
        card.category = category.value_or(0);
        card.style = style.value_or(0);
        if (!category || !style) { card.candidate = false; card.why = "native eligibility unavailable"; }
        card.label = CallText(live.conversation, gGetReplyParaphrase, i, false);
#if defined(MEVR_GAME_LE3)
        card.line = FullReplyText(live.handler, replies->At(card.reply));
#else
        card.line = CallText(live.conversation, gGetReplyText, i, true);
#if defined(MEVR_GAME_LE2)
        if (sm::Tokens(card.line).empty() && replies) card.line = FullReplyText(replies->At(card.reply));
#endif
#endif
        if (replies) {
            if (void* const node = replies->At(card.reply)) {
                card.unskippable = gReplyUnskippable.ReadBool(node).value_or(false);
            }
        }
        if (card.style == kStyleIllegal) {
            card.candidate = false;
            card.why = "unavailable (the game refuses it)";
        }
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
        // LE2 maps slots directly to reply positions. Respect the active native submenu and its capacity:
        // Investigate/Return sentinel slots are navigation, never QueueReply arguments.
        bool onNativeWheel = false;
        for (int location = 0; location < 6; ++location) {
            auto const* slot = gSlotsUsed.At<std::int32_t>(live.handler, location);
            onNativeWheel = onNativeWheel || (slot != nullptr && *slot == i);
        }
        card.offered = onNativeWheel;
        if (!onNativeWheel) {
            card.candidate = false;
            card.why = "not offered on the active native wheel (open Investigate with the stick for topics)";
        }
#else
        else if (card.category != kCategoryInvestigate && card.category >= 0 && card.category < 16) {
            // The wheel shows one reply per place and takes the first of a category: a later one can't be picked there.
            if (categorySeen[card.category]) {
                card.candidate = false;
                card.why = "shadowed (an earlier reply has its place on the wheel)";
            }
            categorySeen[card.category] = true;
        }
#endif
        if (card.candidate && sm::Tokens(card.label).empty() && sm::Tokens(card.line).empty()) {
            card.candidate = false;
            card.why = "nothing to say (no label, no line)";
        }
        live.cards.push_back(std::move(card));
    }
    if (!th::SameWheel(live.identity, Identity(live.conversation, live.handler))) {
        live.cards.clear(); live.wheelUp = false;
    }
    return live;
}

std::string Describe(Live const& live) {
    std::string out = std::format("thespian: wheel {}, {} replies", live.wheelUp ? "up" : "not up", live.cards.size());
    if (live.conversation != nullptr) {
        out += std::format("; show-replies offset {:.2f} s, the current line's recording has {:.2f} s left; investigate sub-menu {}",
            gShowRepliesOffset.Read<float>(live.conversation).value_or(-1.0f), gRemainingVo.Read<float>(live.conversation).value_or(-1.0f),
            live.handler != nullptr && gInvestigateShown.ReadBool(live.handler).value_or(false) ? "shown" : "not shown");
    }
    for (Card const& c : live.cards) {
        out += std::format("\n  [{}] reply {} category {} style {}{}{}: \"{}\" -> \"{}\"", c.position, c.reply, c.category, c.style,
            c.unskippable ? " unskippable" : "", c.candidate ? "" : std::format(" NOT A CARD: {}", c.why), c.label, c.line);
    }
    return out;
}

// The conversation movie's Flash wheel hidden (the movie's own HideWheel).
bool HideGameWheel(ue3::Object* handler) {
#if defined(MEVR_GAME_LE3)
    static ue3::FunctionRef hide{"SFXGame.BioSFHandler_Conversation.AS_HideWheel", kDialogueReach};
    auto* const f = hide.Get();
    if (!handler || !ue3::runtime::IsAlive(handler) || !f) return false;
    ue3::Params params(ue3::runtime::Get(), f);
    return params.Valid() && ue3::runtime::Call(handler, f, params);
#else
    ue3::Object* const panel = handler != nullptr ? gHandlerPanel.Read<ue3::Object*>(handler).value_or(nullptr) : nullptr;
    ue3::Function* const f = gInvokeMethod.Get();
    if (panel == nullptr || f == nullptr) {
        return false;
    }
    ue3::Params p(ue3::runtime::Get(), f);
    ue3::memory::OwnedString name(std::wstring(L"HideWheel"));
    return p.Valid() && p.Set("sMethodName", name.Get()) && ue3::runtime::Call(panel, f, p);
#endif
}

// ... and shown again as the handler shows it when a wheel comes up (its UpdateConversationOptions). Only while it is up.
bool ShowGameWheel(ue3::Object* handler, ue3::Object* conversation) {
    ue3::Function* const f = gUpdateOptions.Get();
    if (!ue3::runtime::IsAlive(handler) || !ue3::runtime::IsAlive(conversation) ||
        conversation != LiveConversation() || handler != LiveWheelHandler() ||
        f == nullptr || !gDisplayingWheel.ReadBool(handler).value_or(false)) {
        return false;
    }
    ue3::Params p(ue3::runtime::Get(), f);
    return p.Valid() && p.Set("oConversation", conversation) && ue3::runtime::Call(handler, f, p);
}

void ClearMute() {
    if (gPending.muted) {
        vp::Set(vp::Publisher::Thespian, nullptr, 0);
        gPending.muted = false;
    }
}

// Takes a reply as a wheel pick does (BioSFHandler_Conversation.SelectConversationEntry, read 2026-11-12): only while
// the wheel is up, never an unavailable reply; QueueReply(position); the investigate sub-menu closed; the conversation
// ended if the queue refuses, as the handler does.
std::string Commit(Live const& observed, int position, std::string_view how, bool* accepted = nullptr) {
    if (accepted) *accepted = false;
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (OtherUiOwnsInput()) return "thespian: no commit: " + OwnsInputText();
#else
    if (OtherUiOwnsInput()) return "thespian: no commit: another menu owns input";
#endif
    if (gPending.active) return "thespian: no commit: an earlier selection is still pending";
    auto const fresh = ReadLive();
    if (!fresh || !th::SameWheel(observed.identity, fresh->identity))
        return "thespian: no commit: scene, entry or native wheel changed";
    Live const& live = *fresh;
    if (!live.wheelUp) {
        return "thespian: no commit: the wheel isn't up";
    }
    auto const it = std::find_if(live.cards.begin(), live.cards.end(), [&](Card const& c) { return c.position == position; });
    if (it == live.cards.end()) {
        return std::format("thespian: no commit: no reply at position {}", position);
    }
    if (!it->candidate) {
        return std::format("thespian: no commit: position {} is {}", position, it->why);
    }
    auto const old = std::find_if(observed.cards.begin(), observed.cards.end(), [&](Card const& c) { return c.position == position; });
    if (old == observed.cards.end() || !old->candidate || old->reply != it->reply || old->label != it->label ||
        old->line != it->line || old->style != it->style || old->category != it->category)
        return "thespian: no commit: the matched reply or eligibility changed";
#if defined(MEVR_GAME_LE3)
    // Use the movie's actual commit, including the game's submenu and refused-queue handling.
    // SelectEntry additionally skips a node; this is deliberately SelectConversationEntry.
    if (live.conversation != LiveConversation() || live.handler != LiveWheelHandler())
        return "thespian: no commit: the native conversation changed";
    auto* const select = gSelectEntry.Get();
    int location = -1;
    for (int i = 0; i < 6; ++i) {
        auto const* slot = gSlotsUsed.At<std::int32_t>(live.handler, i);
        if (slot && *slot == position) { location = i; break; }
    }
    if (!select || location < 0) return "thespian: no commit: reply is no longer on the native wheel";
    ue3::Params params(ue3::runtime::Get(), select);
    if (!params.Valid() || !params.Set("nWheelLocation", static_cast<std::uint8_t>(location)) ||
        OtherUiOwnsInput() || !ue3::runtime::Call(live.handler, select, params))
        return "thespian: no commit: native movie selection unavailable or another menu owns input";
    if (!params.ReturnBool().value_or(false)) return "thespian: no commit: native movie refused the selection";
    // Hold the shared pending state until playback advances, preventing a second spoken dispatch
    // while the movie's wheel hides asynchronously. The handler owns success/end handling.
#else
    ue3::Function* const queue = gQueueReply.Get();
    if (queue == nullptr) {
        return "thespian: no commit: BioConversation.QueueReply wasn't found";
    }
    ue3::Params parms(ue3::runtime::Get(), queue);
    if (!parms.Valid() || !parms.Set("nReply", static_cast<std::int32_t>(position))) {
        return "thespian: no commit: QueueReply parameters unavailable; conversation unchanged";
    }
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (OtherUiOwnsInput()) return "thespian: no commit: " + OwnsInputText();
#else
    if (OtherUiOwnsInput()) return "thespian: no commit: another menu owns input";
#endif
    bool const called = ue3::runtime::Call(live.conversation, queue, parms);
    if (!called) {
        return "thespian: no commit: QueueReply could not be called; conversation unchanged";
    }
    bool const queued = parms.ReturnBool().value_or(false);
    if (live.handler != nullptr && gInvestigateShown.ReadBool(live.handler).value_or(false)) {
        if (ue3::PropertyInfo const* const info = gInvestigateShown.Get(); info != nullptr && gInvestigateShown.WriteBool(live.handler, false)) {
            write_journal::Wrote("Thespian.investigateSubMenu", reinterpret_cast<std::uint8_t*>(live.handler) + info->offset, 4);
        }
    }
    if (!queued) {
        // The handler's own answer to a refused queue.
        ue3::Object* const controller = player::Controller();
        ue3::Object* const info = controller != nullptr ? gActorWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr) : nullptr;
        ue3::Function* const end = gEndCurrentConversation.Get();
        bool ended = false;
        if (info != nullptr && end != nullptr) {
            ue3::Params none(ue3::runtime::Get(), end);
            ended = ue3::runtime::Call(info, end, none);
        }
        gLast = std::format("thespian: {} -> position {} \"{}\": QueueReply {} (the conversation {})", how, position, it->label,
            called ? "returned false" : "couldn't be called", ended ? "was ended, as the wheel does" : "could not be ended");
        log::Warn("{}", gLast);
        return gLast;
    }
#endif
    ++gCommits;
    if (accepted) *accepted = true;
    gPending = {};
    gPending.sceneGeneration = live.identity.sceneGeneration;
    gPending.world = live.identity.world;
    gPending.active = true;
    gPending.conversation = live.conversation;
    gPending.position = position;
    gPending.reply = it->reply;
    gPending.unskippable = it->unskippable;
    gPending.atMs = GetTickCount64();
#if defined(MEVR_GAME_LE3)
    gLast = std::format("thespian: {} -> position {} (reply {}) \"{}\": native movie selection dispatched{}", how, position, it->reply,
        it->label, it->unskippable ? "; its line is unskippable and plays" : "; its line is skipped when it starts");
#else
    gLast = std::format("thespian: {} -> position {} (reply {}) \"{}\" queued{}", how, position, it->reply, it->label,
        !kSkipSpokenReply ? "; native Shepard voice and line playback retained" : it->unskippable ? "; its line is unskippable and plays" : "; its line is skipped when it starts");
#endif
    log::Info("{}", gLast);
    return gLast;
}

std::string Say(Live const& live, std::string const& words) {
    std::vector<sm::Card> cards;
    std::vector<int> positions;
    for (Card const& c : live.cards) {
        if (c.candidate) {
            cards.push_back({c.label, c.line, c.reply});
            positions.push_back(c.position);
        }
    }
    if (cards.empty()) {
        return "thespian: nothing to match: no cards";
    }
    sm::Wheel const wheel(cards);
    sm::Result const r = wheel.Match(words, true);
    std::string scores;
    for (std::size_t i = 0; i < r.cards.size(); ++i) {
        scores += std::format("{}[{}] {:.2f}{}", scores.empty() ? "" : ", ", positions[i], r.cards[i].score, r.cards[i].byLabel ? " (label)" : "");
    }
    if (!r.decided) {
        ++gRefused;
        gLast = std::format("thespian: \"{}\" decides no card (leader {}, margin {:.2f}; scores {}){}", words,
            r.leader >= 0 ? std::format("[{}] \"{}\"", positions[static_cast<std::size_t>(r.leader)], cards[static_cast<std::size_t>(r.leader)].label) : std::string("none"),
            r.margin, scores, r.doubtful ? std::format("; not sure: \"{}\" was only heard like \"{}\"", r.doubtHeard, r.doubtWord) : std::string());
        log::Info("{}", gLast);
        return gLast;
    }
    sm::CardState const& lead = r.cards[static_cast<std::size_t>(r.leader)];
    std::string const how = std::format("\"{}\" matched by its {} (score {:.2f}, margin {:.2f}, {:.0f}% of the line; scores {})", words,
        lead.byLabel ? "label" : "line", lead.score, r.margin, lead.coverage * 100.0f, scores);
    return Commit(live, positions[static_cast<std::size_t>(r.leader)], how);
}

// After a commit: skip Shepard's line when it starts, keep the player's voice silent until the next speaker, and log the
// conversation's state at each change (how the game steps from the queue to the reply to the answer).
void TickPending() {
    ue3::Object* const conversation = LiveConversation();
    std::uint64_t const sinceMs = GetTickCount64() - gPending.atMs;
    auto* const controller = player::Controller();
    auto* const world = controller ? gActorWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr) : nullptr;
    if (conversation == nullptr || conversation != gPending.conversation || sinceMs > 15000 ||
        gPending.sceneGeneration != squad_context::Generation() || gPending.world != reinterpret_cast<std::uintptr_t>(world)) {
        log::Info("thespian: the commit of position {} is over ({}; {} ms)", gPending.position,
            conversation == nullptr ? "the conversation ended" : conversation != gPending.conversation ? "another conversation" : "timed out",
            sinceMs);
        ClearMute();
        gPending = {};
        return;
    }
    ue3::Object* const handler = LiveWheelHandler();
    bool const wheelUp = handler != nullptr && gDisplayingWheel.ReadBool(handler).value_or(false);
    ue3::Object* const speaker = gSpeaker.Read<ue3::Object*>(conversation).value_or(nullptr);
    ue3::Object* const playerActor = gConvPlayer.Read<ue3::Object*>(conversation).value_or(nullptr);
    bool const playerSpeaks = speaker != nullptr && speaker == playerActor;
    std::string const state = std::format("wheel {}, speaker {}, entry {}, selected reply {}, delayed reply {}", wheelUp ? "up" : "down",
        playerSpeaks ? "the player" : speaker == nullptr ? "none" : "someone else", gCurrentEntry.Read<std::int32_t>(conversation).value_or(-99),
        gSelectedReply.Read<std::int32_t>(conversation).value_or(-99), gDelayedReply.Read<std::int32_t>(conversation).value_or(-99));
    if (state != gPending.trace && gPending.traceLines < 24) {
        gPending.trace = state;
        ++gPending.traceLines;
        log::Info("thespian: +{} ms: {}; recording left {:.2f} s", sinceMs, state, gRemainingVo.Read<float>(conversation).value_or(-1.0f));
    }
    // Shepard's voice is silent from the commit on (the queued line may start in any tick).
    if (kSkipSpokenReply && !gPending.muted && playerActor != nullptr && vp::Installed()) {
        vp::Voice voice;
        voice.actor = playerActor;
        voice.gain = 0.0f;
        vp::Set(vp::Publisher::Thespian, &voice, 1);
        gPending.muted = true;
    }
    if (playerSpeaks && !wheelUp) {
        gPending.playerSpoke = true;
        // The reply's line plays once m_nSelectedReply names it (seen in the game 2026-11-12: a reply queued while the other
        // person's last words still played had the player as the speaker a tick before its line began, and a skip then is
        // refused). A refused skip is tried again for a few ticks, then it is the game's word (an unskippable moment).
        bool const lineStarted = gSelectedReply.Read<std::int32_t>(conversation).value_or(-1) >= 0;
        if (kSkipSpokenReply && lineStarted && !gPending.skipped && !gPending.unskippable && gPending.skipTries < 6) {
            ++gPending.skipTries;
            bool skipped = false;
            if (ue3::Function* const skip = gSkipNode.Get()) {
                ue3::Params parms(ue3::runtime::Get(), skip);
                skipped = ue3::runtime::Call(conversation, skip, parms) && parms.ReturnBool().value_or(false);
            }
            gPending.skipped = skipped;
            gSkips += skipped ? 1 : 0;
            if (skipped || gPending.skipTries == 6) {
                log::Info("thespian: +{} ms: Shepard's line started: SkipNode {} (try {})", sinceMs, skipped ? "skipped it" : "was refused (the line plays)",
                    gPending.skipTries);
            }
        }
        return;
    }
    if (gPending.playerSpoke && !playerSpeaks) {
        void const* heard[2] = {};
        int const silenced = gPending.muted ? vp::TakeHeard(vp::Publisher::Thespian, heard, 2) : 0;
        log::Info("thespian: +{} ms: the next line began; the commit of position {} is done ({}{})", sinceMs, gPending.position,
            gPending.skipped ? "skipped" : "played", silenced > 0 ? "; Shepard's recording was silenced" : "; no source of Shepard's was seen playing");
        ClearMute();
        gPending = {};
    }
}


// ---- The spoken turn (research/70 section 8 steps 3 to 6) -----------------------------------------------------------------

struct ModeSettings {
    bool on = false;          // [Thespian] on
    bool hideWheel = true;    // [Thespian] hideWheel: the game's wheel hidden while the panel stands (the stick brings it back)
    th::Settings turn;        // strictness, endMs, pauseMs
    bool handSilent = false;  // handPick = silent: a reply picked by hand is skipped and silenced too
    int keyterms = 12;        // the wheel's rare words given to the recognizer
};
ModeSettings gMode;
std::uint64_t gModeReadMs = 0;
std::optional<bool> gOnOverride;  // `mevr thespian on|off` (this session)
std::string gModeText;

void RefreshMode() {
    std::uint64_t const now = GetTickCount64();
    if (gModeReadMs != 0 && now - gModeReadMs < 1000) {
        return;
    }
    gModeReadMs = now;
    ini::Loaded const loaded = vr::settings_file::Load(engine::SettingsFile());
    ModeSettings m;
    auto number = [&](char const* key, double fallback, double lo, double hi) {
        auto const v = ini::GetNumber(loaded.file, "Thespian", key);
        return v ? std::clamp(*v, lo, hi) : fallback;
    };
    m.on = number("on", 0.0, 0.0, 1.0) >= 0.5;
    if (auto const text = ini::Get(loaded.file, "Thespian", "strictness")) {
        m.turn.strictness = th::ParseStrictness(*text, m.turn.strictness);
    }
    m.turn.endMs = static_cast<int>(number("endMs", m.turn.endMs, 0.0, 2000.0));
    m.turn.pauseMs = static_cast<int>(number("pauseMs", m.turn.pauseMs, 200.0, 5000.0));
    m.turn.staleMs = static_cast<int>(number("staleMs", m.turn.staleMs, 1000.0, 20000.0));
    if (auto const text = ini::Get(loaded.file, "Thespian", "handPick")) {
        m.handSilent = kSkipSpokenReply && ini::Lower(ini::Trim(*text)) == "silent";
    }
    m.keyterms = static_cast<int>(number("keyterms", m.keyterms, 0.0, 32.0));
    m.hideWheel = number("hideWheel", 1.0, 0.0, 1.0) >= 0.5;
    if (gOnOverride) {
        m.on = *gOnOverride;
    }
    std::string const text = std::format("{}{}, strictness {}, a line's end {} ms, a pause {} ms, a hand pick {}", m.on ? "on" : "off",
        gOnOverride ? " (the console's)" : "", th::Name(m.turn.strictness), m.turn.endMs, m.turn.pauseMs,
        m.handSilent ? "is silenced too" : "plays Shepard's recording");
    if (text != gModeText) {
        gModeText = text;
        log::Info("thespian: the spoken mode is {}", text);
    }
    gMode = m;
}

struct HeardLine {
    std::uint64_t id = 0;
    std::string text;
};

// One wheel's spoken turn.
struct Turn {
    bool active = false;             // the wheel is up and the recognizer was asked to listen
    bool listenRequested = false;
    std::uint64_t priorListen = 0, listenRequestedAt = 0;
    bool blocked = false;            // this wheel is not for speaking (no cards, not English): the game's wheel alone
    ue3::Object* conversation = nullptr;
    std::vector<Card> all;           // every current reply
    std::vector<int> candidates;     // indices into `all`: the matcher's cards, in order
    std::optional<sm::Wheel> wheel;
    th::WheelIdentity identity;     // of the current reply list (a change is a new wheel)
    std::vector<HeardLine> lines;    // the open listen's lines so far
    std::uint64_t listenStart = 0;
    std::size_t baseLine = 0;        // words before this line, and the first baseWords of it, were dropped (a restart)
    std::size_t baseWords = 0;
    std::string text;                // the words that count
    sm::Result now;                  // the matcher, while speaking
    sm::Result atEnd;                // the matcher, the player has stopped
    th::State state;
    th::Output out;
    std::uint64_t startedMs = 0;
    std::uint64_t firstWordMs = 0;
    std::string speaker;
    bool anchored = false;
    double speakerHead[3] = {};
    std::string heard;               // the other person's last line
    ue3::Object* handler = nullptr;  // the wheel's handler
    bool wheelHidden = false;        // the game's wheel is hidden (by us, this turn)
    bool wheelByHand = false;        // the stick brought it back
};
Turn gTurn;
std::uint32_t gPanelSerial = 0;
bool gPanelShown = false;
th::ListenOwnership gListenOwnership;
unsigned gSpoken = 0, gSpokenCommits = 0, gUnsure = 0, gDoubts = 0, gStoodDown = 0;
// The wheel as it stood the last ticks (TickTurn): a turn begins only on one that held still for kSteadyTicks.
struct Steady {
    th::WheelIdentity identity;
    int ticks = 0;
};
Steady gSteady;
constexpr int kSteadyTicks = 3;
std::string gLastHeard;
bool gToldNoRecognizer = false;
vr::voice::State gVoice;

std::uint64_t Signature(ue3::Object* conversation) {
    auto const* const current = gCurrentReplies.In<ue3::TArray<std::int32_t>>(conversation);
    if (current == nullptr || current->data == nullptr || current->count <= 0 || current->count > kMaxCards) {
        return 0;
    }
    std::uint64_t h = 1469598103934665603ull;
    for (std::int32_t i = 0; i < current->count; ++i) {
        h = (h ^ static_cast<std::uint64_t>(static_cast<std::uint32_t>(current->data[i]))) * 1099511628211ull;
    }
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    // A submenu changes the eligible cards without changing the conversation's reply list.
    auto* const handler = LiveWheelHandler();
    if (handler == nullptr) return 0;
    for (int location = 0; location < 6; ++location) {
        auto const* slot = gSlotsUsed.At<std::int32_t>(handler, location);
        if (slot == nullptr) return 0;
        h = (h ^ static_cast<std::uint64_t>(static_cast<std::uint32_t>(*slot))) * 1099511628211ull;
    }
#endif
    return h ^ static_cast<std::uint64_t>(current->count);
}

std::vector<std::string> SpaceWords(std::string const& text) {
    std::vector<std::string> out;
    std::istringstream in(text);
    for (std::string w; in >> w;) {
        out.push_back(w);
    }
    return out;
}

// The words that count: the listen's lines from the restart's baseline on.
std::string Counted() {
    std::string out;
    for (std::size_t i = gTurn.baseLine; i < gTurn.lines.size(); ++i) {
        std::vector<std::string> const words = SpaceWords(gTurn.lines[i].text);
        for (std::size_t w = i == gTurn.baseLine ? std::min(gTurn.baseWords, words.size()) : 0; w < words.size(); ++w) {
            out += (out.empty() ? "" : " ") + words[w];
        }
    }
    return out;
}

void Rebase() {
    if (gTurn.lines.empty()) {
        gTurn.baseLine = 0;
        gTurn.baseWords = 0;
    } else {
        gTurn.baseLine = gTurn.lines.size() - 1;
        gTurn.baseWords = SpaceWords(gTurn.lines.back().text).size();
    }
    gTurn.text.clear();
    gTurn.now = {};
    gTurn.atEnd = {};
    gTurn.firstWordMs = 0;
}

th::Match Reduce(sm::Result const& r, bool words) {
    th::Match m;
    m.words = words;
    m.leader = r.leader;
    m.decided = r.decided;
    if (r.leader >= 0 && static_cast<std::size_t>(r.leader) < r.cards.size()) {
        sm::CardState const& c = r.cards[static_cast<std::size_t>(r.leader)];
        m.reachedEnd = c.reachedEnd;
        m.coverage = c.coverage;
        m.byLabel = c.byLabel;
    }
    m.doubtful = r.doubtful;
    return m;
}

// English enough to read aloud to an English recognizer: the cards' words hold some of the language's commonest.
bool LooksEnglish(std::vector<Card> const& all, std::vector<int> const& candidates) {
    int words = 0, stops = 0;
    for (int const i : candidates) {
        for (std::string const& w : sm::Tokens(all[static_cast<std::size_t>(i)].line + " " + all[static_cast<std::size_t>(i)].label)) {
            ++words;
            stops += sm::IsStopWord(w) ? 1 : 0;
        }
    }
    return words < 12 || stops * 12 >= words;
}

void SendPanel(Link const& link, bool shown) {
    if (link.setPanel == nullptr || (!shown && !gPanelShown)) {
        return;
    }
    th::Panel panel;
    panel.shown = shown ? 1 : 0;
    if (shown) {
        panel.mic = static_cast<std::uint8_t>(gTurn.out.mic);
        panel.level = gVoice.level;
        panel.serial = gPanelSerial;
        panel.anchored = gTurn.anchored ? 1 : 0;
        panel.gameWheel = gTurn.wheelHidden ? 0 : 1;
        for (int i = 0; i < 3; ++i) {
            panel.speakerHead[i] = static_cast<float>(gTurn.speakerHead[i]);
        }
        strncpy_s(panel.speaker, gTurn.speaker.c_str(), _TRUNCATE);
        strncpy_s(panel.heard, gTurn.heard.c_str(), _TRUNCATE);
        int const leader = gTurn.out.leader;
        bool const committed = gTurn.out.phase == th::Phase::Committed;
        // Rows: the wheel's replies first, then the investigate topics; unavailable replies shown greyed; the rest left out.
        // Replies that lead to the same reply (one line under two or three labels: the game's choice is the same whichever
        // label is taken) are one row with their labels together, coloured only when they agree.
        int rowReply[th::kMaxCards];
        std::fill(std::begin(rowReply), std::end(rowReply), -1);
        for (int pass = 0; pass < 2; ++pass) {
            for (std::size_t a = 0; a < gTurn.all.size() && panel.cardCount < th::kMaxCards; ++a) {
                Card const& c = gTurn.all[a];
                bool const investigate = c.category == kCategoryInvestigate;
                if (!c.offered || investigate != (pass == 1) || (!c.candidate && c.style != kStyleIllegal)) {
                    continue;
                }
                auto const it = std::find(gTurn.candidates.begin(), gTurn.candidates.end(), static_cast<int>(a));
                bool const candidate = it != gTurn.candidates.end();
                std::uint8_t const tone = static_cast<std::uint8_t>(th::ToneOf(c.category, c.style));
                std::size_t at = panel.cardCount;
                for (std::size_t k = 0; candidate && c.reply >= 0 && k < panel.cardCount; ++k) {
                    if (rowReply[k] == c.reply) {
                        at = k;
                    }
                }
                bool const fresh = at == panel.cardCount;
                th::PanelCard& row = panel.cards[at];
                if (fresh) {
                    ++panel.cardCount;
                    panel.mainCount += pass == 0 ? 1 : 0;
                    strncpy_s(row.label, c.label.c_str(), _TRUNCATE);
                    strncpy_s(row.line, c.line.c_str(), _TRUNCATE);
                    row.tone = tone;
                    rowReply[at] = candidate ? c.reply : -1;
                } else {
                    strncat_s(row.label, " / ", _TRUNCATE);
                    strncat_s(row.label, c.label.c_str(), _TRUNCATE);
                    row.tone = row.tone == tone ? tone : static_cast<std::uint8_t>(th::Tone::Default);
                }
                if (!candidate) {
                    row.look = static_cast<std::uint8_t>(th::Look::Unavailable);
                    continue;
                }
                int const card = static_cast<int>(it - gTurn.candidates.begin());
                if (!fresh && card != leader) {
                    continue;  // a merged row takes its look from its first reply, or from whichever of them leads
                }
                row.look = static_cast<std::uint8_t>(card == leader ? (committed ? th::Look::Committed : th::Look::Leading) : leader >= 0 ? th::Look::Dim : th::Look::Idle);
                if (card == leader && static_cast<std::size_t>(card) < gTurn.now.cards.size() && !c.line.empty()) {
                    sm::CardState const& st = gTurn.now.cards[static_cast<std::size_t>(card)];
                    for (std::size_t w = 0; w < st.lit.size() && w < 64; ++w) {
                        row.lit |= st.lit[w] != 0 ? (1ull << w) : 0ull;
                    }
                    if (st.frontier + 1 < static_cast<int>(st.lit.size())) {
                        row.next = static_cast<std::int16_t>(st.frontier + 1);
                    }
                }
            }
        }
    }
    link.setPanel(&panel);
    gPanelShown = shown;
}

void EndTurn(Link const& link, char const* why) {
    if (!gTurn.active) {
        return;
    }
    if (link.voice.setListen != nullptr) {
        link.voice.setListen(0);
    }
    // A turn that ends with the wheel still up and nothing taken (the mode off, the recognizer gone, the mod unloading):
    // the game's wheel back, so the player is never left without one. After a commit the handler hides it itself.
    auto* const current = LiveConversation();
    auto* const currentHandler = current ? LiveWheelHandler() : nullptr;
    if (gTurn.wheelHidden && gTurn.state.phase != th::Phase::Committed &&
        th::SameWheel(gTurn.identity, Identity(current, currentHandler)) && ShowGameWheel(currentHandler, current)) {
        log::Info("thespian: the game's wheel is shown again ({})", why);
    }
    log::Info("thespian: the turn is over ({}; {:.1f} s, heard \"{}\")", why, static_cast<double>(GetTickCount64() - gTurn.startedMs) / 1000.0, gTurn.text);
    bool const blocked = gTurn.blocked;
    gTurn = {};
    gTurn.blocked = blocked;
}

bool gWatchLogged = false;

#if !defined(MEVR_GAME_LE1)
// Resolves the speaker's head bone (in OpenXR tracking meters) and name on ME2/ME3 without touching SequelConversationWorld.cpp.
bool SequelPersonHead(ue3::Object* speaker, double outHead[3], std::string* outName) {
    if (speaker == nullptr || !ue3::runtime::IsAlive(speaker)) return false;
    auto const frame = view_anchor::Current();
    if (!frame) return false;
    ue3::Object* const mesh = player::Mesh(speaker);
    if (mesh == nullptr) return false;
    auto const skeleton = engine::skeleton::ReadRefSkeleton(mesh);
    if (!skeleton) return false;
    int headIdx = -1;
    for (std::size_t i = 0; i < skeleton->names.size(); ++i) {
        if (ini::Lower(skeleton->names[i]) == "head") {
            headIdx = static_cast<int>(i);
            break;
        }
    }
    auto const bases = engine::skeleton::SpaceBases(mesh);
    if (headIdx < 0 || static_cast<std::size_t>(headIdx) >= bases.size()) return false;
    ik::Affine const toWorld = engine::skeleton::LocalToWorld(mesh);
    ik::Transform const t = engine::skeleton::ToTransform(bases[static_cast<std::size_t>(headIdx)]);
    ik::Vec3 const world = ik::TransformPoint(toWorld, t.translation);
    XrVector3f const room = engine::ToTracking(*frame, engine::UnrealVector{world.x, world.y, world.z});
    outHead[0] = static_cast<double>(room.x);
    outHead[1] = static_cast<double>(room.y);
    outHead[2] = static_cast<double>(room.z);
    if (outName != nullptr) {
        *outName = ue3::runtime::Get().NameText(speaker);
    }
    return true;
}
#endif

void BeginTurn(Link const& link, Live const& live) {
    gTurn = {};
    gTurn.conversation = live.conversation;
    gTurn.identity = live.identity;
    gTurn.all = live.cards;
    std::vector<sm::Card> cards;
    for (std::size_t i = 0; i < gTurn.all.size(); ++i) {
        if (gTurn.all[i].candidate) {
            gTurn.candidates.push_back(static_cast<int>(i));
            cards.push_back({gTurn.all[i].label, gTurn.all[i].line, gTurn.all[i].reply});
        }
    }
    int spoken = 0;
    for (sm::Card const& c : cards) spoken += sm::Tokens(c.line).empty() ? 0 : 1;
    bool const menu = th::MenuWheel(static_cast<int>(cards.size()), spoken);
    if (cards.empty() || menu || !LooksEnglish(gTurn.all, gTurn.candidates)) {
        gTurn.blocked = true;
        ++gStoodDown;
        log::Info("thespian: this wheel is not for speaking ({}): the game's wheel alone",
            cards.empty() ? "no reply to read"
            : menu        ? "a menu: every reply a label only, no line of Shepard's (a terminal, the rapid transit)"
                          : "its text isn't English");
        return;
    }
    gTurn.wheel.emplace(cards);
    gTurn.active = true;
    gTurn.startedMs = GetTickCount64();
    ++gSpoken;
    ++gPanelSerial;
#if defined(MEVR_GAME_LE3)
    // The live subtitle is borrowed engine storage. Speaker head anchors in first-person sequel conversations.
    gTurn.heard = ue3::memory::Narrow(gSubtitle.Read<ue3::FString>(live.conversation).value_or(ue3::FString{}));
    {
        ue3::Object* const speaker = gSpeaker.Read<ue3::Object*>(live.conversation).value_or(nullptr);
        ue3::Object* const playerActor = gConvPlayer.Read<ue3::Object*>(live.conversation).value_or(nullptr);
        if (speaker != nullptr && speaker != playerActor && sequel_conversation_world::InWorld()) {
            gTurn.anchored = SequelPersonHead(speaker, gTurn.speakerHead, &gTurn.speaker);
        }
    }
#else
    // The other person: whoever spoke last (the wheel's line), for the panel's header and place.
    ue3::Object* const speaker = gSpeaker.Read<ue3::Object*>(live.conversation).value_or(nullptr);
    ue3::Object* const playerActor = gConvPlayer.Read<ue3::Object*>(live.conversation).value_or(nullptr);
#if defined(MEVR_GAME_LE1)
    if (speaker != nullptr && speaker != playerActor && conversation_world::InWorld()) {
        gTurn.anchored = conversation_world::PersonHead(speaker, gTurn.speakerHead, &gTurn.speaker);
    }
#else
    if (speaker != nullptr && speaker != playerActor && sequel_conversation_world::InWorld()) {
        gTurn.anchored = SequelPersonHead(speaker, gTurn.speakerHead, &gTurn.speaker);
    }
#endif
    if (ue3::Function* const f = gGetEntryText.Get()) {
        ue3::Params parms(ue3::runtime::Get(), f);
        parms.SetBool("bParse", true);
        if (ue3::runtime::Call(live.conversation, f, parms)) {
            ue3::FString returned = parms.Return<ue3::FString>().value_or(ue3::FString{});
            gTurn.heard = ue3::memory::Narrow(returned);
            ue3::memory::FreeString(returned);
        }
    }
#endif
    std::string terms;
    for (std::string const& t : gTurn.wheel->Keyterms(gMode.keyterms, gTurn.heard)) {
        terms += (terms.empty() ? "" : ",") + t;
    }
    if (link.voice.setKeyterms != nullptr && !terms.empty()) {
        link.voice.setKeyterms(terms.c_str());
    }
    // Do not coalesce stop/start across different wheels into the old open stream.
    // The next tick requests a new listen only after the host reports the old one closed.
    gTurn.priorListen = gVoice.listenStartMs;
    if (link.voice.setListen != nullptr) link.voice.setListen(0);
    gTurn.handler = live.handler;
    if (gMode.hideWheel) {
        gTurn.wheelHidden = HideGameWheel(live.handler);
        log::Info("thespian: the game's wheel {} (the left stick brings it back)", gTurn.wheelHidden ? "is hidden" : "couldn't be hidden");
    }
    log::Info("thespian: a wheel to speak: {} cards of {} replies; key terms \"{}\"; the other's line has {:.2f} s left", cards.size(), gTurn.all.size(), terms,
        gRemainingVo.Read<float>(live.conversation).value_or(-1.0f));
}

void PrepareListen(Link const& link) {
    if (gTurn.listenRequested || !link.voice.setListen) return;
    if (gVoice.open != 0) { link.voice.setListen(0); return; }
    gTurn.listenRequestedAt = GetTickCount64();
    gTurn.listenRequested = true;
    link.voice.setListen(2); // new open listen: no ducking, released by EndTurn
}

bool FreshListen(std::uint64_t startedAt) {
    return gTurn.listenRequested && th::FreshTurnListen(gTurn.priorListen, gTurn.listenRequestedAt, startedAt);
}

void TakeLines(Link const& link) {
    if (link.voice.takeLine == nullptr || !gTurn.listenRequested) {
        return;
    }
    vr::voice::Line line;
    bool changed = false;
    while (link.voice.takeLine(&line)) {
        if (!FreshListen(line.listenStartMs)) continue; // old-wheel/radio finals cannot become this entry's words
        if (line.listenStartMs != gTurn.listenStart) {
            // A listen that isn't this turn's (the radio's last words, an earlier wheel's): not ours to read.
            if (gVoice.open == 0 || line.listenStartMs != gVoice.listenStartMs) {
                continue;
            }
            gTurn.listenStart = line.listenStartMs;
            gTurn.lines.clear();
            gTurn.baseLine = 0;
            gTurn.baseWords = 0;
        }
        gListenOwnership.Observe(gTurn.active, true, line.listenStartMs);
        if (line.endOfListen != 0) {
            continue;
        }
        auto it = std::find_if(gTurn.lines.begin(), gTurn.lines.end(), [&](HeardLine const& h) { return h.id == line.id; });
        if (it == gTurn.lines.end()) {
            gTurn.lines.push_back({line.id, line.text});
        } else {
            it->text = line.text;
        }
        changed = true;
    }
    if (!changed) {
        return;
    }
    std::string const text = Counted();
    if (text == gTurn.text) {
        return;
    }
    gTurn.text = text;
    gLastHeard = text;
    if (gTurn.firstWordMs == 0 && !text.empty()) {
        gTurn.firstWordMs = GetTickCount64();
    }
    gTurn.now = gTurn.wheel->Match(text, false);
    gTurn.atEnd = gTurn.wheel->Match(text, true);
}

void TickTurn(double deltaSeconds, Link const& link) {
    RefreshMode();
    bool ready = false;
    gVoice = {};
    if (link.voice.has && link.voice.state != nullptr) {
        link.voice.state(&gVoice);
        ready = gVoice.status == static_cast<std::uint8_t>(vr::voice::Status::Ready);
        gListenOwnership.Observe(gTurn.active && FreshListen(gVoice.listenStartMs), gVoice.open != 0, gVoice.listenStartMs);
    }
    if (OtherUiOwnsInput()) {
        // The host hides these cards for menus/calibration. Release ASR and discard this turn's partial before
        // it can commit invisibly or resume after the menu closes; recent owned IDs still filter late finals.
        EndTurn(link, "another menu owns input");
        SendPanel(link, false);
        gTurn = {};
        gSteady = {};
        return;
    }
    ue3::Object* const conversation = LiveConversation();
    ue3::Object* const handler = conversation != nullptr ? LiveWheelHandler() : nullptr;
    bool const up = handler != nullptr && gDisplayingWheel.ReadBool(handler).value_or(false);
    auto const identity = up ? Identity(conversation, handler) : th::WheelIdentity{};
    if (!up) {
        gTurn.blocked = false;
    }
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    // A wheel with only submenu navigation (or unavailable persuasion) can have no speakable cards.
    // Opening Investigate changes the slots while the wheel stays up: admit the newly offered topics.
    if (up && gTurn.blocked && !th::SameWheel(gTurn.identity, identity)) {
        gTurn.blocked = false;
        gSteady = {};
    }
#endif
    if (gMode.on && up && !ready && !gToldNoRecognizer) {
        gToldNoRecognizer = true;
        log::Info("thespian: the spoken mode is on but there is no recognizer ({}): the game's wheel alone",
            !link.voice.has ? "the host has no voice services" : gVoice.error[0] != '\0' ? gVoice.error : "not loaded");
    }
    bool const want = gMode.on && ready && up && link.setPanel != nullptr && !gPending.active;
    if (gTurn.active && (!want || !th::SameWheel(gTurn.identity, identity))) {
        // The wheel went down without us: a pick by hand. With handPick = silent its line is skipped and silenced too.
        bool const byHand = !up && gMode.on && !gPending.active && conversation == gTurn.conversation;
        EndTurn(link, !up ? "the wheel went down: a pick by hand" : !gMode.on ? "the mode went off" : !ready ? "the recognizer went away" : "another wheel");
        if (byHand && gMode.handSilent && conversation != nullptr) {
            gPending = {};
            gPending.active = true;
            gPending.conversation = conversation;
            gPending.sceneGeneration = squad_context::Generation();
            auto* const controller = player::Controller();
            gPending.world = reinterpret_cast<std::uintptr_t>(controller ? gActorWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr) : nullptr);
            gPending.atMs = GetTickCount64();
            auto const replies = gReplyList.ElementsOf(ConversationData(conversation));
            // m_nSelectedReply is a place in the current entry's reply list, like m_lstCurrentReplyIndices.
            std::int32_t const selected = ReplyNode(conversation, gSelectedReply.Read<std::int32_t>(conversation).value_or(-1));
            void* const node = replies && selected >= 0 ? replies->At(selected) : nullptr;
            gPending.reply = selected;
            gPending.unskippable = node == nullptr || gReplyUnskippable.ReadBool(node).value_or(true);  // unknown: silenced, not skipped
            log::Info("thespian: a pick by hand (reply {}): silenced{}", selected, gPending.unskippable ? "" : " and skipped when it starts");
        }
    }
    // A wheel is read only once it has stood for a few ticks on the same conversation, line and replies: an ending
    // conversation (the console's `mevr convo end`, the runners' early ends) can show a wheel for a tick while it takes
    // its lists away.
    if (want && !gTurn.active && !gTurn.blocked) {
        if (th::SameWheel(gSteady.identity, identity)) ++gSteady.ticks;
        else gSteady = {identity, 1};
    } else {
        gSteady = {};
    }
    if (want && !gTurn.active && !gTurn.blocked && gSteady.identity.Valid() && gSteady.ticks >= kSteadyTicks) {
        if (auto const live = ReadLive(); live && live->wheelUp) {
            BeginTurn(link, *live);
        } else {
            // Reset steadiness on failed live read so we wait kSteadyTicks again instead of calling ReadLive() every tick.
            gSteady = {};
        }
    }
    if (gTurn.active && gTurn.wheelHidden) {
        // The left stick (the wheel's) pushed: a choice by hand. The game's wheel comes back; the voice still listens.
        vr::controllers::State const c = vr::controllers::Latest();
        float const x = c.active ? c.left.stickX : 0.0f, y = c.active ? c.left.stickY : 0.0f;
        if (x * x + y * y > 0.25f && ShowGameWheel(handler, conversation)) {
            gTurn.wheelHidden = false;
            gTurn.wheelByHand = true;
            log::Info("thespian: the left stick moved: the game's wheel is shown again, the panel folds away");
        }
    }
    if (gTurn.active) {
        PrepareListen(link);
        TakeLines(link);
        th::Input in;
        in.wheelUp = true;
        in.otherUiOwnsInput = OtherUiOwnsInput();
        in.otherSpeaking = gRemainingVo.Read<float>(conversation).value_or(0.0f) > 0.05f;
        in.silentMs = gVoice.open != 0 && FreshListen(gVoice.listenStartMs) ? gVoice.silentMs : 0;
        // No commit before the open listen runs (the quiet clock is its own).
        // Words: something other than the commonest words alone (the recognizer writes "you" for a quiet room now and
        // then, seen in the game 2026-11-13), unless they are a reply themselves.
        bool words = false;
        for (std::string const& w : sm::Tokens(gTurn.text)) {
            words = words || !sm::IsStopWord(w);
        }
        words = words || gTurn.now.decided || gTurn.atEnd.decided;
        in.now = Reduce(gTurn.now, words);
        in.atEnd = Reduce(gTurn.atEnd, words);
        in.dt = deltaSeconds;
        th::Phase const before = gTurn.state.phase;
        gTurn.out = th::Step(gTurn.state, gMode.turn, in);
        if (gTurn.out.restart) {
            if (!gTurn.text.empty() && gTurn.out.mic == th::Mic::Doubt) {
                ++gDoubts;
                std::size_t const lead = static_cast<std::size_t>((std::max)(gTurn.atEnd.leader, 0));
                Card const& c = gTurn.all[static_cast<std::size_t>(gTurn.candidates[(std::min)(lead, gTurn.candidates.size() - 1)])];
                log::Info("thespian: not sure which: \"{}\" would be [{}] \"{}\" but \"{}\" was only heard like \"{}\"; the words are dropped for a second reading",
                    gTurn.text, c.position, c.label, gTurn.atEnd.doubtHeard, gTurn.atEnd.doubtWord);
            } else if (!gTurn.text.empty()) {
                ++gUnsure;
                log::Info("thespian: \"{}\" was dropped ({})", gTurn.text, in.otherSpeaking || before == th::Phase::Off ? "a new turn" : "nobody could place it");
            }
            Rebase();
        }
        if (gTurn.out.phase != before && gTurn.out.phase == th::Phase::Leading && gTurn.out.leader >= 0) {
            Card const& c = gTurn.all[static_cast<std::size_t>(gTurn.candidates[static_cast<std::size_t>(gTurn.out.leader)])];
            log::Info("thespian: leading [{}] \"{}\" after \"{}\" ({} ms into the speech)", c.position, c.label, gTurn.text,
                gTurn.firstWordMs != 0 ? GetTickCount64() - gTurn.firstWordMs : 0);
        }
        if (gTurn.out.commit >= 0 && static_cast<std::size_t>(gTurn.out.commit) < gTurn.candidates.size()) {
            Card const& c = gTurn.all[static_cast<std::size_t>(gTurn.candidates[static_cast<std::size_t>(gTurn.out.commit)])];
            sm::Result const& r = in.now.decided && in.now.leader == gTurn.out.commit ? gTurn.now : gTurn.atEnd;
            sm::CardState const& st = r.cards[static_cast<std::size_t>(gTurn.out.commit)];
            std::string const how = std::format("spoken \"{}\" (by its {}, {:.0f}% of the line{}, quiet {} ms, {} ms after the first word)", gTurn.text,
                st.byLabel ? "label" : "line", st.coverage * 100.0f, st.reachedEnd ? ", read to its end" : "", in.silentMs,
                gTurn.firstWordMs != 0 ? GetTickCount64() - gTurn.firstWordMs : 0);
            Live live;
            live.identity = gTurn.identity;
            live.conversation = conversation;
            live.handler = handler;
            live.wheelUp = true;
            live.cards = gTurn.all;
            bool accepted = false;
            auto const result = Commit(live, c.position, how, &accepted);
            if (accepted) {
                ++gSpokenCommits;
                if (!gTurn.wheelByHand) SendPanel(link, true); // only an actual dispatch flashes as committed
            } else {
                ++gRefused;
                log::Warn("{}", result);
                th::RejectSelection(gTurn.state, gTurn.out); // restore the current wheel, never flash failed selection
            }
            EndTurn(link, accepted ? "a reply was dispatched" : "selection refused; transcript discarded");
        }
    }
    // The panel folds away once the stick brought the game's wheel back (a pick by hand: one set of replies at a time, and the
    // game's wheel quad stands where the panel would). The microphone still listens.
    SendPanel(link, gTurn.active && !gTurn.wheelByHand);
}

}  // namespace

bool OwnsMicrophone() {
    return gTurn.active;
}

bool OwnsListen(std::uint64_t listenStartMs) {
    return gListenOwnership.Owns(listenStartMs);
}

void Tick(double deltaSeconds, Link const& link) {
    gLink = link;
    if (gPending.active) {
        TickPending();
    }
    TickTurn(deltaSeconds, link);
    // A wheel coming up: counted immediately, but `gWatch` logs only after the wheel has held steady for kSteadyTicks
    // (or entered an active turn), never on an unstable tick-1 transition.
    ue3::Object* const handler = LiveWheelHandler();
    bool const up = handler != nullptr && gDisplayingWheel.ReadBool(handler).value_or(false);
    if (up && !gWheelWasUp) {
        ++gWheels;
        gWatchLogged = false;
    }
    if (!up) {
        gWatchLogged = false;
    } else if (gWatch && !gWatchLogged && (gTurn.active || gSteady.ticks >= kSteadyTicks)) {
        if (auto const live = ReadLive(); live && live->wheelUp) {
            log::Info("{}", Describe(*live));
            gWatchLogged = true;
        }
    }
    gWheelWasUp = up;
}

std::string Command(std::string const& rest) {
    std::istringstream words(rest);
    std::string verb;
    words >> verb;
    if ((verb == "wheel" || verb == "pick" || verb == "stick" || verb == "say") && OtherUiOwnsInput())
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
        return "thespian: " + OwnsInputText() + "; no native selection or wheel change";
#else
        return "thespian: another menu owns input; no native selection or wheel change";
#endif
    if (verb == "watch") {
        std::string value;
        words >> value;
        gWatch = value != "off" && value != "0";
        return std::format("thespian: watching {} (the cards are logged whenever a wheel comes up)", gWatch ? "on" : "off");
    }
    if (verb == "on" || verb == "off" || verb == "auto") {
        gOnOverride = verb == "auto" ? std::nullopt : std::optional<bool>(verb == "on");
        gModeReadMs = 0;
        RefreshMode();
        return "thespian: the spoken mode is " + gModeText;
    }
    if (verb == "status") {
        return std::format("thespian: the spoken mode is {}; recognizer {} ({}), open listen {}, quiet {} ms, level {:.3f}; turn {} (phase {}), heard \"{}\"; "
                           "{} wheels, {} spoken turns, {} taken by voice, {} dropped, {} not sure which, {} wheels not for speaking; last: {}",
            gModeText, gVoice.status, gVoice.model, gVoice.open != 0 ? "yes" : "no", gVoice.silentMs, gVoice.level, gTurn.active ? "active" : gTurn.blocked ? "blocked" : "none",
            static_cast<int>(gTurn.state.phase), gTurn.active ? gTurn.text : gLastHeard, gWheels, gSpoken, gSpokenCommits, gUnsure, gDoubts, gStoodDown, gLast);
    }
    if (verb == "wheel") {
        // Tests without controllers: the game's wheel shown (as the stick does) or hidden again.
        std::string what;
        words >> what;
        if (!gTurn.active || !th::SameWheel(gTurn.identity, Identity(LiveConversation(), LiveWheelHandler()))) {
            return "thespian: no spoken turn (the mode off, or no wheel up)";
        }
        if (what == "show") {
            bool const shown = ShowGameWheel(gTurn.handler, LiveConversation());
            gTurn.wheelHidden = gTurn.wheelHidden && !shown;
            gTurn.wheelByHand = gTurn.wheelByHand || shown;
            return std::format("thespian: the game's wheel {}", shown ? "is shown again" : "couldn't be shown");
        }
        bool const hidden = HideGameWheel(gTurn.handler);
        gTurn.wheelHidden = gTurn.wheelHidden || hidden;
        return std::format("thespian: the game's wheel {}", hidden ? "is hidden" : "couldn't be hidden");
    }
    if (verb == "feed") {
        std::string path;
        std::getline(words, path);
        path = ini::Trim(path);
        if (gLink.voice.command == nullptr) {
            return "thespian: the host has no voice services";
        }
        gLink.voice.command(("wav " + path).c_str());
        return std::format("thespian: fed {} to the recognizer ({})", path, gVoice.open != 0 ? "into the open listen" : "no open listen: as a listen of its own");
    }
    auto const live = ReadLive();
    if (!live) {
        return "thespian: no conversation";
    }
    if (verb.empty() || verb == "cards") {
        return Describe(*live);
    }
    if (verb == "pick") {
        int position = -1;
        words >> position;
        return Commit(*live, position, "pick");
    }
#if defined(MEVR_MOD_DLL) && defined(MEVR_GAME_LE2)
    // A development capture may request navigation to an off-wheel topic. The movie owns
    // the submenu and its contents. Never send a navigation sentinel to QueueReply.
    if (verb == "investigate") {
        int topic = -1;
        auto* const select = gSelectEntry.Get();
        if (!(words >> topic) || topic < 0 || !select || !live->wheelUp || !live->handler ||
            live->conversation != LiveConversation() || live->handler != LiveWheelHandler() ||
            gInvestigateShown.ReadBool(live->handler).value_or(true) || OtherUiOwnsInput() || gPending.active)
            return "thespian: no active main wheel";
        if (std::none_of(live->cards.begin(), live->cards.end(), [&](Card const& c) {
                return c.reply == topic && !c.offered && c.category == kCategoryInvestigate && c.style != kStyleIllegal;
            })) return "thespian: no matching off-wheel topic";
        for (int location = 0; location < 6; ++location) {
            auto const* slot = gSlotsUsed.At<std::int32_t>(live->handler, location);
            if (!slot || *slot != -3) continue;
            ue3::Params parms(ue3::runtime::Get(), select);
            if (parms.Valid() && parms.Set("nWheelLocation", static_cast<std::uint8_t>(location)) &&
                ue3::runtime::Call(live->handler, select, parms))
                return "thespian: requested Investigate";
            break;
        }
        return "thespian: no Investigate navigation";
    }
#endif
    if (verb == "stick") {
        // The reply at a position taken as the stick and A take it: the handler's SelectConversationEntry on the wheel
        // location that holds the card. Shepard's recording plays. LE2 also supports an active Investigate submenu.
        int position = -1;
        words >> position;
        auto const it = std::find_if(live->cards.begin(), live->cards.end(), [&](Card const& c) { return c.position == position; });
        ue3::Function* const select = gSelectEntry.Get();
        if (!live->wheelUp || it == live->cards.end() || !it->candidate ||
#if !defined(MEVR_GAME_LE2) && !defined(MEVR_GAME_LE3)
            it->category == kCategoryInvestigate ||
#endif
            select == nullptr || live->handler == nullptr) {
            return "thespian: no native stick pick (no eligible card or native handler for this wheel)";
        }
        for (int location = 0; location < 6; ++location) {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
            std::int32_t const* const slot = gSlotsUsed.At<std::int32_t>(live->handler, location);
            bool const matching = slot != nullptr && *slot == position;
#else
            std::int32_t const* const category = gReplyLocations.At<std::int32_t>(live->handler, location);
            std::uint8_t const* const used = gSlotsUsed.At<std::uint8_t>(live->handler, location);
            bool const matching = category != nullptr && used != nullptr && *used != 0 && *category == it->category;
#endif
            if (matching) {
                ue3::Params parms(ue3::runtime::Get(), select);
                bool const called = parms.Valid() && parms.Set("nWheelLocation", static_cast<std::uint8_t>(location)) &&
                    !OtherUiOwnsInput() && !gPending.active && ue3::runtime::Call(live->handler, select, parms);
                return std::format("thespian: the stick's pick of position {} \"{}\": SelectConversationEntry({}) called {}", position, it->label, location, called);
            }
        }
        return std::format("thespian: no wheel location holds category {}", it->category);
    }
    if (verb == "say") {
        std::string said;
        std::getline(words, said);
        return Say(*live, ini::Trim(said));
    }
    return "thespian: cards | watch on|off | say <words> | pick <position> | stick <position> | on | off | auto | status | feed <wav> | wheel show|hide";
}

std::string StatusJson() {
    return std::format("{{\"on\": {}, \"wheels\": {}, \"commits\": {}, \"skips\": {}, \"refused\": {}, \"pending\": {}, \"watch\": {}, \"turn\": {}, "
                       "\"phase\": {}, \"spokenTurns\": {}, \"spokenCommits\": {}, \"dropped\": {}, \"notSure\": {}, \"notForSpeaking\": {}}}",
        gMode.on ? "true" : "false", gWheels, gCommits, gSkips, gRefused, gPending.active ? "true" : "false", gWatch ? "true" : "false",
        gTurn.active ? "true" : "false", static_cast<int>(gTurn.state.phase), gSpoken, gSpokenCommits, gUnsure, gDoubts, gStoodDown);
}

void Shutdown() {
    EndTurn(gLink, "the mod is unloading");
    SendPanel(gLink, false);
    ClearMute();
    gPending = {};
    gWatchLogged = false;
    gSteady = {};
}

std::int32_t ChosenReply(ue3::Object* conversation) {
    if (conversation == nullptr || !ue3::runtime::IsAlive(conversation)) return -1;
    // Only while the player speaks (a reply's line): the selection is a place in the CURRENT entry's list, so one left over
    // from an earlier reply would name another reply of the next entry.
    ue3::Object* const speaker = gSpeaker.Read<ue3::Object*>(conversation).value_or(nullptr);
    if (speaker == nullptr || speaker != gConvPlayer.Read<ue3::Object*>(conversation).value_or(nullptr)) return -1;
    std::int32_t const place = gSelectedReply.Read<std::int32_t>(conversation).value_or(-1);
    return place >= 0 ? ReplyNode(conversation, place) : -1;
}

} // namespace mevr::game::thespian
