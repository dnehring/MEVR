// SPDX-License-Identifier: MIT
#if defined(MEVR_GAME_LE2)
#include "game/FirewalkerCrewPose.hpp"
#include "game/Player.hpp"
#include "core/Json.hpp"
#include "core/Log.hpp"
#include "core/ik/Clip.hpp"
#include "engine/Skeleton.hpp"
#include "ue3/Handles.hpp"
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
    ue3::Object* actor{};
    ue3::Object* body{};
    ue3::Object* asset{};
    std::vector<int> parents;
    std::vector<int> tracks;
    int pelvis{-1};
    std::vector<ik::Transform> world;
    std::vector<ik::Transform> local;
    unsigned frames{};
};
std::array<Seat,2> seats;
std::optional<ik::clip::Clip> clip;
ik::Vec3 anchor{};
ue3::Object* lastVehicle{};
ULONGLONG nextSearch{};
ULONGLONG nextRefresh{};
bool attempted{};
std::atomic<DWORD> gameThread{};
constexpr char seatClass[]="BioD_N7DriveBy.HH50CrewSeat";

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
        if(slot>=0 && slot<2) seats[slot].actor=actor;
    }
}

bool Bind(Seat& s,ue3::Object* body,ue3::Object* asset) {
    auto ref=engine::skeleton::ReadRefSkeleton(body);
    if(!ref || ref->parents.size()<10 || ref->parents.size()>512) return false;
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
    s.asset=asset;s.body=body;s.frames=0;
    log::Info("Firewalker terminal bound {} bones on {}",s.parents.size(),ue3::runtime::FullName(asset));
    return true;
}
}

bool Tick() {
    gameThread.store(GetCurrentThreadId(),std::memory_order_relaxed);
    auto* pc=player::Controller();
    auto* vehicle=pc && player::GameMode(pc)==4 ? player::Pawn(pc) : nullptr;
    if(vehicle!=lastVehicle){seats={};lastVehicle=vehicle;nextSearch=0;nextRefresh=0;}
    if(!vehicle) return false;
    auto now=GetTickCount64();
    if(now<nextRefresh) return seats[0].body || seats[1].body;
    nextRefresh=now+250;
    auto& r=ue3::runtime::Get();
    for(auto& s:seats) if(s.actor && !r.IsAlive(s.actor)) s={};
    if((!seats[0].actor || !seats[1].actor) && now>=nextSearch){FindSeats(vehicle);nextSearch=now+1000;}
    if(!seats[0].actor && !seats[1].actor) return false;
    if(!attempted) LoadClip();
    if(!clip) return false;
    ue3::FieldRef showing{seatClass,"Showing",ue3::kEveryGame};
    ue3::FieldRef mesh{seatClass,"BodyView",ue3::kEveryGame};
    for(auto& s:seats){
        if(!s.actor || !showing.ReadBool(s.actor).value_or(false)){s.body=nullptr;continue;}
        auto* body=mesh.Read<ue3::Object*>(s.actor).value_or(nullptr);
        auto* asset=body?player::SkeletalMesh(body):nullptr;
        if(!asset){s.body=nullptr;continue;}
        if(s.asset!=asset || s.body!=body) {
            s.body=nullptr;
            Bind(s,body,asset);
        }
    }
    return seats[0].body || seats[1].body;
}

void AfterPose(ue3::Object* body) {
    if(GetCurrentThreadId()!=gameThread.load(std::memory_order_relaxed) || !body) return;
    for(size_t slot=0;slot<seats.size();slot++){
        auto& s=seats[slot];
        if(s.body!=body || !clip) continue;
        auto atoms=engine::skeleton::SpaceBases(body);
        if(atoms.size()!=s.parents.size() || player::SkeletalMesh(body)!=s.asset) continue;
        auto sample=ik::clip::At(*clip,GetTickCount64()*.001+slot*10.5);
        for(size_t i=0;i<atoms.size();i++){
            s.world[i]=engine::skeleton::ToTransform(atoms[i]);
            auto p=s.parents[i];
            s.local[i]=p<0?s.world[i]:ik::Relative(s.world[i],s.world[p]);
            if(s.tracks[i]>=0) s.local[i].rotation=sample.locals[s.tracks[i]];
        }
        for(size_t i=0;i<atoms.size();i++){
            auto p=s.parents[i];
            s.world[i]=p<0?s.local[i]:ik::Compose(s.local[i],s.world[p]);
        }
        auto shift=anchor-s.world[s.pelvis].translation;
        for(size_t i=0;i<atoms.size();i++){
            s.world[i].translation=s.world[i].translation+shift;
            atoms[i]=engine::skeleton::ToAtom(s.world[i]);
        }
        if(++s.frames==1) log::Info("Firewalker terminal posing seat {} with pelvis at {:.1f},{:.1f},{:.1f}",slot,anchor.x,anchor.y,anchor.z);
    }
}
void Shutdown(){seats={};lastVehicle=nullptr;clip.reset();attempted=false;nextRefresh=0;gameThread.store(0);}
}
#endif
