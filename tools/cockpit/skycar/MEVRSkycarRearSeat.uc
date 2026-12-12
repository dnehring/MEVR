// SPDX-License-Identifier: MIT
class MEVRSkycarRearSeat extends SkeletalMeshActor;

struct SkycarLook
{
    var name MemberTag;
    var int Variant;
    var string SourcePawnPath;
};

var array<SkycarLook> Looks;
var AnimSet RearAnimations;
var vector SeatOffset;
var vector SeatHip;
var rotator SeatRotation;
var SkeletalMeshComponent BodyView;
var SkeletalMeshComponent HeadView;
var SkeletalMeshComponent HairView;
var SkeletalMeshComponent HelmetView;
var transient Vehicle MountedTaxi;
var transient BioPawn SourceMember;
var transient name OccupantTag;
var transient int OccupantOutfit;
var transient name RequestedTag;
var transient int RequestedOutfit;
var transient float NextAppearanceLoad;
var transient bool Showing;
var transient bool Fitted;
var transient vector MountOffset;

event function PostBeginPlay()
{
    Super.PostBeginPlay();
    SetTimer(0.25, true, 'RefreshSeat');
}

function BioPawn LiveSquadmate()
{
    local BioBaseSquad Squad;
    local BioPawn Member;
    local int Index;
    Squad = BioWorldInfo(WorldInfo).m_playerSquad;
    for (Index=0; Squad != None && Index < Squad.GetSquadSize(); Index++)
    {
        Member = BioPawn(Squad.GetMember(Index));
        if (SFXPawn_Henchman(Member) != None && !Member.bDeleteMe && Member.Tag != 'hench_liara'
            && Member.Mesh != None && Member.Mesh.SkeletalMesh != None)
            return Member;
    }
    return None;
}

function name SelectedSquadmate(out int Outfit)
{
    local BioGlobalVariableTable Globals;
    local int Index;
    Globals = BioWorldInfo(WorldInfo).GetGlobalVariables();
    if (Globals == None)
        return '';
    for (Index=0; Index < class'BioSFHandler_PartySelection'.default.lstMemberInfo.Length; Index++)
    {
        if (class'BioSFHandler_PartySelection'.default.lstMemberInfo[Index].Tag != 'hench_liara'
            && Globals.GetBoolByName(class'BioSFHandler_PartySelection'.default.lstMemberInfo[Index].InPartyLabel))
        {
            Outfit = Globals.GetIntByName(class'BioSFHandler_PartySelection'.default.lstMemberInfo[Index].AppearanceLabel);
            return class'BioSFHandler_PartySelection'.default.lstMemberInfo[Index].Tag;
        }
    }
    return '';
}

function BioPawn LoadAppearance(name MemberTag, int Outfit)
{
    local int Index;
    local int Match;
    if (RequestedTag == MemberTag && RequestedOutfit == Outfit && WorldInfo.TimeSeconds < NextAppearanceLoad)
        return None;
    RequestedTag = MemberTag;
    RequestedOutfit = Outfit;
    NextAppearanceLoad = WorldInfo.TimeSeconds + 3.0;
    Match = -1;
    for (Index=0; Index < Looks.Length; Index++)
    {
        if (Looks[Index].MemberTag != MemberTag)
            continue;
        if (Looks[Index].Variant == Outfit)
            return BioPawn(DynamicLoadObject(Looks[Index].SourcePawnPath, class'BioPawn', true));
        if (Looks[Index].Variant == 0)
            Match = Index;
    }
    if (Match != -1)
        return BioPawn(DynamicLoadObject(Looks[Match].SourcePawnPath, class'BioPawn', true));
    return None;
}

function CopyPart(SkeletalMeshComponent Target, SkeletalMeshComponent Source)
{
    local int Index;
    if (Source == None || Source.SkeletalMesh == None)
    {
        Target.SetSkeletalMesh(None);
        return;
    }
    Target.SetSkeletalMesh(Source.SkeletalMesh);
    for (Index=0; Index < Source.GetNumElements(); Index++)
        Target.SetMaterial(Index, Source.GetMaterial(Index));
}

function CaptureAppearance(BioPawn Member)
{
    local SFXPawn_Henchman Hench;
    local AnimNodeSequence Loop;
    if (Member == None || Member.Mesh == None || Member.Mesh.SkeletalMesh == None)
        return;
    if (Member == SourceMember && BodyView.SkeletalMesh == Member.Mesh.SkeletalMesh)
        return;
    CopyPart(BodyView, Member.Mesh);
    CopyPart(HeadView, Member.HeadMesh);
    CopyPart(HairView, Member.m_oHairMesh);
    Hench = SFXPawn_Henchman(Member);
    // The chase hides the live party. Keep Miranda's breather on the seated
    // copy even if her gameplay component was already hidden at capture.
    if (Hench != None && Hench.HelmetMesh != None &&
        (!Hench.HelmetMesh.HiddenGame || Member.Tag == 'hench_vixen'))
    {
        CopyPart(HelmetView, Hench.HelmetMesh);
    }
    else
    {
        CopyPart(HelmetView, None);
    }
    if (Member.Tag == 'hench_vixen' && HelmetView.SkeletalMesh == None)
        HelmetView.SetSkeletalMesh(SkeletalMesh(DynamicLoadObject("BIOG_HMF_HGR_MIR_R.LGTa.HMF_HGR_LGTa_MDL", class'SkeletalMesh', true)));
    HeadView.SetParentAnimComponent(BodyView);
    HairView.SetParentAnimComponent(BodyView);
    HelmetView.SetParentAnimComponent(BodyView);
    BodyView.AnimSets.Length = 0;
    BodyView.AnimSets.AddItem(RearAnimations);
    BodyView.UpdateAnimations();
    Loop = AnimNodeSequence(BodyView.Animations);
    if (Loop != None)
    {
        Loop.SetAnim('DP_Shuttle_Rear_Right');
        Loop.PlayAnim(true, 1.0, 0.0);
    }
    SourceMember = Member;
    OccupantTag = Member.Tag;
    Fitted = false;
    MountOffset = SeatOffset;
}

function SetVisible(bool Visible)
{
    BodyView.SetHidden(!Visible);
    HeadView.SetHidden(!Visible);
    HairView.SetHidden(!Visible);
    HelmetView.SetHidden(!Visible);
    Showing = Visible;
}

function PlaceSeat()
{
    local vector At;
    local vector PawnRelative;
    local rotator Facing;
    MountedTaxi.Mesh.TransformFromBoneSpace('Chassis', MountOffset, SeatRotation, At, Facing);
    PawnRelative = MountedTaxi.Location + (MountOffset >> MountedTaxi.Rotation);
    // The skeletal anchor can still hold the previous taxi position during a teleport or respawn.
    if (VSize(At - PawnRelative) > 125.0)
    {
        At = PawnRelative;
        Facing = MountedTaxi.Rotation + SeatRotation;
    }
    if (At != Location)
        SetLocation(At);
    if (Facing != Rotation)
        SetRotation(Facing);
}

event function Tick(float DeltaTime)
{
    local PlayerController PC;
    Super.Tick(DeltaTime);
    if (!Showing || MountedTaxi == None || MountedTaxi.bDeleteMe)
        return;
    PC = GetALocalPlayerController();
    if (PC == None || PC.Pawn != MountedTaxi || PC.bCinematicMode)
    {
        SetVisible(false);
    }
    else
    {
        PlaceSeat();
    }
}

function FitAfterFirstPose()
{
    local vector Hip;
    local vector Delta;
    if (Fitted || BodyView.MatchRefBone('Pelvis') == -1)
        return;
    // Measure from the seated actor, independent of the vehicle's previous-frame
    // chassis transform. Legion's root differs by over 40 cm from the human rig.
    Hip = (BodyView.GetBoneLocation('Pelvis') - Location) << Rotation;
    Delta = SeatHip - (MountOffset + (Hip >> SeatRotation));
    if (VSize(Delta) < 35.0 || (OccupantTag == 'hench_geth' && VSize(Delta) < 65.0))
    {
        MountOffset += Delta;
        PlaceSeat();
        Fitted = true;
    }
}

function RefreshSeat()
{
    local BioPawn Member;
    local PlayerController PC;
    local Vehicle Taxi;
    local name SelectedTag;
    local int Outfit;
    PC = GetALocalPlayerController();
    Member = LiveSquadmate();
    if (Member != None)
        CaptureAppearance(Member);
    if (PC != None && PC.Pawn != None && PC.Pawn.IsA('SFXVehicleHover_TaxiCab') && !PC.bCinematicMode)
        Taxi = Vehicle(PC.Pawn);
    if (Taxi == None || Taxi.Mesh == None)
    {
        if (Showing)
            SetVisible(false);
        if (MountedTaxi != None)
        {
            SetBase(None);
            MountedTaxi = None;
        }
        return;
    }
    if (Member == None)
    {
        SelectedTag = SelectedSquadmate(Outfit);
        if (SelectedTag != '' && (OccupantTag != SelectedTag || BodyView.SkeletalMesh == None ||
            RequestedTag == SelectedTag && OccupantOutfit != Outfit))
        {
            if (Showing)
                SetVisible(false);
            Member = LoadAppearance(SelectedTag, Outfit);
            if (Member == None || Member.Mesh == None || Member.Mesh.SkeletalMesh == None)
                return;
            CaptureAppearance(Member);
            if (OccupantTag != SelectedTag)
                return;
            OccupantOutfit = Outfit;
        }
    }
    if (BodyView.SkeletalMesh == None)
        return;
    if (MountedTaxi != Taxi)
    {
        MountedTaxi = Taxi;
        MountOffset = SeatOffset;
        Fitted = false;
        PlaceSeat();
        SetBase(Taxi,,Taxi.Mesh,'Chassis');
    }
    else
    {
        FitAfterFirstPose();
    }
    if (!Showing)
        SetVisible(true);
}

defaultproperties
{
    bHidden=false
    bCollideActors=false
    bBlockActors=false
    bHardAttach=true
    bStatic=false
    bNoDelete=true
}
