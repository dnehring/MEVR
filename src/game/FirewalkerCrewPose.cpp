// SPDX-License-Identifier: MIT
#if defined(MEVR_GAME_LE2)
#include "game/FirewalkerCrewPose.hpp"
#include "game/Player.hpp"
#include "core/Json.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/ik/Clip.hpp"
#include "engine/BonePose.hpp"
#include "engine/Skeleton.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"
#include <Windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>

namespace mevr::game::firewalker_crew {
namespace {
struct Seat {
    ue3::Kept actor;
    ue3::Kept body;
    ue3::Kept asset;
    std::vector<int> parents;
    std::vector<int> tracks;
    int pelvis{-1};
    std::vector<ik::Transform> world;
    std::vector<ik::Transform> local;
    unsigned frames{};
    int postSlot{-1};
};
std::array<Seat,2> seats;
std::optional<ik::clip::Clip> clip;
ik::Vec3 anchor{};
ue3::Kept lastVehicle;
ULONGLONG nextSearch{};
ULONGLONG nextRefresh{};
bool attempted{};
std::atomic<DWORD> gameThread{};
std::atomic<bool> gBroken{false};
constexpr int kMaxBones = 512;
constexpr char seatClass[]="BioD_N7DriveBy.HH50CrewSeat";

void ClearPostSlot(Seat& s) {
    if (s.postSlot >= 0) {
        engine::bone_pose::UnregisterPostPose(s.postSlot);
        s.postSlot = -1;
    }
}

void SyncPostSlot(Seat& s) {
    ue3::Object const* const mesh = s.body.Raw();
    if (mesh == nullptr) {
        if (s.postSlot >= 0) engine::bone_pose::SetPostPoseMesh(s.postSlot, nullptr);
        return;
    }
    if (s.postSlot < 0) {
        s.postSlot = engine::bone_pose::RegisterPostPose(&AfterPose, mesh);
    } else {
        engine::bone_pose::SetPostPoseMesh(s.postSlot, mesh);
    }
}

bool ReadPoseGuarded(ue3::Object* body, ue3::Object const* expectedAsset, engine::skeleton::BoneAtom* out, int expectedCount) {
    __try {
        if (player::SkeletalMesh(body) != expectedAsset) return false;
        auto const atoms = engine::skeleton::SpaceBases(body);
        if (static_cast<int>(atoms.size()) != expectedCount) return false;
        for (int i = 0; i < expectedCount; ++i) out[i] = atoms[static_cast<std::size_t>(i)];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gBroken.store(true, std::memory_order_release);
        return false;
    }
}

bool WritePoseGuarded(ue3::Object* body, engine::skeleton::BoneAtom const* in, int expectedCount) {
    __try {
        auto atoms = engine::skeleton::SpaceBases(body);
        if (static_cast<int>(atoms.size()) != expectedCount) return false;
        for (int i = 0; i < expectedCount; ++i) atoms[static_cast<std::size_t>(i)] = in[i];
        write_journal::Wrote("FirewalkerCrew.bones", atoms.data(), atoms.size_bytes());
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gBroken.store(true, std::memory_order_release);
        return false;
    }
}

void LoadClip() {
    attempted=true;
    wchar_t exe[MAX_PATH]{};
    if (!GetModuleFileNameW(nullptr,exe,MAX_PATH)) return;
    auto path=std::filesystem::path(exe).parent_path()/L"ASI"/L"HammerheadTerminal.mevrclip.json";
    std::ifstream input(path,std::ios::binary);
    if (!input) return;
    std::string contents((std::istreambuf_iterator<char>(input)),{});
    auto doc=json::Parse(contents);
    if (!doc) return;
    auto const& xyz=doc->Get("pelvisAnchor").Items();
    if (xyz.size()!=3) return;
    anchor={xyz[0].AsNumber(),xyz[1].AsNumber(),xyz[2].AsNumber()};
    clip=ik::clip::Load(*doc);
    if (clip) log::Info("Firewalker terminal loaded {} frames and {} tracks",clip->frames,clip->bones.size());
}

void FindSeats(ue3::Object* vehicle) {
    auto& r=ue3::runtime::Get();
    auto* type=r.FindClass(seatClass);
    if(!type) return;
    ue3::FieldRef bound{seatClass,"Hammerhead",ue3::kEveryGame};
    ue3::FieldRef external{seatClass,"UseTerminalPose",ue3::kEveryGame};
    ue3::FieldRef which{seatClass,"SeatIndex",ue3::kEveryGame};
    for(int i=0,n=r.ObjectCount();i<n;i++){
        auto* actor=r.ObjectAt(i);
        if (!actor || !r.IsAlive(actor) || !r.IsA(actor,type) || bound.Read<ue3::Object*>(actor).value_or(nullptr)!=vehicle ||
            !external.ReadBool(actor).value_or(false)) continue;
        int slot=which.Read<int>(actor).value_or(-1);
        if(slot>=0 && slot<2) seats[slot].actor=ue3::Kept{actor};
    }
}

bool Bind(Seat& s,ue3::Object* body,ue3::Object* asset) {
    auto ref=engine::skeleton::ReadRefSkeleton(body);
    if(!ref || ref->parents.size()<10 || ref->parents.size()>kMaxBones) return false;
    s.tracks.assign(ref->names.size(),-1);
    s.pelvis=-1;
    for(size_t i=0;i<ref->names.size();i++){
        if(ref->parents[i]>=static_cast<int>(i)) return false;
        auto it=std::find(clip->bones.begin(),clip->bones.end(),ref->names[i]);
        if(it!=clip->bones.end()) s.tracks[i]=static_cast<int>(it-clip->bones.begin());
        if(ref->names[i]=="Pelvis") s.pelvis=static_cast<int>(i);
    }
    if(s.pelvis<0) return false;
    s.parents=std::move(ref->parents);
    s.world.resize(s.parents.size());
    s.local.resize(s.parents.size());
    s.asset=ue3::Kept{asset};s.body=ue3::Kept{body};s.frames=0;
    SyncPostSlot(s);
    log::Info("Firewalker terminal bound {} bones on {}",s.parents.size(),ue3::runtime::FullName(asset));
    return true;
}
}

bool Tick() {
    gameThread.store(GetCurrentThreadId(),std::memory_order_relaxed);
    auto* pc=player::Controller();
    auto* vehicle=pc && player::GameMode(pc)==4 ? player::Pawn(pc) : nullptr;
    if(vehicle!=lastVehicle.Live()){
        for(auto& s:seats){ClearPostSlot(s);s={};}
        lastVehicle=ue3::Kept{vehicle};nextSearch=0;nextRefresh=0;
    }
    if(!vehicle) return false;
    auto now=GetTickCount64();
    if(now<nextRefresh) return seats[0].body.Raw()!=nullptr || seats[1].body.Raw()!=nullptr;
    nextRefresh=now+250;
    for(auto& s:seats) if(s.actor && !s.actor.Live()){ClearPostSlot(s);s={};}
    if((!seats[0].actor.Live() || !seats[1].actor.Live()) && now>=nextSearch){FindSeats(vehicle);nextSearch=now+1000;}
    if(!seats[0].actor.Live() && !seats[1].actor.Live()) return false;
    if(!attempted) LoadClip();
    if(!clip) return false;
    ue3::FieldRef showing{seatClass,"Showing",ue3::kEveryGame};
    ue3::FieldRef mesh{seatClass,"BodyView",ue3::kEveryGame};
    for(auto& s:seats){
        auto* actor=s.actor.Live();
        if(!actor || !showing.ReadBool(actor).value_or(false)){s.body={};SyncPostSlot(s);continue;}
        auto* body=mesh.Read<ue3::Object*>(actor).value_or(nullptr);
        auto* asset=body?player::SkeletalMesh(body):nullptr;
        if(!asset){s.body={};SyncPostSlot(s);continue;}
        if(s.asset.Live()!=asset || s.body.Live()!=body) {
            s.body={};
            SyncPostSlot(s);
            Bind(s,body,asset);
        }
    }
    return seats[0].body.Raw()!=nullptr || seats[1].body.Raw()!=nullptr;
}

void AfterPose(ue3::Object* body) {
    if(gBroken.load(std::memory_order_acquire) || GetCurrentThreadId()!=gameThread.load(std::memory_order_relaxed) || !body) return;
    thread_local std::array<engine::skeleton::BoneAtom, kMaxBones> atoms{};
    for(size_t slot=0;slot<seats.size();slot++){
        auto& s=seats[slot];
        if(s.body.Raw()!=body || !clip) continue;
        int const count = static_cast<int>(s.parents.size());
        if(count<=0 || count>kMaxBones || s.pelvis<0 || s.pelvis>=count) continue;
        if(!ReadPoseGuarded(body, s.asset.Raw(), atoms.data(), count)) continue;
        auto sample=ik::clip::At(*clip,GetTickCount64()*.001+slot*10.5);
        for(int i=0;i<count;i++){
            std::size_t const u=static_cast<std::size_t>(i);
            s.world[u]=engine::skeleton::ToTransform(atoms[u]);
            auto p=s.parents[u];
            s.local[u]=p<0?s.world[u]:ik::Relative(s.world[u],s.world[static_cast<std::size_t>(p)]);
            int const tr=s.tracks[u];
            if(tr>=0 && static_cast<std::size_t>(tr)<sample.locals.size()) s.local[u].rotation=sample.locals[static_cast<std::size_t>(tr)];
        }
        for(int i=0;i<count;i++){
            std::size_t const u=static_cast<std::size_t>(i);
            auto p=s.parents[u];
            s.world[u]=p<0?s.local[u]:ik::Compose(s.local[u],s.world[static_cast<std::size_t>(p)]);
        }
        auto shift=anchor-s.world[static_cast<std::size_t>(s.pelvis)].translation;
        for(int i=0;i<count;i++){
            std::size_t const u=static_cast<std::size_t>(i);
            s.world[u].translation=s.world[u].translation+shift;
            atoms[u]=engine::skeleton::ToAtom(s.world[u]);
        }
        if(WritePoseGuarded(body, atoms.data(), count) && ++s.frames==1)
            log::Info("Firewalker terminal posing seat {} with pelvis at {:.1f},{:.1f},{:.1f}",slot,anchor.x,anchor.y,anchor.z);
    }
}
void Shutdown(){
    for(auto& s:seats){ClearPostSlot(s);s={};}
    lastVehicle={};clip.reset();attempted=false;nextRefresh=0;gameThread.store(0);gBroken.store(false);
}
}
#endif
